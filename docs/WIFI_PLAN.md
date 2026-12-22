# Plan: replace WiFiManager with our own Wi-Fi setup and 4-slot credential store

**Status (2026-12-22): implemented, compiles, credential logic tested on the host; everything under "On the board" below is still to do.**

## Context
WiFiManager (tzapu, MIT) runs the setup portal and stores one network in the Wi-Fi stack's own NVS. We want to drop it and own the flow:
same user-visible steps (AP, screen instructions, page at 192.168.4.1), plus a site survey with tap-to-fill, four stored credential pairs
with ordered round-robin connect at boot, and CRUD/reorder on the admin web page. WiFiManager touches only `App` (`App.h`, `App.cpp`), `build.sh`, `NOTICE`,
`tools/check_notice.py`, `docs/PROVENANCE.md` and docs text; the Settings "Wi-Fi setup" button, the WifiSetup screen and the web "Forget Wi-Fi" command are the entry points.

## Decisions (from the user)
- After 6 failed rounds: stop, show the existing red no-Wi-Fi state, **no AP**. A reboot or Settings → Wi-Fi setup is the way out.
- Wi-Fi lost after a good boot: same rotation (start at the slot that was connected, 6 rounds, then stop). Replaces the endless 15 s `WiFi.begin()`.
- Migrate the one network WiFiManager left in the stack's NVS into slot 1 once.
- 10 s per attempt.
- No credentials at all (fresh board, or after Forget): open the AP/portal and wait for ever (as today).

## Design

### 1. Credential store: `firmware/src/net/WifiCreds.h` (+ `.cpp` for NVS)
Pure logic header (no Arduino, host-testable, like `Favorites.h`/`Schedule.h`); NVS in a small `.cpp` or in App via `Preferences`.
- Namespace `wifi`, keys `s0..s3` (SSID, <=32), `p0..p3` (password, <=63; empty = open network) and `e0..e3` (enabled flag, default on). Slot order in storage IS the try order.
- Own namespace, not `Config`: avoids the `MAX_FIELDS=64` cap (`tools/check_config_fields.py`) and keeps `toText()` free of secrets.
- Pure functions (host tested): `validSsid/validPass`, `saveFromPortal(slots, ssid, pass)` = if SSID already present, update its password in place and set it enabled (no duplicate); else first empty slot; else overwrite slot 4; the saved slot is always enabled. `anyEnabled(slots)` helper. Also `move(i, dir)`, `remove(i)` (compact upward), `set(i, ssid, pass)`, `nextAttempt(order, round, idx)` rotation helper.
- Passwords write-only to the browser (project convention): API returns `pass_set=0|1`; an empty password on update means "keep", plus an explicit clear (open network) flag.
- Migration: on first boot with all slots empty and a marker key unset, read the saved SSID/password from the IDF (`esp_wifi_get_config(WIFI_IF_STA, ...)` after `WiFi.mode(WIFI_STA)`), store as slot 1, set marker. Set `WiFi.persistent(false)` afterwards so the stack no longer writes its own copy.

### 2. Connection manager: new `firmware/src/app/WifiLink.{h,cpp}` (Arduino side), used by `App`
Small state machine driven from `App::loop()`, non-blocking, no WiFiManager.
- `WiFi.persistent(false)`, `WiFi.setAutoReconnect(false)` (we own retries), hostname and `setSleep(false)` kept from `startWifi`.
- Boot: `WiFi.begin(ssid, pass)` for slot i (disabled slots are skipped like empty ones); wait up to 10 s polling `WL_CONNECTED` (loop keeps running; reset watchdog); on timeout/`WL_CONNECT_FAILED`/`NO_SSID_AVAIL` go to the next filled slot; after the last slot wrap to slot 1 and count a round; after 6 rounds state = GaveUp. Skip empty and disabled slots; no enabled slot at all (fresh board / Forget) → open portal.
- Splash status text shows progress, e.g. "Connecting to Wi-Fi 2/3…" (ssid optional).
- On Connected: `startServices()` and the existing "Ready to communicate!" splash path.
- Link loss while running (`WiFi.status() != WL_CONNECTED` for >~3 s, not in portal): restart the rotation beginning with the slot last connected, same 6 rounds, then GaveUp. Services (web/OTA) keep running; the IAX session already handles "no network" (`App.cpp` ~977, 1050, 1111, 1151 use `WiFi.status()`; unchanged).
- GaveUp: `m_.wifiBars` stays -1 so the existing red "no Wi-Fi" plate shows (`Ui.cpp:498`). Check this reads as a message; if only a colour, add a one-line "No Wi-Fi: reboot or Settings → Wi-Fi setup" on the Main/status line (small UI change + render test).

