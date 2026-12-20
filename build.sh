#!/usr/bin/env bash
# Build (and optionally flash) ESPWaveStar for the Waveshare ESP32-S3-Touch-LCD-3.49.
#
#   ./build.sh                     compile only; outputs in build/
#   ./build.sh /dev/ttyACM0        compile and upload over USB
#
# Needs arduino-cli with esp32:esp32@3.3.12; the WiFiManager library is installed below.
# The flash layout is firmware/partitions.csv (picked up from the sketch folder). Flashing REPLACES whatever firmware is on the board (e.g. Phosphor): there is no automatic backup.
set -euo pipefail
cd "$(cd "$(dirname "$0")" && pwd)"

TARGET="${1:-}"
SKETCH="firmware"
BUILD="build"
FQBN="esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CDCOnBoot=cdc"
VERSION="${WAVESTAR_VERSION:-$(git describe --tags --always --dirty 2>/dev/null || echo dev)}"
# the compile date goes in a generated header (not a -D flag, which would rebuild every file each time); rewritten only when it changes
STAMP="firmware/src/app/BuildStamp.h"
NEWSTAMP="#define FW_BUILD_DATE \"$(date '+%Y-%m-%d %H:%M')\""
[[ "$(cat "$STAMP" 2>/dev/null)" == "$NEWSTAMP" ]] || echo "$NEWSTAMP" > "$STAMP"
python3 tools/check_config_fields.py
WIFIMANAGER_VERSION="2.0.17"

command -v arduino-cli >/dev/null || { echo "arduino-cli not found: https://arduino.github.io/arduino-cli/"; exit 1; }
arduino-cli lib install "WiFiManager@${WIFIMANAGER_VERSION}"

arduino-cli compile --fqbn "$FQBN" \
  --build-property "compiler.cpp.extra_flags=-DFW_VERSION=\"${VERSION}\" -Wno-missing-field-initializers" \
  --build-property "upload.maximum_size=4194304" \
  --build-path "$BUILD" "$SKETCH"

echo "Version: $VERSION"
echo "Built:   $BUILD/$SKETCH.ino.bin"

if [[ "$TARGET" == /dev/* ]]; then
  arduino-cli upload --fqbn "$FQBN" --port "$TARGET" --input-dir "$BUILD" "$SKETCH"
fi
