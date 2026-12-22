# CLAUDE.md

ESPWaveStar: AllStarLink radioless node client (IAX2, ulaw) for the Waveshare ESP32-S3-Touch-LCD-3.49. Arduino framework, one board.
Read `docs/ARCHITECTURE.md` first; `docs/REQUIREMENTS.md` says what is done and what is untested on hardware.

## Commands
```bash
test/run_all.sh        # host tests: unit, IAX2 client vs. tools/mock_asl_hub.py, UI render. Run after touching dsp/, iax/, gfx/, ui/, net/Dns.h, net/Favorites.h, net/Schedule.h
./build.sh             # compile the firmware (arduino-cli, esp32:esp32@3.3.12); ./build.sh /dev/ttyACM0 flashes and REPLACES the board's firmware
# a plain ./build.sh allocates the next build number in version.json before it compiles; flashing does not bump. "-dirty" in the version means uncommitted source changes. ./build.sh --release (clean tree only) also commits version.json, tags vX.Y.Z and builds exactly that; push yourself with git push --follow-tags
python3 tools/gen_fonts.py   # regenerate firmware/src/gfx/FontData.cpp (do not edit it by hand)
```

## Rules of the code
- `dsp/ iax/ gfx/ ui/`, `net/Dns.h`, `net/Favorites.h` and `net/Schedule.h` must stay free of Arduino headers: they are compiled by the host tests.
- The IAX2 client has no clock, thread or socket of its own; time comes in as `nowMs`. Keep it that way.
- Arduino defines macros such as `ANALOG`, `INPUT`, `LOW`: do not use those names for constants.
- The protocol was written from RFC 5456 and has never met a real ASL node: when a live capture disagrees with the mock hub, fix both.
- `NOTICE` lists every third-party component. When you add or drop a library, vendored file or generated asset, update it; `tools/check_notice.py` (run by `test/run_all.sh`) catches the known ones.
