#!/usr/bin/env bash
# Build (and optionally flash) ESPWaveStar for the Waveshare ESP32-S3-Touch-LCD-3.49.
#
#   ./build.sh                     compile only; outputs in build/; allocates the next build number in version.json (even if the compile fails)
#   ./build.sh --release           for shipping: refuses to run with uncommitted changes, allocates the number, commits version.json
#                                  ("Build x.y.z") and tags it vx.y.z, then compiles, so the version string is exactly that tag (no -dirty).
#                                  Nothing is pushed: `git push --follow-tags` when you are happy. If the compile fails the tag is removed again.
#   ./build.sh /dev/ttyACM0        compile and upload over USB (the build number is not bumped)
#   both plain and --release also write build/release/espwavestar-<board>-<version>.bin and its .sha256: attach both to a release,
#   and espwavestar-full-<board>-<version>.bin (bootloader + partitions + app, flashed at 0x0 for the FIRST install; see README).
#   The full image is deliberately named so the self-updater (prefix espwavestar-<board>-) never picks it. Attach it too.
#
# version.json holds major.minor.build; edit major and minor by hand, the build number counts up on every plain build.
#
# Needs arduino-cli with esp32:esp32@3.3.12.
# The flash layout is firmware/partitions.csv (picked up from the sketch folder). Flashing REPLACES whatever firmware is on the board (e.g. Phosphor): there is no automatic backup.
set -euo pipefail
cd "$(cd "$(dirname "$0")" && pwd)"

RELEASE=0
[[ "${1:-}" == "--release" ]] && { RELEASE=1; shift; }
TARGET="${1:-}"
SKETCH="firmware"
BUILD="build"
FQBN="esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CDCOnBoot=cdc"
# a plain build allocates its number up front (so a build that fails still used it); a flash run reuses the number of the last build
if [[ -z "$TARGET" || $RELEASE == 1 ]]; then
  if [[ $RELEASE == 1 ]]; then
    [[ -z "$(git status --porcelain -- . ':!version.json')" ]] || { echo "--release needs a clean tree: commit or stash your changes first"; git status --short -- . ':!version.json'; exit 1; }
  fi
  BUILDNUM="$(python3 tools/version.py bump)"
  if [[ $RELEASE == 1 ]]; then
    ! git rev-parse -q --verify "refs/tags/v$BUILDNUM" >/dev/null || { echo "tag v$BUILDNUM exists already"; exit 1; }
    git commit -q --only version.json -m "Build $BUILDNUM"
    git tag "v$BUILDNUM"
    trap 'echo "compile failed: removing tag v'"$BUILDNUM"'"; git tag -d "v'"$BUILDNUM"'" >/dev/null' ERR  # the number stays used; the Build commit stays
  fi
else BUILDNUM="$(python3 -c "import json;v=json.load(open('version.json'));print('%d.%d.%d'%(v['major'],v['minor'],v['build']))")"; fi
# the git string; uncommitted changes to the sources add "-dirty" (version.json does not count: it changes on every build)
if [[ -n "${WAVESTAR_VERSION:-}" ]]; then VERSION="$WAVESTAR_VERSION"
else
  VERSION="$(git describe --tags --always 2>/dev/null || echo dev)"
  [[ -z "$(git status --porcelain -- . ':!version.json' 2>/dev/null)" ]] || VERSION="$VERSION-dirty"
fi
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

trap - ERR
echo "Version: $BUILDNUM  ($VERSION)"
echo "Built:   $BUILD/$SKETCH.ino.bin"

# the files of a release: the image under the name the updater looks for, and its SHA-256 (upload both)
BOARD="$(sed -n 's/.*BOARD_ID = "\(.*\)";.*/\1/p' firmware/src/net/Release.h)"
REL="$BUILD/release"; IMG="espwavestar-$BOARD-$BUILDNUM.bin"
mkdir -p "$REL"; rm -f "$REL"/espwavestar-*
cp "$BUILD/$SKETCH.ino.bin" "$REL/$IMG"
(cd "$REL" && sha256sum "$IMG" > "$IMG.sha256")
echo "Release: $REL/$IMG  and  $IMG.sha256  (attach both to the release, tag v$BUILDNUM)"
FULL="espwavestar-full-$BOARD-$BUILDNUM.bin"
cp "$BUILD/$SKETCH.ino.merged.bin" "$REL/$FULL"
(cd "$REL" && sha256sum "$FULL" > "$FULL.sha256")
echo "First-install image: $REL/$FULL  (+ .sha256; flash at 0x0, attach to the release too)"
[[ $RELEASE == 0 ]] || echo "Tagged v$BUILDNUM. Publish it with: git push --follow-tags"

if [[ "$TARGET" == /dev/* ]]; then
  arduino-cli upload --fqbn "$FQBN" --port "$TARGET" --input-dir "$BUILD" "$SKETCH"
fi
