#include "OtaUpdater.h"

#include <ESP8266HTTPClient.h>
#include <Esp.h>
#include <StackThunk.h>
#include <Updater.h>
#include <WiFiClientSecureBearSSL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

extern "C" {
#include <user_interface.h>
}

#include "AppConfig.h"
#include "FunctionProtocol.h"
#include "LogCapture.h"
#include "OtaPublicKey.h"
#include "Secrets.h"

#define OTA_STRINGIFY_INNER(value) #value
#define OTA_STRINGIFY(value) OTA_STRINGIFY_INNER(value)

namespace {

// Every image carries its own build as text. An update is activated only if the
// downloaded image contains the marker of the build the function announced, so
// a misnamed file or an older signed image cannot be installed.
const char kOtaBuildMarker[] PROGMEM =
    "TIMBRE_BUILD=" OTA_STRINGIFY(TIMBRE_FIRMWARE_BUILD) ";";

bool timeReached(uint64_t nowMs, uint64_t targetMs) {
  return nowMs >= targetMs;
}

// Installs the RSA verifier only for the duration of one update, so the
// BearSSL second stack is not kept allocated while the doorbell is idle.
class SignatureScope {
 public:
  explicit SignatureScope(const char* pem)
      : key_(pem), verifier_(&key_) {
    stack_thunk_add_ref();
    if (key_.isRSA()) {
      Update.installSignature(&hash_, &verifier_);
      installed_ = true;
    }
  }
  ~SignatureScope() {
    Update.installSignature(nullptr, nullptr);
    stack_thunk_del_ref();
  }
  bool installed() const { return installed_; }

 private:
  BearSSL::PublicKey key_;
  BearSSL::HashSHA256 hash_{};
  BearSSL::SigningVerifier verifier_;
  bool installed_ = false;
};

}  // namespace

namespace {

// RTC user memory block for the restart-for-memory mark. The first 128 bytes
// (blocks 0-31) hold the eboot command of an installed update.
constexpr uint32_t kRestartMarkBlock = 120;
constexpr uint32_t kRestartMarkMagic = 0x54424d52UL;  // "TBMR"

struct RestartMark {
  uint32_t magic;
  uint32_t build;
  uint32_t check;
};

}  // namespace

bool OtaUpdater::begin(uint64_t nowMs) {
  configured_ = std::strncmp(Secrets::kTimbreFunctionUrl, "https://", 8) == 0 &&
                std::strlen(Secrets::kTimbreKey) >= 16U &&
                pgm_read_byte(kOtaBuildMarker) == 'T';  // keeps the marker linked
  nextCheckMs_ = nowMs + AppConfig::kOtaFirstCheckDelayMs;
  // Booted from a restart to free memory for a build not installed yet: the
  // first check says so (the error of the check before was lost with the RAM).
  RestartMark mark{};
  if (ESP.rtcUserMemoryRead(kRestartMarkBlock,
                            reinterpret_cast<uint32_t*>(&mark),
                            sizeof(mark)) &&
      mark.magic == kRestartMarkMagic &&
      mark.check == (mark.build ^ kRestartMarkMagic) &&
      mark.build > AppConfig::kFirmwareBuild) {
    setError("reinicio_memoria");
  }
  return configured_;
}

bool OtaUpdater::due(uint64_t nowMs) const {
  return configured_ && !restartPending_ && timeReached(nowMs, nextCheckMs_);
}

void OtaUpdater::requestCheck(uint64_t nowMs) {
  nextCheckMs_ = nowMs;
  failedBuildRetryMs_ = nowMs;
}

void OtaUpdater::requestCancel() {
  cancelRequested_ = true;
}

bool OtaUpdater::restartPending() const {
  return restartPending_;
}


bool OtaUpdater::restartedForBuild(uint32_t build) {
  RestartMark mark{};
  if (!ESP.rtcUserMemoryRead(kRestartMarkBlock,
                             reinterpret_cast<uint32_t*>(&mark),
                             sizeof(mark))) {
    return false;
  }
  // After a power cut the RTC memory holds noise: all three must agree.
  return mark.magic == kRestartMarkMagic && mark.build == build &&
         mark.check == (mark.build ^ kRestartMarkMagic);
}

void OtaUpdater::rememberRestartForBuild(uint32_t build) {
  RestartMark mark{kRestartMarkMagic, build, build ^ kRestartMarkMagic};
  ESP.rtcUserMemoryWrite(kRestartMarkBlock, reinterpret_cast<uint32_t*>(&mark),
                         sizeof(mark));
}

