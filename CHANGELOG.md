# Changelog

Published stages are retained below. Intermediate, unpublished development
iterations are summarized in the current candidate rather than listed as releases.

## 1.3.1

**Updates no longer need a manual restart (build 114).**

### Fixed

- After the first notifications with a photo about 2.4 KB of heap stay in use,
  so build 112 could not download build 113 (`sin_memoria`: 23784 B free, 24000
  needed) until it was restarted by hand. Now, when a newer build does not fit,
  the device restarts once when idle (after its queued visits are sent) and
  downloads it with a clean heap two minutes after boot. A mark in RTC memory
  keeps it to one restart per build.

## 1.3.0

**Visit history for the hogarapp app and clearer remote logs (build 113, the
first one installed only over Wi-Fi).**

### Added

- Visit history: every finished session (first press and last press time, total
  presses, presses before the insistence, insistence sequence) and every
  delivered offline summary is queued (`VisitLog`, three visits) and sent with
  the next maintenance check, brought forward to one minute after the session
  ends. The insistence photo request names its session, and both photo
  requests carry the presses so far, so the app shows them at once. See
  `docs/ARCHITECTURE.md#visit-history`.
- `[WARN]` and `[ERROR]` lines are also kept in a separate 256-byte ring and sent
  with the log lines, so a busy bell session cannot push them out.

### Changed

- Log lines start with the epoch once NTP has set the clock (the uptime before
  that), so the function shows the exact time of each line.
- Fixed format strings of the maintenance and photo requests moved to flash.

## 1.2.0-foto1

**Door camera photo and remote diagnostics (build 112); hardware check pending.**

### Added

- Door camera photo in notifications: the first publication of a visit asks the
  hogarapp `timbre-foto` function for the photo, opens the ntfy connection while
  the camera works and attaches the signed link (measured 10.6 s end to end, one
  notification); when it is late, the same notification is updated at low
  priority once the photo is ready. See `docs/ARCHITECTURE.md`.
- Supabase TLS session resumption (2.5 s -> 0.1 s per connection when the same
  server answers).
- Remote diagnostics in the maintenance check, now every 10 minutes: uptime,
  reset reason and crash address, warning and error counts, and the recent log
  lines after a warning or on request (`LogCapture`).
- Remote commands from a fixed list: `logs`, `prueba`, `ota`, `reiniciar`.
- `prueba` and `registro` serial commands.

### Changed

- `OtaProtocol.h` is now `FunctionProtocol.h` (it also parses photo replies and
  commands).

## 1.1.0-ota1

**Stage 3 RC1 plus signed Wi-Fi updates; OTA verified on the device (build 111).**

### Added

- Signed pull OTA (builds 110 and 111): hourly idle-only checks against the hogarapp
  `timbre-foto` function, ranged download from Supabase Storage, RSA-2048
  verification and an embedded build marker checked before activation. A bell press cancels a download; the restart
  waits until the doorbell is idle. See `docs/OTA.md`.
- `ota` and `otastatus` serial commands.
- `tools/build_signed_ota.sh` to build, sign and verify an image.
- Host tests for the OTA protocol parsing.

## 1.0.0-stage3-rc1

**Stage 3 candidate; not yet published or hardware-validated in this exact build.**

### Added

- Wi-Fi/DHCP, NTP local time and verified HTTPS ntfy text notifications.
- Grouped notification updates, insistence, scheduled retries and reusable TLS.
- Persistent offline summaries excluding events already confirmed as delivered.
- LittleFS state v4 with migration from v3 and session restoration after restart.
- Last-bell local time/date in notifications, with explicit unknown-time fallback.
- Serial network diagnostics and aggregated repeated Wi-Fi outage reports.
- Current host regression suites, publication checks and certificate-store tools.

### Fixed

- Prevent diagnostic events from crowding valid bell events out of the queue.
- Preserve remaining session deadlines when restoring events from an earlier boot.
- Keep ntfy idle timing correct across the 32-bit `millis()` rollover.
- Reject a failed host compilation instead of executing a stale test binary.
- Preserve recovery completion safeguards for input active during publication.

### Validation

- Host logic/message tests, idle-clock regressions and source publication checks pass.
- Complete sketch compiles with ESP8266 Core 3.1.2, 160 MHz and the 4M2M layout.
- The corrected connected base was tested via USB and with a real COMMAX, including
  offline recovery. The local-time candidate still needs its physical check.
- Detailed scope and resource figures are in [Validation](docs/VALIDATION.md).

OTA updates, remote diagnostic services and camera snapshots are outside this
candidate's scope. Public documentation and tests describe the current candidate;
personal reports and superseded candidate files are kept outside the tracked tree.

## 0.2.0-stage2

**Published hardware-tested bell input stage.**

### Added

- Interrupt-driven D5/GPIO14 input capture through the isolated PC817 output.
- Fixed-size raw-edge and detector-event queues with explicit drop diagnostics.
- Startup stabilization, stable-LOW arming and 100 ms rearming.
- Pulse validation from 80 ms through 15 seconds, short-pulse rejection and
  abnormal long-HIGH detection, including HIGH that starts during rearming.
- Input resynchronization, counters, LED confirmation and host detector tests.

### Validated

- Direct D5 simulation, PC817 and real COMMAX operation.
- Consecutive pulses, contact bounce, prolonged HIGH and unchanged handset operation.

## 0.1.0-stage1

**Published hardware-tested firmware foundation.**

### Added

- Minimal Arduino entry point, centralized configuration and shared types.
- Boot, reset, memory and heartbeat diagnostics with a non-blocking status LED.
- Public documentation, configuration template, security policy and repository metadata.

### Validated

- Initial stability observation, manual reset and USB power-cycle checks.
