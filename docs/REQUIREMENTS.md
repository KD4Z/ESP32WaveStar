# Operational requirements

The radioless client's operational needs, grouped as asked: configuring, authentication, audio transport, then the operator's
controls. Each line says whether it is in the code now. **Done** = implemented and covered by host tests where it can be;
**Done, untested on hardware** = implemented, needs the board; **Not yet** = planned.

## 1. Configuring

| Requirement | Status |
|---|---|
| Wi-Fi: first run opens a setup portal (`<hostname>` access point, page at 192.168.4.1) with a list of the networks nearby (tap to fill in), shown on screen with the steps. Own code, no WiFiManager | Implemented, untested on hardware (the earlier WiFiManager portal was tested) |
| Wi-Fi: four stored networks, each can be disabled; tried in order, 10 s each, six passes, then stop (no access point); the same after a lost link; a network saved by the old portal becomes slot 1; edited on the web page (card "Wi-Fi networks") | Implemented, untested on hardware; the list logic is checked on the host |
| Wi-Fi: re-open the portal from the Settings screen, or "Forget Wi-Fi" (clears all four networks) from the web page | Implemented, untested on hardware |
| First-run portal collects the Wi-Fi network and password only. Everything else (connection type, App Authentication or node credentials, web password) is set on the device web page, which is needed anyway | Implemented, untested on hardware (the portal is rewritten; the web page part was tested) |
| Web page `http://<hostname>.local/` for all settings (station, calls and authentication, audio, device) | Done, untested on hardware |
| Secrets (node password, IAX secret, web password) are write-only: never sent back, blank means keep, a "clear" box wipes | Done |
| Input validated, whole save rejected with a message if anything is wrong (node 1-8 digits, host characters, buffer limits, registration needs node and password) | Done |
| Settings survive restarts (NVS); changes apply at once, no reboot (host name needs one) | Done, untested on hardware |
| Connection type toggle on the web page: Standard IAX2 (own node, IAX user/secret) or App Authentication, ASL002 (AllStarLink portal callsign + website password, no node needed). Portal login is stored separately from the node settings | Done, working on hardware (2026-12-18: portal sign-in, guest call and two-way audio to a public node; a second node never answered, so only that one is unexplained). Token request, parsing and the NEW call are also checked on the host |
| Legacy Web Transceiver fallback (setting, on by default): a node that refuses App Authentication is retried once with the old WT token; display shows Connected-WT | Implemented; token parsing and the retry rule are checked on the host; untested against a real ASL2 node |
| Volume, mic gain, brightness, talk mode, key beeps adjustable on the device | Done |
| Remote control for testing: connect / disconnect / mute / DTMF / loopback / reboot over `POST /api/cmd`, status and log over `GET`, frame buffer over `GET /api/screen` | Done |
| OTA update (ArduinoOTA, password = web password) | Done, untested on hardware |
| Self-update from a release list (GitHub or Gitea releases API; the board only makes outbound requests, no browser or firewall rule needed). Web page: Software update > Check / Install (any release); Settings > Update on the device (newest plus the four before it, install or roll back); `POST /api/cmd` `updcheck` and `update` (a tag or `latest`); progress on the update splash, outcome in `/api/status` `update=`. Images are named `espwavestar-ws349-<version>.bin`. Release list parsing, version order and board matching are host-tested | Done, working on hardware (2026-12-22, release list on a Gitea server over plain HTTP: web check, install from the panel with the progress bar, and rollback to the previous release from the panel). Not tried: HTTPS (GitHub). No automatic rollback if a new image fails to boot. The image's SHA-256 (`.sha256` file from `build.sh`) is checked before it becomes the boot image: host-tested parsing, untested on hardware |
| Import/export of settings, scheduled reconnect, multiple saved nodes ("favourites") | Not yet |

## 2. Authentication

| Requirement | Status |
|---|---|
| IAX2 CallToken (current ASL requires it) | Done (host-tested against the mock) |
| MD5 challenge/response for the IAX user and secret | Done (host-tested; MD5 against RFC 1321 vectors) |
| Plaintext authentication only when explicitly allowed (it sends the secret in clear) | Done |
| RSA authentication | Not yet (rarely used on ASL) |
| Calling number = our node number, calling name = callsign, so the far node can identify and log us | Done |
| Wrong secret / refused / busy / no answer reported on screen in words ("Authentication failed", "No response") | Done |
| Optional registration with the ASL registry (node number + node password, HTTPS verified, refresh from the reply) | Done, verified against the live service, off by default |
| Web page protected by HTTP basic auth ("admin") when a password is set; a warning shows while none is set | Done. Plain HTTP: keep it on the LAN |
| Secrets stored in NVS unencrypted | Known gap: enable flash encryption / NVS encryption for a hardened build |
| TLS for the web page | Not yet |
| Inbound calls (needs a port forward and registration) | Not yet, out of scope for v1 |

## 3. Audio transport

