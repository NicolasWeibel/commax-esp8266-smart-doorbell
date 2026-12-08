# Signed Wi-Fi updates (OTA) and remote diagnostics

The device pulls new firmware over HTTPS and installs it only if it carries a
valid RSA-2048 signature. The same periodic check reports its health, sends its
recent log lines and receives remote commands. There is no inbound server.

## How it works

1. **Check.** Two minutes after boot and then every 10 minutes (every hour up to
   build 111), and only while the doorbell is idle (online, no session, no
   pending delivery, no offline summary, no bell in progress), the device sends
   `{"accion":"firmware","version":<build>,"memoria":<heap>,"bloque":<largest block>,"minima":<lowest heap in the last download>,"error":"<last error>",…}`
   plus the health fields of "Remote diagnostics" to the hogarapp `timbre-foto`
   function with its `x-clave-timbre` key. The reply is `{"version":N}`, or
   `{"version":N,"url":"…"}` when build N is newer than the device's
   `AppConfig::kFirmwareBuild`, and may add `"comando":"…"`.
2. **Download.** The URL is a signed Supabase Storage link (15 minutes) on the
   same host as the function. The image is read in 2 KB HTTP ranges over one TLS
   connection. Supabase does not negotiate small TLS fragments, so a plain download
   would need a 16 KB receive buffer (about 33 KB of heap in total, close to the
   OOM reported for `ESPhttpUpdate` on Core 3.1.1/3.1.2, esp8266/Arduino#8981);
   ranges keep every record within a 4 KB buffer (about 22 KB in total).
3. **Verification.** `tools/build_signed_ota.sh` appends the signature with the
   Core's `signing.py`. The Updater checks it before activating the image; the
   verifier is installed only for that update, so the BearSSL second stack is not
   held while idle. A missing or wrong signature discards the image and the
   current firmware keeps running. The image must also contain the text marker
   `TIMBRE_BUILD=<N>;` of the announced build (from `TIMBRE_FIRMWARE_BUILD`), so
   a misnamed file or an older signed image is never activated.
4. **Restart.** The verified image is staged and the device restarts the next time
   it is idle; eboot copies the image on boot.

A bell press cancels a download in progress (retried 10 minutes later); with
6-second network timeouts, a press waits at most a few seconds. Only a strictly
higher build is installed (anti-downgrade). Network or memory problems are
retried on the next hourly check; a build that is wrong in itself (signature,
build marker, size) is skipped for 6 hours, or retried at once with the `ota`
serial command.

## Remote diagnostics

From build 112 the device can be followed without a cable:

- **Health.** Every check also sends `encendido` (uptime in seconds), `reinicio`,
  `excepcion` and `epc1` (the ESP8266 reset reason and, after a crash, the
  exception and address) and `avisos`/`errores` (count of `[WARN]` and `[ERROR]`
  lines since boot). The function logs them and keeps the last report.
- **Log lines.** `LogCapture` redirects `Serial` (from `AppTypes.h`) through a tee
  that keeps the last ~1.3 KB of console lines in RAM, each prefixed with the
  epoch once NTP has set the clock (the uptime in seconds before that, and in
  build 112); periodic heartbeat, memory and status lines are skipped. From
  build 113 the last `[WARN]` and `[ERROR]` lines are also kept apart (256 B) and
  sent as `problemas`, so a bell session cannot push them out. The lines go with
  the next check when a `[WARN]` or `[ERROR]` line appeared since the last
  upload, or on request. The function stores them for 7 days with the
  local time of each line. `registro` on the serial console prints what would be
  sent.
- **Commands.** The reply of a check may carry one command from a fixed list:
  `logs` (upload the lines now), `prueba` (a neutral low-priority test
  notification with the camera photo, the same path as a bell; also available as
  the `prueba` serial command), `ota` (check again, even for a build that failed
  recently) and `reiniciar` (restart when idle). Anything else is ignored and
  logged. They are queued in the backend (hogarapp `docs/timbre.md`, "Diagnóstico
  remoto") and run within 10 minutes.

- **Visits.** From build 113 the check also carries the finished visits
  (`visitas`, see `ARCHITECTURE.md#visit-history`). The function answers with
  an error if it cannot store them, so they are sent again on the next check.

## Limits

- **No automatic rollback.** If a new build boots but cannot reach the function,
  only USB recovers the device. Keep the OTA path working in every build, and
  test changes to networking, TLS or OTA code over USB first.
- **The image contains `Secrets.h`** (Wi-Fi, ntfy topic, function key). It is kept
  in a private bucket and must never be published.
- **Memory.** The download requires at least 24 KB free heap and an 8 KB block;
  otherwise the device reports `sin_memoria`. After the first notifications with
  a photo the heap stays about 2.4 KB lower, below that limit. From build 114 the
  device then restarts once, when idle and after its queued visits are sent, and
  downloads the build two minutes after boot (`restart_to_free_memory`). A mark
  in RTC user memory (block 120; blocks 0-31 hold the eboot command) keeps it to
  one restart per build; after it, the first check reports `reinicio_memoria`.
  A requested `logs` or `prueba` runs before that restart. Builds up to 113
  need a remote `reiniciar` instead.

## Keys

- Private key: `~/.config/timbre-ota/private.key`, outside the repository. Keep an
  offline backup. Losing it means flashing a new public key over USB.
- Public key: `SmartDoorbell/OtaPublicKey.h`.
- Do not place `public.key` or `private.key` in `SmartDoorbell/`: the Core would
  enable its always-on signing mode, which keeps the BearSSL stack allocated.

Create a new pair only together with a USB flash of the matching public key:

```sh
(umask 077; mkdir -p ~/.config/timbre-ota && openssl genrsa -out ~/.config/timbre-ota/private.key 2048)
```

## Publishing a build

1. Increase `TIMBRE_FIRMWARE_BUILD` in `AppConfig.h` (and `kFirmwareVersion`,
   with its changelog entry).
2. `tools/build_signed_ota.sh` checks that `Secrets.h` has a real function URL and
   key (and tries the key against the function), then builds, signs and verifies
   `out/timbre-<build>.bin`, including its build marker. Upload the file with
   exactly that name: the device rejects an image whose marker differs.
3. Upload it from the hogarapp `app/` folder:

   ```sh
   npx supabase storage cp out/timbre-<build>.bin ss:///timbre-firmware/timbre-<build>.bin \
     --remote=<ref> --content-type application/octet-stream --experimental
   ```

4. The device installs it within 10 minutes (at once with `ota` on the serial
   console, or with the `ota` remote command). `otastatus` shows the build, the
   last published build, the last error, the uptime and the warning and error
   counts.
