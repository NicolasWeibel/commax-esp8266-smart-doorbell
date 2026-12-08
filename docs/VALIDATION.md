# Validation

## Candidate

Firmware: `1.3.1` (build 114): Stage 3 RC1 plus signed OTA and remote
diagnostics ([OTA](OTA.md)), the door camera photo, the visit history and a
restart before an update that does not fit in memory. The device runs `1.3.0`
(build 113), the first build installed only over Wi-Fi: build 112 reported
`sin_memoria` (23784 B free at download time, 24000 B needed) until a remote
`reiniciar`; two minutes after boot it installed build 113, whose idle heap is
26440 B.
Development branch: `stage-3-complete-firmware`.

This is a Stage 3 candidate, not a claim of a new stable release. The natural-time
build has not yet been uploaded to the installed intercom. Keep its PR as draft
and any published candidate marked as a pre-release until its hardware check.

## Completed checks

| Area | Result and scope |
| --- | --- |
| Host logic | Sessions, delivery counts, connectivity, offline grouping, restore timing, queued input batches and recovery completion passed. |
| Message formatting | Last-event time, ART3 local dates, midnight/year boundaries, leap day, relative offline time and unknown-time fallback passed. |
| ntfy idle clock | Before, across and after `millis()` rollover, including exact zero; isolated timer test passed. |
| Publication check | Passed on a public source export without private configuration. |
| ESP8266 compilation | Complete sketch passed with Core 3.1.2, D1 mini, 160 MHz and 4M2M; no compiler warnings/errors in the recorded build. |
| Release identity | Firmware version, boot text and public documentation aligned with Stage 3 RC1; bell/delivery logic unchanged. |
| OTA protocol | Reply parsing, same-host check, Content-Range parsing and the streaming build-marker search passed (host). Signing and verification of the built image passed with `tools/build_signed_ota.sh`. The function side (published build, signed range download) passed against local Supabase. |

The host environment substitutes Arduino APIs and the local-clock formatting
service. It does not establish real NTP, HTTP/TLS delivery or physical signal quality.

## Hardware evidence for the corrected connected base

The earlier corrected base, before the local-time message change, was tested on
a Wemos D1 mini/ESP8266EX with a 4 MB flash and PC817 input. Observations included:

- Wi-Fi/DHCP, NTP, LittleFS certificate loading and verified ntfy delivery.
- Initial notification and count update, with receipt confirmed on the phone.
- Session restoration after reset and correct transition to insistence.
- Direct D5 pulse acceptance and return to armed LOW.
- Offline count persistence across restart and a single recovery summary.
- A real access-point outage and recovery, with the expected summary received.
- A real COMMAX bell notification after soldering and installation.

These observations belong to the corrected base; they are not measurements of
the exact natural-time candidate. A longer earlier field run used an older
firmware and is not presented as a soak test of this build.

## Compiled resources

Measured with the local installation configuration; another private configuration
may change build size slightly.

| Resource | Corrected base | Natural-time candidate |
| --- | ---: | ---: |
| Static RAM | 40632 B | 40748 B |
| IRAM, including reserved instruction cache | 61239 B | 61239 B |
| Code in flash | 465204 B | 465016 B |

The OTA candidate (`1.1.0-ota1`) measures 41388 B static RAM, 61267 B IRAM and
477288 B flash: +640 B, +28 B and +12.3 KB over the natural-time candidate.
On the device (build 110 flashed over USB): about 29.7-30.2 KB free heap with a
29-29.5 KB largest block when checking; build 110 updated itself to 111 over
Wi-Fi in 40 s and kept the same idle heap afterwards. An image whose build
marker differed from its file name was rejected (`build_distinto`), and an image
signed with another key was rejected (`firma`); in both cases build 111 kept
running. Cancellation by a bell press is still to be observed.

The photo candidate (`1.2.0-foto1`, build 112) measures 43552 B static RAM
(+2164 B: 1480 B for the log ring and line buffer), 61267 B IRAM and 485180 B
flash. Host tests cover the photo reply, command parsing and the republication
that adds a late photo; the backend has pgTAP and vitest coverage. On the device (flashed over USB): the `prueba` command delivered one
notification with the photo in 10.6 s (photo request 3.2 s, ntfy connection
6.4 s overlapping the camera, link 0.5 s, publication 0.6 s); the `logs` remote
command was received and the log lines were stored by the function; idle heap
27.4 KB, 12.7 KB left with ntfy and Supabase connected together. Real bells
with the device on its charger: the first notification arrived with the photo
8 s after the press and the insistence one 12 s after its press. Still to
observe: a late photo update.

The visit-history candidate (`1.3.0`, build 113) measures 44408 B static RAM
(+856 B: 520 B for the visit log and the current visit, 256 B for the warning
ring; the fixed request formats moved to flash), 61279 B IRAM and 492712 B
flash. Expected idle heap about 26.2 KB, above the 24 KB the download needs.
Host tests cover the visit log; the backend has pgTAP and vitest coverage.
Measured: 112 could not install it (`sin_memoria`, heap 23784 at download time
after photo notifications); after a remote `reiniciar` it updated over Wi-Fi,
idle heap 26440 B. Still to observe on the device: a visit reported to the app,
the warning ring and the epoch prefix.

The memory-restart candidate (`1.3.1`, build 114) measures 44424 B static RAM
(+16 B) and 493296 B code in flash. It restarts once per published build when
the update does not fit in memory. Measured: installed over Wi-Fi from 113
(after a manual `reiniciar`), idle heap 26424 B. Still to observe: an update
from 114 to a later build without a manual restart.

The natural-time candidate adds 116 bytes of static RAM relative to the corrected base,
including its current version/diagnostic strings, with unchanged IRAM. Runtime heap
and restart behavior of the exact candidate remain hardware observations to make;
the compilation figures alone do not establish them.

## Pending before stable promotion

- Upload the exact candidate while preserving its flash layout and LittleFS.
- Confirm a real bell and grouped update show the correct local time.
- Confirm a recovery message when practical and observe normal installed operation.
- Record the outcome and resolve any reproducible regression before merging.

Stage 3 builds without OTA cannot be updated without a physical connection; from
build 110 onwards new builds are installed over Wi-Fi (docs/OTA.md).
Detailed personal reports and private artifacts are retained outside the public
repository; only this sanitized summary is intended for release review.