FunctionProtocol::Command OtaUpdater::takeCommand() {
  const FunctionProtocol::Command command = pendingCommand_;
  pendingCommand_ = FunctionProtocol::Command::None;
  return command;
}

void OtaUpdater::requestLogUpload(uint64_t nowMs) {
  logUploadRequested_ = true;
  nextCheckMs_ = nowMs;
}

void OtaUpdater::requestCheckBy(uint64_t atMs) {
  if (atMs < nextCheckMs_) {
    nextCheckMs_ = atMs;
  }
}

void OtaUpdater::setError(const char* code, bool permanent) {
  std::strncpy(lastError_, code, sizeof(lastError_) - 1U);
  lastError_[sizeof(lastError_) - 1U] = '\0';
  errorPermanent_ = permanent;
}

void OtaUpdater::setErrorCode(const char* prefix, int value, bool permanent) {
  std::snprintf(lastError_, sizeof(lastError_), "%s_%d", prefix,
                value < 0 ? -value : value);
  errorPermanent_ = permanent;
}

void OtaUpdater::noteHeap() {
  const uint32_t heap = ESP.getFreeHeap();
  if (lowestDownloadHeap_ == 0U || heap < lowestDownloadHeap_) {
    lowestDownloadHeap_ = heap;
  }
}

void OtaUpdater::run(uint64_t nowMs,
                     time_t currentEpoch,
                     InputPump inputPump,
                     InputActivityProbe inputActivityProbe) {
  cancelRequested_ = false;
  nextCheckMs_ = nowMs + AppConfig::kRemoteCheckIntervalMs;

  const uint32_t freeHeap = ESP.getFreeHeap();
  const uint32_t largestBlock = ESP.getMaxFreeBlockSize();
  Serial.print(F("[INFO] OTA | check | build="));
  Serial.print(AppConfig::kFirmwareBuild);
  Serial.print(F(" | heap="));
  Serial.print(freeHeap);
  Serial.print(F(" | block="));
  Serial.println(largestBlock);

  std::unique_ptr<char[]> url(new (std::nothrow)
                                  char[AppConfig::kOtaUrlCapacity]);
  if (!url) {
    setError("sin_memoria");
    Serial.println(F("[WARN] OTA | no_memory_for_url"));
    return;
  }

  uint32_t latest = 0;
  if (!queryLatest(currentEpoch, freeHeap, largestBlock, latest, url.get())) {
    Serial.print(F("[WARN] OTA | query_failed | error="));
    Serial.println(lastError_);
    return;
  }
  // The previous error has just been reported to the function.
  lastError_[0] = '\0';
  lastAvailableBuild_ = latest;

  if (latest <= AppConfig::kFirmwareBuild) {
    // The newer build was withdrawn: no reason to restart any more.
    restartForMemory_ = false;
    Serial.print(F("[INFO] OTA | up_to_date | published="));
    Serial.println(latest);
    return;
  }
  if (latest == failedBuild_ && !timeReached(nowMs, failedBuildRetryMs_)) {
    Serial.print(F("[INFO] OTA | skip_failed_build | build="));
    Serial.println(latest);
    return;
  }
  if (url[0] == '\0' ||
      !FunctionProtocol::sameHttpsHost(url.get(), Secrets::kTimbreFunctionUrl)) {
    setError("url_invalida");
    failedBuild_ = latest;
    failedBuildRetryMs_ = nowMs + AppConfig::kOtaRetryFailedVersionMs;
    Serial.println(F("[ERROR] OTA | unexpected_image_host"));
    return;
  }
  if (ESP.getFreeHeap() < AppConfig::kOtaMinimumFreeHeapBytes ||
      ESP.getMaxFreeBlockSize() < AppConfig::kOtaMinimumFreeBlockBytes) {
    setError("sin_memoria");
    Serial.print(F("[WARN] OTA | not_enough_memory | heap="));
    Serial.print(ESP.getFreeHeap());
    Serial.print(F(" | block="));
    Serial.println(ESP.getMaxFreeBlockSize());
    if (!restartedForBuild(latest)) {
      rememberRestartForBuild(latest);
      restartForMemory_ = true;
      Serial.print(F("[INFO] OTA | restart_to_free_memory | build="));
      Serial.println(latest);
    }
    return;
  }

  Serial.print(F("[INFO] OTA | download_begin | build="));
  Serial.println(latest);
  const uint32_t startedMs = millis();
  lowestDownloadHeap_ = 0;
  const Outcome outcome = download(currentEpoch, latest, url.get(), inputPump,
                                   inputActivityProbe);
  url.reset();

  switch (outcome) {
    case Outcome::Installed:
      restartPending_ = true;
      Serial.print(F("[INFO] OTA | installed | build="));
      Serial.print(latest);
      Serial.print(F(" | seconds="));
      Serial.print((millis() - startedMs) / 1000U);
      Serial.println(F(" | restart=when_idle"));
      break;
    case Outcome::Cancelled:
      setError("cancelada_timbre");
      nextCheckMs_ = nowMs + AppConfig::kOtaRetryAfterCancelMs;
      Serial.println(F("[INFO] OTA | cancelled_by_bell"));
      break;
    case Outcome::Retry:
      Serial.print(F("[WARN] OTA | interrupted | error="));
      Serial.print(lastError_);
      Serial.print(F(" | lowest_heap="));
      Serial.println(lowestDownloadHeap_);
      break;
    case Outcome::Failed:
      failedBuild_ = latest;
      failedBuildRetryMs_ = nowMs + AppConfig::kOtaRetryFailedVersionMs;
      Serial.print(F("[ERROR] OTA | failed | error="));
      Serial.println(lastError_);
      break;
  }
}

