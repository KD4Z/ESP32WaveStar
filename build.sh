#!/usr/bin/env bash
# Build (and optionally flash) ESPWaveStar for the Waveshare ESP32-S3-Touch-LCD-3.49.
#
#   ./build.sh                     compile only; outputs in build/; bumps the build number in version.json
#   ./build.sh                     also writes build/release/espwavestar-<board>-<version>.bin and its .sha256: attach both to a release
#   ./build.sh /dev/ttyACM0        compile and upload over USB (the build number is not bumped)
#
# version.json holds major.minor.build; edit major and minor by hand, the build number counts up on every plain build.
#
# Needs arduino-cli with esp32:esp32@3.3.12.
# The flash layout is firmware/partitions.csv (picked up from the sketch folder). Flashing REPLACES whatever firmware is on the board (e.g. Phosphor): there is no automatic backup.
set -euo pipefail
cd "$(cd "$(dirname "$0")" && pwd)"

TARGET="${1:-}"
SKETCH="firmware"
BUILD="build"
FQBN="esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CDCOnBoot=cdc"
# the git string; version.json changes on every build, so it does not count towards "-dirty"
if [[ -n "${WAVESTAR_VERSION:-}" ]]; then VERSION="$WAVESTAR_VERSION"
else
  VERSION="$(git describe --tags --always 2>/dev/null || echo dev)"
  [[ -z "$(git status --porcelain -- . ':!version.json' 2>/dev/null)" ]] || VERSION="$VERSION-dirty"
fi
# a plain build counts up; a flash run reuses the number of the last build
if [[ -z "$TARGET" ]]; then BUILDNUM="$(python3 tools/version.py next)"
else BUILDNUM="$(python3 -c "import json;v=json.load(open('version.json'));print('%d.%d.%d'%(v['major'],v['minor'],v['build']))")"; fi
# the compile date goes in a generated header (not a -D flag, which would rebuild every file each time); rewritten only when it changes
STAMP="firmware/src/app/BuildStamp.h"
NEWSTAMP="#define FW_BUILD_DATE \"$(date '+%Y-%m-%d %H:%M')\""$'\n'"#define FW_BUILD_NUM \"$BUILDNUM\""
[[ "$(cat "$STAMP" 2>/dev/null)" == "$NEWSTAMP" ]] || echo "$NEWSTAMP" > "$STAMP"
python3 tools/check_config_fields.py

command -v arduino-cli >/dev/null || { echo "arduino-cli not found: https://arduino.github.io/arduino-cli/"; exit 1; }

arduino-cli compile --fqbn "$FQBN" \
  --build-property "compiler.cpp.extra_flags=-DFW_VERSION=\"${VERSION}\" -Wno-missing-field-initializers" \
  --build-property "upload.maximum_size=4194304" \
  --build-path "$BUILD" "$SKETCH"

[[ -n "$TARGET" ]] || python3 tools/version.py commit  # only after a successful compile
echo "Version: $BUILDNUM  ($VERSION)"
echo "Built:   $BUILD/$SKETCH.ino.bin"

# the files of a release: the image under the name the updater looks for, and its SHA-256 (upload both)
BOARD="$(sed -n 's/.*BOARD_ID = "\(.*\)";.*/\1/p' firmware/src/net/Release.h)"
REL="$BUILD/release"; IMG="espwavestar-$BOARD-$BUILDNUM.bin"
mkdir -p "$REL"; rm -f "$REL"/espwavestar-*
cp "$BUILD/$SKETCH.ino.bin" "$REL/$IMG"
(cd "$REL" && sha256sum "$IMG" > "$IMG.sha256")
echo "Release: $REL/$IMG  and  $IMG.sha256  (attach both to the release, tag v$BUILDNUM)"

if [[ "$TARGET" == /dev/* ]]; then
  arduino-cli upload --fqbn "$FQBN" --port "$TARGET" --input-dir "$BUILD" "$SKETCH"
fi