| Requirement | Status |
|---|---|
| IAX2 voice: ulaw, 8 kHz mono, 20 ms (160 byte) frames, full frame first then mini frames, timestamp wrap handled | Done (host-tested) |
| Codec side at 48 kHz / 16 bit stereo, resampled 6:1 both ways with a 60 dB FIR (3.4 kHz passband) | Done (host-tested: gain, alias rejection, streaming equivalence; audio quality tested on real links) |
| Jitter buffer 40-100 ms, adaptive to measured jitter, re-ordering, duplicate and late drop, one faded concealment then silence, re-base for each talk spurt, rebuffer after a stall | Done (host-tested; tested on real links) |
| Pacing: the audio task is clocked by the I2S itself, the IAX task sends frames as they are produced | Done (tested on real links) |
| Retransmission of lost signalling, VNAK on gaps, keepalive PING every 10 s, 30 s dead-peer timeout | Done (host-tested including 25 % loss) |
| Keying: RADIO_KEY before voice, RADIO_UNKEY after the last frame; remote key/unkey drives the RX indicator | Done (host-tested) |
| DTMF frames to the node while linked (keypad), generator and Goertzel detector for local tones | Done (host-tested) |
| Transmit time-out timer (default 180 s, as on a repeater) | Done |
| Echo control: speaker silent while keyed (half duplex) | Done. Full duplex needs AEC or a headset: Not yet |
| Levels: RX/TX meter, DC blocker, limiter before ulaw | Done (no AGC) |
| Wi-Fi power save off (adds jitter) | Done |
| Other codecs (GSM, G.726), VOX | Not yet |

## 4. Operator controls (the UX brief)

| Requirement | Status |
|---|---|
| Node number entry on a touch keypad (digits, backspace; long-press backspace clears) | Done |
| Favorites: press and hold the digit display (while not linked) to open a scrollable list of nodes called before, over the whole screen (the display turns to landscape while it is open). Tap a row to put that node in the digit display, then Connect. A node is added when a call connects, newest first; the list holds 16, kept ones (favorites) stay on top and are never dropped. Each row shows the callsign, server name, description and location from the AllStarLink node listing | Done, host-tested (list logic, listing parser, touch mapping); untested on hardware |
| Favorites on the web page: edit, reorder, keep, delete, add, import and export (a JSON file, or the device's tab-separated lines), and look up callsigns (done by the browser from stats.allstarlink.org; the device asks the same listing, over plain HTTP, once per new node, a few seconds after a call connects) | Done; page checked in a browser against a stub, untested on hardware |
| Macros: a description (20 characters) and DTMF digits (0-9 * # A-D, 20) each, 16 at most. Settings > Macros lists, adds, edits (on-screen keyboard, landscape) and deletes them; the same list is on the web page (with a Send button). While linked, press and hold the digit display to open a chooser over the screen; tapping a row sends its digits to the node, one every 180 ms, queued if several are tapped. Settings > Toggles > Macro list stays open decides whether the chooser closes after a send. Host-tested (list, sender pacing, hit testing, renders); tried on the board by the user, feature tests passed | Done |
| Connect / Disconnect button; becomes Cancel while calling, Redial when empty and a last node exists | Done |
| TALK (PTT) button: hold to talk or latch (setting); the BOOT button on the back works as a hardware talk key | Done |
| MUTE button: a brief mic mute. The mic sends silence, TALK still keys and a transmission in progress stays keyed (for a sneeze or a siren, latch mode, testing); the speaker is never muted by it | Done (host-built; not yet tried on the board) |
| Link state, node, timer, round trip, RX/TX state and level always visible; while keyed a larger TX meter with peak hold and a "Speak up / Good level / Too loud" verdict | Done (checked on the board) |
| Keypad 1-9 0 * # and the DTMF letters A-D (amber, active once connected) | Done (DTMF checked against the mock hub) |
| Orientation: the motion sensor (QMI8658) turns the UI between landscape, flipped landscape and both portraits; touch follows; `orient` setting forces one | Done (checked on the board in all four positions) |
| While linked, the keypad sends DTMF (for app_rpt functions) and shows what was sent | Done |
| Mic tab (settings): choose Top only (MIC1), Bottom only (MIC2), Sum, or Difference (bottom mic inverted 180° then summed, a simple background-noise cancel), plus a ±6 dB trim on the bottom mic. Same choices on the web page (`micChannel`, `micTrim`). The settings tab formerly called Audio is now TX Equalizer | Done (host-tested: mix arithmetic, noise cancellation, trim, touch targets). **Untested on hardware**: whether the difference mode actually helps with the real mic spacing and case is not known; the bass loss it causes is expected |
| Volume slider on the main screen; settings screen for mic gain, brightness, talk mode, beeps | Done |
| Touch feedback: pressed state on every control, optional key beeps, connect and disconnect chimes | Done |
| Touch edge correction: the last ~25 px right and ~30 px bottom of the panel report a fixed count; `hw/TouchMap.h` maps them to just inside the controls. Touch test (31 crosses) for re-measuring | Done (checked on the board: Hold/Latch and Key beeps toggles respond) |
| Messages for refusals ("Connect to a node first", "Letters are only sent once connected", ...) | Done |
| Screen dims after 2 minutes idle (not while linked), any touch wakes it and is not also pressed; PWR tap = screen off/on, PWR hold = power off | Done, untested on hardware |
| One-handed single-touch limits: Talk and Mute cannot be held together (single-touch panel); use latch mode or the BOOT key | Known limit |
