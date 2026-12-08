# Architecture

## Input and main loop

The PC817 output drives D5/GPIO14 with an external 10 kOhm pull-up. Idle is LOW;
a valid HIGH pulse is confirmed when it returns to LOW. Startup, pulse-duration
and rearm checks run in `BellDetector`, outside the ISR.

```text
D5 interrupt -> fixed raw-edge queue -> BellDetector -> valid bell event
                                                         |
                          +------------------------------+-----------------+
                          |                                                |
                   ONLINE / DEGRADED                                OFFLINE / RECOVERING
                          |                                                |
                   SessionManager                                 OfflineSummaryManager
                          |                                                |
                   DeliveryManager --------------------------------> NtfyClient
```

The ISR captures only the level and microsecond timestamp. It does not allocate
memory, log, access LittleFS or perform network work. The raw queue has 64 slots;
the high-level event queue has 128, so a raw batch can emit diagnostic events
without crowding valid presses out of that batch. Ring buffers reserve one slot.
The queues remain finite and expose overflow/resynchronization diagnostics.

`SmartDoorbell.ino` services the input before and after controller/network work.
HTTPS operations are sequential and use cooperative input pumping where supported.
The ISR continues to capture edges while the main loop is delayed; this is not
a guarantee against loss under an arbitrarily large input burst.

## Sessions and delivery

`SessionManager` maintains the initial 60-second window, cumulative count,
insistence phase and 120-second silence deadline. Restored events can precede the
current boot, so deadlines are reconstructed from their remaining time rather
than from an unsigned subtraction that underflows the new uptime.

`DeliveryManager` schedules initial notifications, quiet count updates and retries.
It tracks desired and confirmed counts separately. When connectivity is lost,
only unreported presses are transferred to the recovery summary. An insistence
notification inherits the confirmed baseline from the first notification.

## Connectivity and offline recovery

`ConnectivityManager` exposes WAITING_FOR_TIME, ONLINE, DEGRADED, OFFLINE and
RECOVERING. Offline declaration considers Wi-Fi loss, repeated publication
failures, failure duration and missing time, with startup grace for normal DHCP.
The current thresholds are centralized in `AppConfig.h`.

`OfflineSummaryManager` stores total undelivered presses, distinct occasions and
the best available last-event timestamp. Recovery publishes one summary. If input
is still active or the count changes during publication, completion is deferred
or the same recovery notification is updated. This is a best-effort input guard;
extreme bounce can still make a concurrent press appear as a separate notification.

`WifiOutageAggregator` combines repeated NO_AP_FOUND events into an initial event,
periodic summaries and a final recovery summary. It is diagnostic state and is not
part of persistent bell counts.

## Time and message formatting

`MonotonicClock` extends uptime beyond the 32-bit hardware timer rollover.
`TimeKeeper` configures the private POSIX timezone and maintains an NTP epoch anchor.
`MessageFormatter` uses the recorded last-event time, not the send time, and compares
local calendar dates to choose a time, yesterday, or an explicit date/year.

For offline events with a validated relative age from the same boot, the formatter
reconstructs the displayed epoch without modifying saved state. An invalidated
timestamp after restart produces an explicit unknown-time message. Normal jobs
without a reliable epoch also retain an unknown-time fallback.

## Storage and TLS

`PersistentStore` validates versioned LittleFS records and maintains temporary and
backup files. The current v4 record is 996 bytes, with migration from the 900-byte
v3 format. The record includes session, delivery jobs and offline summary state.

`TlsManager` requires a valid clock and the LittleFS certificate store.
`NtfyClient` uses ESP8266HTTPClient/BearSSL with connection reuse and certificate
verification. Its idle interval stays in the 32-bit `millis()` domain, avoiding
premature socket closure after rollover. Notification bodies remain text; the
camera photo travels as a link (`Attach`), never through the device.

Operational logs identify a notification sequence rather than printing its private
topic path. Serial commands provide network diagnostics; the firmware does not
expose an inbound diagnostic or update server.

## Door camera photo

The hogarapp `timbre-foto` function takes the photo from the door camera, stores
it in a private bucket and returns a signed link; the phones download it from
Supabase (contract and timings in hogarapp `docs/timbre.md`). `PhotoClient` talks
to the function; `DoorbellController` decides when:

Measured on the device: a new ntfy.sh connection takes about 6.2 s (its chain is
verified with several P-384 ECDSA signatures, and ntfy.sh does not resume TLS
sessions); a Supabase one takes 2.5 s, or 0.1 s when its session is resumed
(`TlsManager::configureSupabase`); the camera takes about 4 s. So the first
publication of a session (or of its insistence stage) overlaps them:

1. `pedir` without waiting: the function starts taking the photo. The Supabase
   connection stays open.
2. `NtfyClient::warmUp()` opens the ntfy connection (a tiny `GET /v1/health`,
   since HTTPClient only keeps a connection after a response) while the camera
   works.
3. `consultar` on the open Supabase connection, waiting up to 2 seconds more
   (`kPhotoAfterConnectWaitSeconds`). Measured: 0.5 s, photo already ready.
4. The notification goes out once, with the photo, on the open ntfy connection.
   Measured end to end: 10.6 s, against about 6.7 s for a notification without
   photo.

If the link is not ready, the notification goes out without it, and
`processPhoto()` asks again with `consultar` (4 seconds each, up to 45 seconds).
When the photo is ready, `DeliveryManager::requestRefresh()` republishes the same
sequence at low priority with the link. Counter updates of that sequence keep
the link. Any error, an exhausted photo quota or no reply only means no photo;
after a request without reply the next notifications skip the photo for 10
minutes.

Both TLS connections fit in memory together (measured 12.7 KB left); with a
fragmented heap (`kPhotoMinimumBlockWithNtfyBytes`) ntfy is closed first.
Follow-up queries never run while a notification is due or unconfirmed, or a
press is in progress. The link is kept in RAM only for the current
notification. The offline summary carries no photo.

## Visit history

The hogarapp app lists every visit with its photo (hogarapp `docs/timbre.md`,
"Historial de visitas"). Sessions, press counts and insistence live only in the
firmware, so it reports them:

- The insistence photo request carries `sesion`, the sequence of the first
  notification: the app joins both photos in the same visit and shows the
  insistence as soon as the photo is requested. Both photo requests carry
  `toques`, the presses of the session so far; later presses arrive with the
  final report.
- `DoorbellController` keeps the current visit (`visitDraft_`) up to date on
  every press: first and last press time, total presses and, when the
  insistence starts, the presses before it. When the session expires (or an old
  session is closed after a restart) the visit goes to `VisitLog`; so does each
  offline summary once delivered (total presses, occasions, last press time).
- `VisitLog` keeps up to three visits in RAM. They travel with the next
  maintenance check (`OtaUpdater`), brought forward to one minute after the
  session ends, and are dropped once the function answers 200. When the log is
  full the oldest visit is dropped and counted (`visitas_perdidas`).

A restart before the check loses the queued visits: the app then shows the visit
opened by the photo, without counts.

## Signed updates

`OtaUpdater` pulls signed images from the hogarapp `timbre-foto` function and
Supabase Storage while the controller reports the doorbell idle, downloads them
in HTTP ranges sized for a 4 KB TLS buffer, and restarts only when idle again.
`FunctionProtocol.h` holds the pure parsing helpers covered by host tests. The
same periodic check carries the health report, recent log lines and remote
commands (`LogCapture` keeps the lines). Details, limits and the publishing
procedure are in [OTA](OTA.md).