### 3. Setup portal: new `firmware/src/net/WifiPortal.{h,cpp}`
Replaces `openPortal/closePortal` + `wm_`.
- Start: stop web server and services (as `openPortal` does), `WiFi.mode(WIFI_AP_STA)` (STA kept so scans work), `WiFi.softAP(<effectiveHostname>)` open AP, IP 192.168.4.1 (default). `DNSServer` (core library, LGPL, add to `NOTICE`) answering every name with the AP IP for captive-portal pop-up; own `WebServer` on port 80 (the main `web::WebUi` is stopped during portal, so no clash).
- Routes: `/` single self-contained page (inline HTML/JS in PROGMEM like `WebPage.h`); `/scan` JSON; `/save` POST; captive-portal probe URLs (`/generate_204`, `/hotspot-detect.html`, `/connecttest.txt`, `/fwlink`, onNotFound) redirect to `/`.
- Site survey: `WiFi.scanNetworks(true)` (async) at start and on a "Rescan" button; page polls `/scan` until complete; list de-duplicated by SSID (keep strongest RSSI), sorted strongest first, hidden SSIDs dropped, shows signal bars and a lock icon. Tapping a row copies the SSID into the SSID field and focuses the password field. SSID can also be typed (hidden networks).
- `/save` (ssid, pass): validate, `WifiCreds::saveFromPortal` (rule: new SSID → next empty slot, all four full → overwrite slot 4; known SSID → update in place), persist to NVS, reply "Saved, restarting", then `ESP.restart()` after ~1 s. Boot then follows the normal path. (Rebooting means a manual portal opened while online also restarts; acceptable and simpler than today's `portalNeedsSave_` logic.)
- Same-radio caveat: scanning while the AP is up briefly disrupts the AP channel; scan once at start (before the user joins) and only on explicit Rescan, so the connected phone may drop for ~2 s on rescan. Note this on the page.
- Stop: tap anywhere on the screen / Back leaves without saving: `softAPdisconnect`, DNS/server stop, `WiFi.mode(WIFI_STA)`, resume `WifiLink` rotation (or `startServices()` if still connected).

### 4. `App` changes (`App.h`, `App.cpp`)
- Drop `#include <WiFiManager.h>`, `wm_`, `portalNeedsSave_`, `portalSaved_`; `startWifi(bool)` becomes: configure STA, migrate, if no slots → portal, else start `WifiLink`.
- `loop()`: `if (portal_) portal.process() else wifiLink.service(now)`; remove the 15 s `WiFi.begin()` retry and `lastWifiRetry_`.
- `Act::WifiSetup` (button, 200 ms deferred start) → portal.start; `Act::Back` on WifiSetup → portal.stop. Keep `m_.apName`, `m_.wifiOpening`.
- `forgetwifi` command: clear all four slots (and migration marker set so the stack copy is not re-imported), then restart → AP opens. Update its web confirm text.
- Settings → Network tab: show the connected SSID (already `m_.ssid`); optionally "slot n of N".

### 5. Web admin page: Wi-Fi networks card
- `WebUi.h`: add `wifiText()` / `applyWifi(body, err)` to `web::Api` plus routes `GET/POST /api/wifi`, modelled on `/api/favorites` and `/api/macros` (one line per slot, tab-separated: `ssid<TAB>pass_set<TAB>enabled` out; `ssid<TAB>pass<TAB>keep|clear<TAB>enabled` in; POST replaces the whole ordered list, so reorder/delete/edit are all one save). `App` implements them; admin auth already applies.
- `WebPage.h`: new "Wi-Fi networks" card beside Favorites/Macros: 4 rows (order number, **Enabled checkbox**, SSID, password with write-only hint and "clear", Up/Down, Delete). A disabled row keeps its SSID/password but is skipped when connecting. **Save is refused (button shows a message, nothing sent) unless at least one row is enabled**, Add (max 4, disabled when full), "Save networks", status text "currently connected to: X". Warn that changing the network in use takes effect at next reboot (do not drop the browser's own connection on save). Optional "Scan" button reusing `/api/wifi/scan` to pick SSIDs (skip if it risks the web connection: scanning in STA mode on the same channel is safe).
- Validation server-side (same rule re-checked, since the page is not trusted): at least one enabled slot, SSID 1–32 bytes, password 0 or 8–63 chars, no duplicate SSIDs, max 4.

### 6. Housekeeping
- `build.sh`: delete the `WIFIMANAGER_VERSION` line, the `arduino-cli lib install` line and the header comment mention.
- `NOTICE`: remove WiFiManager entry; add DNSServer under the Arduino-ESP32 core list. `tools/check_notice.py`: remove `'WiFiManager.h'`, add `'DNSServer.h': 'Arduino-ESP32 core'` style entry matching how `WiFiClientSecure.h` is mapped.
- `docs/PROVENANCE.md` (Wi-Fi portal row: "own implementation, DNSServer from core"), `docs/ARCHITECTURE.md` (portal, new files, "Not covered" list, loop-thread table), `docs/REQUIREMENTS.md` (rows 11–13: new status "implemented, untested on hardware" until tested), `README.md` first-run paragraph, `docs/TODO.md`.
- The `WifiSetup` screen text stays the same three steps; step 3 can read "Pick your network and enter its password". Re-run `test/run_all.sh` to regenerate `docs/screens/*wifi_setup*` if text changes.

## Critical files
`firmware/src/app/App.{h,cpp}` (startWifi/openPortal/closePortal/loop/forgetwifi), `firmware/src/net/WebUi.{h,cpp}`, `firmware/src/net/WebPage.h`,
new `net/WifiCreds.h`, `app/WifiLink.{h,cpp}`, `net/WifiPortal.{h,cpp}`, `ui/Ui.cpp` (no-Wi-Fi message, step text), `build.sh`, `NOTICE`, `tools/check_notice.py`, docs.
Reuse: `Favorites.h`/`Macros.h` pattern for the list store and its API; `Config::effectiveHostname()`; `App::startServices()`; existing watchdog (30 s, so reset it inside every wait); `ui` WifiSetup screen.

## Verification
1. Host (`test/run_all.sh`): add `WifiCreds.h` unit tests in `test/host/unit_tests.cpp`: save rule (empty slot, saved slot becomes enabled, duplicate SSID updates, full → slot 4), move/remove compaction, validation limits, API line parse/serialize with keep/clear semantics, `anyEnabled`/at-least-one-enabled rejection, rotation helper (4 slots, skips empty and disabled, 6 rounds then stops, start-from-slot). Keep it Arduino-free so it compiles there. Run `check_notice.py`, `check_config_fields.py`.
2. `./build.sh` compiles with no WiFiManager installed (uninstall the lib or build in a clean arduino-cli env to prove it).
3. On the board (mark REQUIREMENTS "tested" only after this):
   - Fresh/forgotten board: AP appears, phone captive pop-up opens page, survey lists nearby SSIDs, tap fills SSID, save → reboots → connects → main screen.
   - Save 4 distinct networks, then a 5th: slot 4 overwritten. Re-save an existing SSID: no duplicate.
   - Web page: add/edit/delete/reorder/enable-disable (disabled slot never tried; unchecking all is refused), save, reboot, confirm order honoured (put a bad slot 1, see fall-through to slot 2 in ~10 s).
   - All four unreachable (or router off): 6 rounds × slots × 10 s, then red no-Wi-Fi, no AP, no more attempts; tap Settings → Wi-Fi setup still works.
   - Pull router power after a good boot, restore within the window: reconnects via rotation; leave off: gives up after 6 rounds.
   - Upgrade path: flash over a board with a WiFiManager-saved network, confirm it appears as slot 1.
   - Watchdog does not fire during the longest wait (4 slots × 6 × 10 s ≈ 4 min).

## Risks / notes
- Protocol-free so the host tests cover only credential logic; the portal, scan and rotation are hardware-only: say so in the docs.
- Open-AP-only portal means the password the user types crosses an unencrypted link (same as WiFiManager today).
- Password stored in plaintext in NVS, same as the stack's own copy today.
