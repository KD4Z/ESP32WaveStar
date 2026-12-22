# Plan: support the Waveshare ESP32-S3-Touch-AMOLED-2.16 next to the Touch-LCD-3.49

## Context

ESPWaveStar is written for one board, the ESP32-S3-Touch-LCD-3.49 (640x172 strip). The user asked whether the
ESP32-S3-Touch-AMOLED-2.16 (square display) could run the same project, and if the differences are small, how to
restructure so a board configuration file picks the target, with room for later boards built from the same blocks
(ESP32-S3 + ES8311/ES7210 audio + QMI8658 accelerometer).

Sources: Waveshare wiki pages for both boards (fetched this session), `docs/ARCHITECTURE.md`, `hw/*`, `ui/Ui.h`, `build.sh`.
"Branch configuration file" is read as a *build-time board file* on one branch, not a git branch per device
(separate branches would drift apart on the 90 % that is shared).

## Finding: yes, the 2.16 can run this project

Everything that matters to the product (IAX2, audio path, jitter buffer, Wi-Fi, web UI, scheduler, macros) is hardware-independent
or runs on silicon both boards share. The differences are in the display, touch, power and a few pins.

| Area | LCD-3.49 (today) | AMOLED-2.16 | Impact |
|---|---|---|---|
| SoC / memory | ESP32-S3R8, 8 MB OPI PSRAM, 16 MB flash | same | none: same FQBN, same `partitions.csv` |
| Display | AXS15231B IPS, 172x640, QSPI, LCD_CS 9 / SCK 10 / D0-3 11-14, RST 21 (V1) or EXIO5 (V2), PWM backlight (GPIO 8 or 42) | **CO5300 AMOLED, 480x480 square, QSPI**, CS 12 / SCK 38 / D0-3 4-7, RST 39, **no backlight** (brightness is a panel command) | new panel driver + brightness path; frame is 460 KB (PSRAM is fine), full push ~25 ms vs ~12 ms |
| "Smaller" | 3.49" | 2.16" | smaller panel but **2.1x more pixels** (230 k vs 110 k): similar pixel density, so existing font sizes carry over |
| Touch | AXS15231B, own I2C bus 17/18, addr 0x3B, INT on expander, edge-squash correction (`TouchMap.h`) | **CST9220**, on the shared I2C bus, INT GPIO 11, RST GPIO 40 | new touch driver; edge map probably identity (measure) |
| I2C | two buses: main 47/48, touch 17/18 | one bus: SDA 15, SCL 14 (touch, PMU, IMU, RTC, both codecs) | `I2cBus` already takes pins: reuse |
| Audio codecs | ES8311 (0x18) + ES7210 (0x40) | **same two chips** | `Codecs.cpp`, `AudioIo.cpp`, DSP, `MicMix` unchanged; only pins differ |
| I2S pins | MCLK 7, BCLK 15, LRCK 46, DOUT 45, DIN 6 | MCLK 42, BCLK 9, LRCK 45, DOUT 8, DIN 10 | pin table |
| Speaker amp enable | TCA9554 EXIO7 | **GPIO 46** (PA_CTRL) | board hook `setAmp()` |
| IO expander | TCA9554 (battery latch EXIO6, amp, V2 backlight enable) | none documented (an example lists an XCA9554 library; unconfirmed) | expander becomes 3.49-only; confirm on schematic / I2C scan |
| Power | ADC divider on GPIO 4, charge inferred from voltage trend, power latch via EXIO6 | **AXP2101 PMU**: real battery %, charge state, soft power-off, PWR key | new `Power` impl; better data than today |
| IMU | QMI8658 (0x6B/0x6A) | **QMI8658** | `Imu.cpp` unchanged; axis mapping via existing `imuRot` |
| RTC / SD | PCF85063, TF slot | PCF85063, TF slot | unused by the project today |
| Buttons | BOOT GPIO 0, PWR GPIO 16 | BOOT GPIO 0, KEY3 GPIO 18, PWR through the PMU | BOOT stays the PTT key on both; "PWR" source differs |
| Shape | one strip, two layouts (landscape / portrait) | square: one layout, four rotations | **largest piece of work** |

