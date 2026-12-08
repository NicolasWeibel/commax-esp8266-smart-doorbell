#include "PhotoClient.h"

#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

#include "AppConfig.h"
#include "Secrets.h"

bool PhotoClient::configured() {
  return std::strncmp(Secrets::kTimbreFunctionUrl, "https://", 8) == 0 &&
         std::strlen(Secrets::kTimbreKey) >= 16U;
}

void PhotoClient::close() {
  http_.end();
  client_.stop();
  open_ = false;
}

PhotoClient::Result PhotoClient::request(const char* action,
                                         const char* sequenceId,
                                         uint8_t waitSeconds,
                                         time_t currentEpoch,
                                         String& url,
                                         bool keepOpen,
                                         const char* sessionId,
                                         uint32_t presses) {
  Result result{};
  const uint32_t startedMs = millis();
  url = String();
  const uint16_t timeoutMs = static_cast<uint16_t>(
      waitSeconds * 1000U + AppConfig::kPhotoHttpMarginMs);

  bool ready = configured();
  if (ready && !(open_ && client_.connected())) {
    close();
    ready = tls_.configureSupabase(client_, currentEpoch, timeoutMs);
    open_ = ready;
  } else if (ready) {
    client_.setTimeout(timeoutMs);
  }
  if (ready) {
    http_.setReuse(true);
    http_.setTimeout(timeoutMs);
    ready = http_.begin(client_, Secrets::kTimbreFunctionUrl);
  }
  if (!ready) {
    result.transportError = true;
  } else {
    http_.addHeader(F("Content-Type"), F("application/json"));
    http_.addHeader(F("x-clave-timbre"), Secrets::kTimbreKey);
    char body[224];
    const bool withSession = sessionId != nullptr && sessionId[0] != '\0';
    snprintf_P(
        body, sizeof(body),
        PSTR("{\"accion\":\"%s\",\"secuencia\":\"%s\",\"esperar\":%u"),
        action, sequenceId, static_cast<unsigned>(waitSeconds));
    if (withSession) {
      const size_t used = std::strlen(body);
      snprintf_P(body + used, sizeof(body) - used,
                      PSTR(",\"sesion\":\"%s\""), sessionId);
    }
    if (presses > 0U) {
      const size_t used = std::strlen(body);
      snprintf_P(body + used, sizeof(body) - used, PSTR(",\"toques\":%lu"),
                 static_cast<unsigned long>(presses > 65535U ? 65535U : presses));
    }
    const size_t used = std::strlen(body);
    if (used + 1U < sizeof(body)) {
      body[used] = '}';
      body[used + 1U] = '\0';
    }
    result.httpCode = http_.POST(reinterpret_cast<uint8_t*>(body),
                                 std::strlen(body));
    if (result.httpCode == HTTP_CODE_OK) {
      const String reply = http_.getString();
      std::unique_ptr<char[]> link(
          new (std::nothrow) char[AppConfig::kPhotoUrlCapacity]);
      if (!link) {
        result.transportError = true;
      } else {
        result.state = FunctionProtocol::parsePhotoReply(
            reply.c_str(), link.get(), AppConfig::kPhotoUrlCapacity);
        if (result.state == FunctionProtocol::PhotoState::Ready) {
          url = link.get();
        }
      }
    } else {
      // 4xx: the request itself is wrong (key, sequence); asking again would
      // not help. Anything else: no usable reply.
      result.transportError = result.httpCode <= 0 || result.httpCode >= 500;
    }
    // Keeps the connection when the server allows it (setReuse).
    http_.end();
  }
  if (!keepOpen || result.transportError) {
    close();
  }

  result.elapsedMs = millis() - startedMs;
  Serial.print(F("[INFO] PHOTO | action="));
  Serial.print(action);
  Serial.print(F(" | state="));
  switch (result.state) {
    case FunctionProtocol::PhotoState::Ready:
      Serial.print(F("ready"));
      break;
    case FunctionProtocol::PhotoState::Pending:
      Serial.print(F("pending"));
      break;
    case FunctionProtocol::PhotoState::Failed:
      Serial.print(result.transportError ? F("no_reply") : F("none"));
      break;
  }
  Serial.print(F(" | http="));
  Serial.print(result.httpCode);
  Serial.print(F(" | ms="));
  Serial.println(result.elapsedMs);
  return result;
}