bool OtaUpdater::queryLatest(time_t currentEpoch,
                             uint32_t freeHeap,
                             uint32_t largestBlock,
                             uint32_t& latestBuild,
                             char* url) {
  BearSSL::WiFiClientSecure client;
  if (!tls_.configureSupabase(client, currentEpoch,
                              AppConfig::kOtaHttpTimeoutMs)) {
    setError("tls");
    return false;
  }

  HTTPClient http;
  http.setReuse(false);
  http.setTimeout(AppConfig::kOtaHttpTimeoutMs);
  if (!http.begin(client, Secrets::kTimbreFunctionUrl)) {
    setError("url_funcion");
    return false;
  }
  http.addHeader(F("Content-Type"), F("application/json"));
  http.addHeader(F("x-clave-timbre"), Secrets::kTimbreKey);

  // Health report; the function logs it and keeps the last one.
  LogCapture& log = LogCapture::instance();
  const rst_info* reset = ESP.getResetInfoPtr();
  const bool wantLog = logUploadRequested_ || log.problemsSinceExport();
  char fields[384];
  snprintf_P(
      fields, sizeof(fields),
      PSTR("{\"accion\":\"firmware\",\"version\":%lu,\"memoria\":%lu,"
           "\"bloque\":%lu,\"minima\":%lu,\"error\":\"%s\",\"encendido\":%lu,"
           "\"reinicio\":%lu,\"excepcion\":%lu,\"epc1\":%lu,\"avisos\":%lu,"
           "\"errores\":%lu"),
      static_cast<unsigned long>(AppConfig::kFirmwareBuild),
      static_cast<unsigned long>(freeHeap),
      static_cast<unsigned long>(largestBlock),
      static_cast<unsigned long>(lowestDownloadHeap_), lastError_,
      static_cast<unsigned long>(log.uptimeSeconds()),
      static_cast<unsigned long>(reset != nullptr ? reset->reason : 0U),
      static_cast<unsigned long>(reset != nullptr ? reset->exccause : 0U),
      static_cast<unsigned long>(reset != nullptr ? reset->epc1 : 0U),
      static_cast<unsigned long>(log.warnings()),
      static_cast<unsigned long>(log.errors()));
  const uint8_t visitCount = visits_ != nullptr ? visits_->count() : 0U;
  const uint16_t droppedVisits = visits_ != nullptr ? visits_->dropped() : 0U;
  const size_t visitBytes =
      visitCount * (VisitLog::kJsonCapacity + 1U) + 48U;
  // Worst case: every character escaped (a quote or a backslash takes two).
  const size_t logBytes =
      2U * (LogCapture::kRingBytes + LogCapture::kProblemRingBytes) + 240U;
  String body;
  // Without memory for the log lines, the check goes without them (a failed
  // String append would send truncated JSON); they are sent next time. The
  // visits go first: they are what the family sees in the app.
  bool sendLog = wantLog;
  bool sendVisits = visitCount > 0U || droppedVisits > 0U;
  if (!body.reserve(std::strlen(fields) + 2U + (sendVisits ? visitBytes : 0U) +
                    (sendLog ? logBytes : 0U))) {
    sendLog = false;
    if (!body.reserve(std::strlen(fields) + 2U +
                      (sendVisits ? visitBytes : 0U))) {
      sendVisits = false;
      body.reserve(std::strlen(fields) + 2U);
    }
  }
  body += fields;
  if (sendVisits) {
    char visit[VisitLog::kJsonCapacity];
    body += F(",\"visitas\":[");
    for (uint8_t i = 0; i < visitCount; ++i) {
      if (i > 0U) {
        body += ',';
      }
      // A visit always fits kJsonCapacity; "{}" keeps the JSON valid anyway.
      body += VisitLog::formatJson(visits_->at(i), visit, sizeof(visit)) > 0U
                  ? visit
                  : "{}";
    }
    body += ']';
    if (droppedVisits > 0U) {
      body += F(",\"visitas_perdidas\":");
      body += static_cast<unsigned>(droppedVisits);
    }
  }
  if (sendLog) {
    body += F(",\"motivo\":\"");
    body += logUploadRequested_ ? F("pedido") : F("avisos");
    body += F("\",\"registro\":\"");
    log.appendJsonEscaped(body);
    body += '"';
    if (log.hasProblemLines()) {
      body += F(",\"problemas\":\"");
      log.appendProblemsJsonEscaped(body);
      body += '"';
    }
  }
  body += '}';

  const int code = http.POST(
      reinterpret_cast<const uint8_t*>(body.c_str()), body.length());
  body = String();
  if (code != HTTP_CODE_OK) {
    http.end();
    client.stop();
    setErrorCode("consulta", code);
    return false;
  }
  const String reply = http.getString();
  http.end();
  client.stop();
  if (sendLog) {
    log.markExported();
    logUploadRequested_ = false;
    Serial.println(F("[INFO] REMOTE | log_sent"));
  }
  if (sendVisits) {
    visits_->acknowledge(visitCount, droppedVisits);
    Serial.print(F("[INFO] VISITS | sent="));
    Serial.print(visitCount);
    Serial.print(F(" | dropped="));
    Serial.println(droppedVisits);
  }
  pendingCommand_ = FunctionProtocol::parseCommand(reply.c_str());

  if (!FunctionProtocol::parseLatest(reply.c_str(), latestBuild, url,
                                AppConfig::kOtaUrlCapacity)) {
    setError("respuesta");
    return false;
  }
  return true;
}

