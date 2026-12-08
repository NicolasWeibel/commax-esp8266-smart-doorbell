#!/usr/bin/env bash
# Builds the firmware and signs it for OTA (docs/OTA.md).
#
# Output: out/timbre-<build>.bin, signed with the private key kept outside the
# repository, plus the unsigned build/ota/SmartDoorbell.ino.bin for USB flashing.
# The image contains Secrets.h: never publish it anywhere public.
#
# Before building it checks that the image will be able to update again: the
# function URL and key in Secrets.h must be real, and the key is tried against
# the function (set OTA_SKIP_ONLINE_CHECK=1 only for local test builds).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
KEY="${OTA_PRIVATE_KEY:-$HOME/.config/timbre-ota/private.key}"
CORE="${ESP8266_CORE:-$HOME/.arduino15/packages/esp8266/hardware/esp8266/3.1.2}"
ARDUINO_CLI="${ARDUINO_CLI:-arduino-cli}"
FQBN="esp8266:esp8266:d1_mini:xtal=160,eesz=4M2M"
BUILD_DIR="$ROOT/build/ota"
OUT_DIR="$ROOT/out"

fail() { echo "ERROR: $*" >&2; exit 1; }

[ -f "$KEY" ] || fail "missing private key $KEY (see docs/OTA.md)"
[ ! -e "$ROOT/SmartDoorbell/private.key" ] || \
  fail "SmartDoorbell/private.key must not exist: the key lives outside the repository"
[ ! -e "$ROOT/SmartDoorbell/public.key" ] || \
  fail "SmartDoorbell/public.key would enable the core's always-on signing; remove it"
[ -f "$ROOT/SmartDoorbell/Secrets.h" ] || fail "missing SmartDoorbell/Secrets.h"

BUILD_NUMBER="$(sed -n 's/^#define TIMBRE_FIRMWARE_BUILD \([0-9][0-9]*\)$/\1/p' "$ROOT/SmartDoorbell/AppConfig.h")"
[ -n "$BUILD_NUMBER" ] || fail "TIMBRE_FIRMWARE_BUILD not found in AppConfig.h"

# Same rules as OtaUpdater::begin(), plus an online check of the key. Without a
# working URL and key the new image could only be recovered over USB. Nothing
# secret is printed.
python3 -I - "$ROOT/SmartDoorbell/Secrets.h" "$BUILD_NUMBER" "${OTA_SKIP_ONLINE_CHECK:-0}" <<'EOF'
import json, re, sys, urllib.request, urllib.error
text = open(sys.argv[1], encoding="utf-8").read()
def value(name):
    m = re.search(r'^\s*constexpr\s+char\s+' + name + r'\[\]\s*=\s*"([^"]*)"\s*;', text, re.M)
    return m.group(1) if m else None
url, key = value("kTimbreFunctionUrl"), value("kTimbreKey")
if not url or not url.startswith("https://") or "YOUR_" in url:
    sys.exit("ERROR: kTimbreFunctionUrl in Secrets.h is missing, empty or a placeholder")
if not key or len(key) < 16 or "YOUR_" in key:
    sys.exit("ERROR: kTimbreKey in Secrets.h is missing, shorter than 16 characters or a placeholder")
if sys.argv[3] == "1":
    print("Online key check skipped (OTA_SKIP_ONLINE_CHECK=1)")
    sys.exit(0)
body = json.dumps({"accion": "firmware", "version": int(sys.argv[2])}).encode()
request = urllib.request.Request(url, data=body, method="POST",
    headers={"Content-Type": "application/json", "x-clave-timbre": key})
try:
    with urllib.request.urlopen(request, timeout=20) as response:
        reply = json.load(response)
except urllib.error.HTTPError as e:
    sys.exit(f"ERROR: the function rejected the key in Secrets.h (HTTP {e.code})")
except Exception as e:
    sys.exit(f"ERROR: could not reach the function: {type(e).__name__}")
if not isinstance(reply.get("version"), int):
    sys.exit("ERROR: unexpected reply from the function")
print(f"Function reachable with the Secrets.h key; published build {reply['version']}")
EOF

# The private key must match the public key compiled into the firmware.
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
sed -n '/-----BEGIN PUBLIC KEY-----/,/-----END PUBLIC KEY-----/p' \
  "$ROOT/SmartDoorbell/OtaPublicKey.h" | sed 's/^.*R"KEY(//' > "$TMP/embedded.pem"
openssl rsa -in "$KEY" -pubout -out "$TMP/derived.pem" 2>/dev/null
cmp -s <(openssl pkey -pubin -in "$TMP/embedded.pem" -outform DER) \
       <(openssl pkey -pubin -in "$TMP/derived.pem" -outform DER) || \
  fail "private key does not match SmartDoorbell/OtaPublicKey.h"

"$ARDUINO_CLI" compile --fqbn "$FQBN" --build-path "$BUILD_DIR" "$ROOT/SmartDoorbell"

mkdir -p "$OUT_DIR"
SIGNED="$OUT_DIR/timbre-$BUILD_NUMBER.bin"
(umask 077; python3 -I "$CORE/tools/signing.py" --mode sign --privatekey "$KEY" \
  --bin "$BUILD_DIR/SmartDoorbell.ino.bin" --out "$SIGNED")

# Checks the appended signature the same way the Updater does:
# [image][signature][u32 little-endian signature length].
python3 -I - "$SIGNED" "$TMP" <<'EOF'
import struct, sys
data = open(sys.argv[1], "rb").read()
length = struct.unpack("<L", data[-4:])[0]
if length != 256:
    sys.exit(f"unexpected signature length {length}")
open(sys.argv[2] + "/image", "wb").write(data[:-4 - length])
open(sys.argv[2] + "/signature", "wb").write(data[-4 - length:-4])
EOF
openssl dgst -sha256 -verify "$TMP/embedded.pem" -signature "$TMP/signature" "$TMP/image" >/dev/null || \
  fail "signature verification failed"
cmp -s "$TMP/image" "$BUILD_DIR/SmartDoorbell.ino.bin" || fail "signed image differs from the build"
# The device installs an image only if it carries the marker of the announced build.
LC_ALL=C grep -aq "TIMBRE_BUILD=$BUILD_NUMBER;" "$TMP/image" || fail "build marker missing from the image"

echo "Build $BUILD_NUMBER signed and verified: $SIGNED ($(stat -c %s "$SIGNED") bytes)"
echo "USB image (unsigned): $BUILD_DIR/SmartDoorbell.ino.bin"