Size of the gap: audio, IMU, SoC, build settings = no work. Display, touch, power, buttons = three driver swaps behind interfaces.
UI = a new square layout for every screen (about 1460 lines in `ui/Ui.cpp`, layouts hard-coded as pixel rects with a `bool p` portrait flag, 33 uses).

Unconfirmed from the wiki (must be checked before coding the 2.16 side): I2C addresses of CST9220 / AXP2101 / QMI8658, whether an expander
exists, CO5300 offset and init sequence, what the AXP2101 rails feed (codec, amp, panel). Sources: the V-board schematic PDF, Waveshare's example `pin_config.h`, or an I2C scan on a real board.

## Recommended design: compile-time board selection behind small interfaces

Compile-time (one binary per board), not runtime detection: pins and drivers differ, an OTA image for the wrong board must not boot with the wrong pin map, and it keeps the binary small.

### 1. Board file
- `boards/<id>/board.json`: `{ "id": "lcd349", "name": "...", "fqbn_options": "...", "display": {"w":640,"h":172,"kind":"strip"} }`
- `boards/<id>/BoardPins.h`: pin and I2C-address constants (today's `hw/Pins.h` moves into `boards/lcd349/`).
- Repo-root `board.json` (checked in, default `lcd349`) names the active board; `./build.sh -b amoled216` overrides it. `build.sh` reads the file, passes `-DBOARD_<ID>` and the FQBN options, and builds into `build/<id>/` so boards never mix.
- Version and OTA: embed the board id in the firmware and refuse OTA uploads for another board; `/api/status` already reports `board`.

### 2. Hardware interfaces (`firmware/src/hw/`)
`App` talks to one `hw::Board` object (created by a per-board factory) instead of `Display`, `Expander`, `Battery`, `TouchPanel` directly:
- `IDisplay`: `width() height() begin() push(frame, Orient) setBrightness(pct) revision()`; `Caps` says AMOLED vs backlit (the screensaver can blank an AMOLED fully).
- `ITouch`: `begin() read(x, y)` returns pixels in the frame of the board's default orientation; the per-board correction (`TouchMap.h`) lives inside the 3.49 driver, `App.cpp:454` stops knowing about raw counts.
- `IPower`: `begin() poll(now) percent() volts() charging() powerOff() keepAlive()`; 3.49 = ADC + TCA9554 latch, 2.16 = AXP2101 (via XPowersLib or own register code).
- `Board::setAmp(bool)`, `Board::powerKey()` (GPIO 16 vs PMU key IRQ), `Board::buttons` (shared `Buttons` class, pins from the board).
- Shared and parameterised only by pins: `I2cBus`, `Es8311`, `Es7210`, `AudioIo`, `Imu`, `Buttons`.
- Virtual interfaces are fine (called at tens of Hz); each board's `.cpp` is wrapped in `#if BOARD_xxx` because arduino-cli compiles everything under `src/`.

Layout: `boards/lcd349/{BoardPins.h,Board.cpp,Display.cpp,TouchAxs.cpp,PowerAdc.cpp,ExternLib/axs15231b}` and `boards/amoled216/{BoardPins.h,Board.cpp,DisplayCo5300.cpp,TouchCst9220.cpp,PowerAxp2101.cpp}`.

### 3. UI geometry (portable, host-tested)
- New `ui/Geometry.h`: `struct Geo { int w, h; Kind kind; }` with `Kind { StripLandscape, StripPortrait, Square }`, replacing `constexpr W, H` in `ui/Ui.h` and the `bool p` argument of every `MainLayout`/`FavLayout`/`MacLayout` function and the 33 `portrait` branches in `Ui.cpp`.
- `ui::Model` carries the `Geo`; `Canvas` and the framebuffer in `App.cpp:45,553` take their size from `Board`.
- `ui/Orient.h`: `touchToFrame` takes width/height instead of 639/171; for `Square` the four orientations are plain 90-degree rotations of one layout. The CO5300 rotates in hardware (MADCTL) or by a copy in `push`.
- Square layout (480x480) for Boot, Update, WifiSetup, Main, Settings (tab rail + panes), Scheduler/Macro editors, Favorites, Macro chooser, TouchTest. Main screen idea: status row on top, node field + 4x4 DTMF pad (as in portrait, larger keys), TALK/Mute/Connect row at the bottom. Dark background throughout (AMOLED: black pixels draw no power).
- AMOLED care: the screensaver (`renderSaver`) should blank or move content; the static status card is a burn-in risk.

### 4. Tests
- `test/run_all.sh` renders every screen for every board profile (`tools/ui_preview` gets `--board`), so the square layout is reviewable as PNGs without hardware.
- Add a layout test that each hit rectangle lies inside the frame and hit-tests agree with drawing, per geometry.

## Phases

0. **Confirm the 2.16 unknowns** (schematic / `pin_config.h` / I2C scan). Needs the board or the Waveshare example package.
1. **Pure refactor, no behaviour change on the 3.49**: board file + `build.sh -b`, move pins into `boards/lcd349`, introduce the interfaces and `Board`, move touch correction and power into the drivers. Gate: golden render of all existing screens is byte-identical before/after, `test/run_all.sh` passes, firmware size within a few hundred bytes, one on-board smoke test (touch, audio loop, battery, orientation).
2. **Geometry refactor**: `Geo` replaces `W/H/p`; still only the two strip layouts; same golden check.
3. **2.16 port**: `amoled216` board (CO5300 driver, CST9220 touch, AXP2101 power, pins), square layouts, brightness/screensaver behaviour. Gate: host renders reviewed, then bring-up on a real board in order: display, touch, I2C scan, audio loopback (`/api/cmd` loopback), IMU rotation, battery, call to parrot node 2002.
4. **Docs and housekeeping**: `docs/ARCHITECTURE.md` (hardware section, boards), `docs/REQUIREMENTS.md` (2.16 rows as "untested on hardware"), `README.md`, `CLAUDE.md` (build command `-b`, rule that `ui/` takes `Geo`, boards dir may use Arduino headers), and `NOTICE` for new third-party code.
5. **Adding a further board later**: copy `boards/<existing>`, fill `BoardPins.h`, implement only the interfaces whose chip differs (panel, touch, PMU), add a `Geo` kind if the shape is new, add its render profile. Boards with an RGB parallel panel fit `IDisplay` but need a different push path.

## Risks and open items
- No touch-driver reference in-tree for CST9220; use SensorLib's CST92xx driver (Waveshare's choice, check its licence) as the register reference. CO5300: Espressif's `esp_lcd_co5300` component or Arduino_GFX init sequence, vendored the way `ExternLib/axs15231b` is. Both go into `NOTICE`.
- Full-frame push on the 2.16 is about twice as long; if the 20 ms audio loop or UI feel suffers, add dirty-rectangle pushes (`IDisplay::push` with a rect).
- PWR long-press power-off semantics differ (AXP2101 can do it in hardware); needs a decision on what KEY3 does (suggest: screen on/off, same as PWR tap on the 3.49).
- Everything in the 2.16 port is untested on hardware until a board is available; mark it that way in `REQUIREMENTS.md`.

## Critical files
`build.sh`, `firmware/src/hw/{Pins.h,Display.*,Expander.*,Battery.*,TouchPanel.*,TouchMap.h,Buttons.*}`, `firmware/src/app/App.cpp` (lines ~42-75, 266-274, 440-460, 553-555, 627-650),
`firmware/src/ui/{Ui.h,Ui.cpp,UiModel.h,Orient.h}`, `tools/ui_preview.cpp`, `test/run_all.sh`, `test/host/unit_tests.cpp`, `docs/*`, `CLAUDE.md`, `NOTICE`.

## Verification
- Phase 1/2: render all screens before the change, hash the PPMs, re-render after: identical. `test/run_all.sh` green. `./build.sh` (3.49) compiles; flash and exercise on the 3.49.
- Phase 3: `./build.sh -b amoled216` compiles; host renders of the square layouts reviewed as PNGs; then the on-board bring-up sequence above.