bool OtaUpdater::cancelled(InputPump inputPump,
                           InputActivityProbe inputActivityProbe) {
  if (inputPump != nullptr) {
    inputPump();
  }
  return cancelRequested_ ||
         (inputActivityProbe != nullptr && inputActivityProbe());
}

OtaUpdater::Outcome OtaUpdater::download(
    time_t currentEpoch,
    uint32_t announcedBuild,
    const char* url,
    InputPump inputPump,
    InputActivityProbe inputActivityProbe) {
  errorPermanent_ = false;
  std::unique_ptr<char[]> pem(new (std::nothrow)
                                  char[sizeof(kOtaPublicKeyPem)]);
  std::unique_ptr<uint8_t[]> chunk(new (std::nothrow)
                                       uint8_t[AppConfig::kOtaChunkBytes]);
  if (!pem || !chunk) {
    setError("sin_memoria");
    return Outcome::Retry;
  }
  char marker[32];
  std::snprintf(marker, sizeof(marker), "TIMBRE_BUILD=%lu;",
                static_cast<unsigned long>(announcedBuild));
  FunctionProtocol::MarkerScanner markerScanner(marker);
  memcpy_P(pem.get(), kOtaPublicKeyPem, sizeof(kOtaPublicKeyPem));
  SignatureScope signature(pem.get());
  if (!signature.installed()) {
    setError("clave_publica", true);
    return Outcome::Failed;
  }
  noteHeap();

  BearSSL::WiFiClientSecure client;
  if (!tls_.configureSupabase(client, currentEpoch,
                              AppConfig::kOtaHttpTimeoutMs)) {
    setError("tls");
    return Outcome::Retry;
  }

  HTTPClient http;
  http.setReuse(true);
  http.setTimeout(AppConfig::kOtaHttpTimeoutMs);
  const char* collected[] = {"Content-Range"};

  // Anything not marked permanent is a network or memory problem: retried.
  Outcome outcome = Outcome::Retry;
  uint32_t offset = 0;
  uint32_t total = 0;
  for (;;) {
    if (cancelled(inputPump, inputActivityProbe)) {
      outcome = Outcome::Cancelled;
      break;
    }
    if (!http.begin(client, url)) {
      setError("url_imagen");
      break;
    }
    http.collectHeaders(collected, 1);
    char range[40];
    std::snprintf(range, sizeof(range), "bytes=%lu-%lu",
                  static_cast<unsigned long>(offset),
                  static_cast<unsigned long>(offset +
                                             AppConfig::kOtaChunkBytes - 1U));
    http.addHeader(F("Range"), range);
    const int code = http.GET();
    if (code != HTTP_CODE_PARTIAL_CONTENT) {
      setErrorCode("rango", code);
      break;
    }

    uint32_t start = 0;
    uint32_t end = 0;
    uint32_t announcedTotal = 0;
    const String contentRange = http.header("Content-Range");
    if (!FunctionProtocol::parseContentRange(contentRange.c_str(), start, end,
                                        announcedTotal) ||
        start != offset || end - start + 1U > AppConfig::kOtaChunkBytes ||
        (total != 0U && announcedTotal != total)) {
      setError("rango_invalido");
      break;
    }
    if (total == 0U) {
      total = announcedTotal;
      if (total < AppConfig::kOtaMinimumImageBytes) {
        setError("imagen_chica", true);
        break;
      }
      if (!Update.begin(total)) {
        const uint8_t error = Update.getError();
        setErrorCode("inicio", error,
                     error == UPDATE_ERROR_SPACE || error == UPDATE_ERROR_SIZE);
        break;
      }
    }

    const size_t length = end - start + 1U;
    // A plain Content-Length body is required: the raw read below would store
    // chunked-encoding framing as image bytes.
    if (http.getSize() != static_cast<int>(length)) {
      setError("rango_largo");
      break;
    }
    WiFiClient* stream = http.getStreamPtr();
    size_t received = 0;
    const uint32_t deadline = millis() + AppConfig::kOtaHttpTimeoutMs;
    while (stream != nullptr && received < length &&
           static_cast<int32_t>(millis() - deadline) < 0) {
      const int available = stream->available();
      if (available > 0) {
        const size_t wanted = std::min(static_cast<size_t>(available),
                                       length - received);
        const int read = stream->read(chunk.get() + received, wanted);
        if (read > 0) {
          received += static_cast<size_t>(read);
        }
      } else if (!stream->connected()) {
        break;
      } else {
        delay(1);
      }
    }
    if (received != length) {
      setError("lectura");
      break;
    }
    // Keeps the TLS connection open for the next range (setReuse).
    http.end();

    markerScanner.feed(chunk.get(), length);
    if (Update.write(chunk.get(), length) != length) {
      const uint8_t error = Update.getError();
      setErrorCode("escritura", error, error == UPDATE_ERROR_MAGIC_BYTE);
      break;
    }
    noteHeap();
    offset += length;
    if (offset == total) {
      if (!markerScanner.found()) {
        setError("build_distinto", true);
        break;
      }
      // Verifies the RSA signature appended by signing.py before activating.
      if (Update.end()) {
        outcome = Outcome::Installed;
      } else if (Update.getError() == UPDATE_ERROR_SIGN) {
        setError("firma", true);
      } else {
        setErrorCode("fin", Update.getError());
      }
      break;
    }
  }

  if (outcome == Outcome::Retry && errorPermanent_) {
    outcome = Outcome::Failed;
  }
  if (Update.isRunning()) {
    Update.end(false);  // Discards the partial image.
  }
  http.end();
  client.stop();
  return outcome;
}

void OtaUpdater::printStatus(uint64_t nowMs) const {
  Serial.print(F("[INFO] OTA_STATUS | build="));
  Serial.print(AppConfig::kFirmwareBuild);
  Serial.print(F(" | configured="));
  Serial.print(configured_ ? F("yes") : F("no"));
  Serial.print(F(" | published="));
  Serial.print(lastAvailableBuild_);
  Serial.print(F(" | next_check_s="));
  Serial.print(nextCheckMs_ > nowMs
                   ? static_cast<unsigned long>((nextCheckMs_ - nowMs) / 1000U)
                   : 0UL);
  Serial.print(F(" | restart_pending="));
  Serial.print(restartPending_ ? F("yes") : F("no"));
  Serial.print(F(" | failed_build="));
  Serial.print(failedBuild_);
  Serial.print(F(" | last_error="));
  Serial.print(lastError_[0] != '\0' ? lastError_ : "none");
  LogCapture& log = LogCapture::instance();
  Serial.print(F(" | uptime_s="));
  Serial.print(log.uptimeSeconds());
  Serial.print(F(" | warnings="));
  Serial.print(log.warnings());
  Serial.print(F(" | errors="));
  Serial.println(log.errors());
}
