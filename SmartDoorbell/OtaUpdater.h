#pragma once

#include <Arduino.h>

#include "FunctionProtocol.h"
#include "TlsManager.h"
#include "VisitLog.h"

// Maintenance check and signed pull OTA (docs/OTA.md). Every 10 minutes, while
// idle, the device sends its health (and, after warnings or on request, its
// recent log lines, plus the finished visits) to the hogarapp "timbre-foto"
// function. The reply carries
// the latest published build and, sometimes, a remote command. A newer build is
// downloaded from Supabase Storage in HTTP ranges and the core Updater verifies
// its RSA signature before activating it. Restart happens later, once the
// doorbell is idle.
class OtaUpdater {
 public:
  using InputPump = void (*)();
  using InputActivityProbe = bool (*)();

  // Failed: the build itself is wrong (signature, build marker, size); it is
  // skipped for hours. Retry: network or memory; tried again next check.
  enum class Outcome : uint8_t { Installed, Cancelled, Retry, Failed };

  explicit OtaUpdater(TlsManager& tlsManager) : tls_(tlsManager) {}

  // Returns false when OTA is not configured (it then stays disabled).
  bool begin(uint64_t nowMs);
  bool due(uint64_t nowMs) const;
  void requestCheck(uint64_t nowMs);
  // Called for every validated bell: aborts a download in progress.
  void requestCancel();
  // Network work; call only while the doorbell is idle and online.
  void run(uint64_t nowMs,
           time_t currentEpoch,
           InputPump inputPump,
           InputActivityProbe inputActivityProbe);
  bool restartPending() const;
  // A newer build did not fit in the heap left after the first notifications
  // (TLS keeps about 2.4 KB): restart once, when idle, and download it with a
  // clean heap two minutes after boot. Once per build (RTC memory survives the
  // restart), so a build that never fits does not restart the device again.
  bool restartForMemoryPending() const { return restartForMemory_; }
  // The recent log lines were asked for and have not been sent yet.
  bool logUploadPending() const { return logUploadRequested_; }
  void printStatus(uint64_t nowMs) const;
  // The command received in the last check (None once taken).
  FunctionProtocol::Command takeCommand();
  // Sends the recent log lines with a check right away.
  void requestLogUpload(uint64_t nowMs);
  // Finished visits travel with every check; the function stores them and
  // they are dropped from the log once it answers.
  void attachVisits(VisitLog* visits) { visits_ = visits; }
  // Brings the next check forward to atMs (never delays it).
  void requestCheckBy(uint64_t atMs);

 private:
  bool queryLatest(time_t currentEpoch,
                   uint32_t freeHeap,
                   uint32_t largestBlock,
                   uint32_t& latestBuild,
                   char* url);
  Outcome download(time_t currentEpoch,
                   uint32_t announcedBuild,
                   const char* url,
                   InputPump inputPump,
                   InputActivityProbe inputActivityProbe);
  bool cancelled(InputPump inputPump, InputActivityProbe inputActivityProbe);
  void setError(const char* code, bool permanent = false);
  void setErrorCode(const char* prefix, int value, bool permanent = false);
  void noteHeap();
  static bool restartedForBuild(uint32_t build);
  static void rememberRestartForBuild(uint32_t build);

  TlsManager& tls_;
  bool configured_ = false;
  bool restartPending_ = false;
  bool restartForMemory_ = false;
  bool cancelRequested_ = false;
  uint64_t nextCheckMs_ = 0;
  uint32_t lastAvailableBuild_ = 0;
  uint32_t failedBuild_ = 0;
  uint64_t failedBuildRetryMs_ = 0;
  // Last failure, reported to the function on the next check ([a-z0-9_]).
  char lastError_[24]{};
  bool errorPermanent_ = false;
  // Lowest free heap seen during the last download (0 = none yet), reported
  // with the next check to size the memory margins.
  uint32_t lowestDownloadHeap_ = 0;
  bool logUploadRequested_ = false;
  VisitLog* visits_ = nullptr;
  FunctionProtocol::Command pendingCommand_ = FunctionProtocol::Command::None;
};
