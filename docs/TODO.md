# To do

- [x] **VU meter for the transmit level.** Show the operator how loud their voice is going out while TALK is down (and clearly
  when the level is too low or clipping). Today the status card meter is shared with receive and small; give TX its own, larger
  meter with a peak hold and a clip warning. `AudioEngine::txLevel()` already provides the value.
- [x] **Keypad letters A, B, C, D.** Done: the pad is now 2x8 (`1-6 A B / 7 8 9 0 * # C D`). Letters are amber and send DTMF once connected;
  before that they are dimmed and tapping one shows "Letters are only sent once connected".
- [x] **Vertical (portrait) use with the motion sensor.** Done and checked on the board in all four positions. The QMI8658 accelerometer
  picks one of four orientations (`ui/Orient.h`: needs one axis clearly dominant for 0.7 s, so lying flat or a jolt changes
  nothing). The main, settings, Wi-Fi setup and boot screens have a 172x640 layout; touch is mapped per orientation and
  `Display::push` rearranges the frame. Config `orient` (0 auto, 1 landscape, 2 portrait, 3 portrait flipped, 4 landscape
  flipped) forces one; `imuRot` (0..3) turns the sensor axes (default 0 is right for this board: the sensor x axis points to the left edge of the strip and is mirrored in `App::updateOrientation`). `/api/status`
  shows `orient` and the raw `imu` g values for calibration.
- [x] **Mute silences the transmit audio, not the received audio.** Done in code, not yet tried on the board. Mute is a brief
  mic mute: it does not block TALK and does not unkey. While muted the mic path sends silence (the keyed carrier stays up), the TX
  meter reads flat with "Mic muted", and the speaker and volume slider are untouched.
- [x] **Snapshots with descriptions in the README.** Done: a "Screens" section lists every landscape and portrait render with a caption.
- [x] **Touch near the right and bottom edges** was dead (the controller reports 0 there): fixed with a map in `hw/TouchMap.h`, see
  `docs/TOUCH.md`. The Wi-Fi setup button now turns teal ("Opening...") before the portal starts.
- [ ] Fix found while testing: none open.
- [ ] **Remove the IAX frame dump from the device log when it is no longer needed.** Added 2026-12-24 to debug the legacy (Web Transceiver) fallback against a real ASL2 node (`describeFrame`/`frameLoggable` in `iax/Iax2Proto.h`, called from `Iax2Client::sendFull`/`handleFull`). Once the fallback is verified, drop the two calls (or put them behind a config flag) and consider shrinking the log ring (`IaxSession::LOG_LINES`, now 40) back.

## Testing against real nodes

- AllStar parrot nodes need no radio: look up the current parrot node numbers on allstarlink.org (one echoes your audio back, another is an audio-level test parrot). Use them for first live interop checks (handshake, audio both ways, level), and fix `tools/mock_asl_hub.py` too if a live capture disagrees with it.
