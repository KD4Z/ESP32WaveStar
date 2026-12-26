# ESPWaveStar

An AllStarLink **radioless node client** for the Waveshare **ESP32-S3-Touch-LCD-3.49** device. This project creates an Authenticated, standalone AllStarLink client.  This device combines a ESP32 microcontroller, LCD touch screen, Microphones, speaker and battery in an All-In-One hardware package.  This project utilizes the IAX2 protocol supporting voice over Wi-Fi through the board's own microphones and speaker.

![main screen](docs/screens/main_connected.png)

## Hardware
Vendor link:  <https://www.waveshare.com/esp32-s3-touch-lcd-3.49.htm?sku=32373>
Wiki: <https://docs.waveshare.com/ESP32-S3-Touch-LCD-3.49>

## Status

The firmware runs on the board: display, touch, both microphones, speaker, Wi-Fi, the web page and the motion sensor work, and a full
call (CallToken, MD5 authentication, DTMF, keying, voice both ways with echo) has been made against the **mock hub**
(`tools/mock_asl_hub.py`). The first-run Wi-Fi portal, registration and the audio quality have been tested on real links and work.
`docs/RESEARCH.md` ends with the checklist; `docs/REQUIREMENTS.md` says which requirement is done and which is untested on
hardware; `docs/TODO.md` lists what is planned next.

## Quick start

```bash
./build.sh                 # compile (needs arduino-cli, esp32:esp32@3.3.12)
./build.sh /dev/ttyACM0    # compile and flash over USB
```
**Flashing replaces whatever is on the board**; there is no backup step.

## First-time flashing (no build tools needed)

Download `espwavestar-full-ws349-<version>.bin` from the latest release. This is the complete image (bootloader, partition table and
app) and is written at address **0x0**. Do not use the plain `espwavestar-ws349-<version>.bin` for this: that is the app-only image the
board's updater installs, and it will not boot on a board that has not already run ESPWaveStar.

**Flashing replaces whatever is on the board** (for example the original programming included from Waveshare); there is no backup step.

Connect the board's USB-C port to the computer. If the board is not found in the steps below, put it in download mode: hold the
**BOOT** button, tap **PWR** or unplug and replug USB, then release BOOT.

### Windows or Linux: in the browser (easiest, nothing to install)

1. Open <https://espressif.github.io/esptool-js/> in **Chrome or Edge** (Firefox and Safari lack Web Serial).
2. Set the baudrate to 460800 and click **Connect**; pick the board's serial port (Windows: "USB Serial Device (COMx)"; Linux: `ttyACM0`).
3. Under Flash Address enter `0x0`, choose the `-full-` file, and click **Program**. Wait for 100%, then press reset or replug USB.

Linux only: if the port is refused, add yourself to the serial group once (`sudo usermod -aG dialout $USER`, Ubuntu/Debian; `uucp` on
Arch) and log in again.

### Windows: Espressif Flash Download Tool (a small GUI)

Get it from <https://www.espressif.com/en/support/download/other-tools>, unzip and run it. Choose chip **ESP32-S3**, work mode
**Develop**, load type **USB** (or UART), add the `-full-` file with address `0x0` and tick it, set SPI speed 80 MHz, mode DIO, then pick the
COM port, baud 460800 and press **START**.

### Windows or Linux: command line

```bash
pip install esptool
esptool.py --chip esp32s3 --baud 460800 write_flash 0x0 espwavestar-full-ws349-<version>.bin
# Windows: add  --port COM5  (Linux: --port /dev/ttyACM0) if it does not find the board by itself
```

### After the first flash: it updates itself!

Once ESPWaveStar is on the board you never need a cable or these tools again. Join it to your Wi-Fi (see below), then use **Settings >
Update** on the device (or **Software update** on its web page) to check the release list, install the newest version, or roll back to an
earlier one. The plain `espwavestar-ws349-<version>.bin` files on the release page are what it downloads; its SHA-256 is checked before
the new image becomes the boot image. Flash with the tools above only for the very first install, or to recover a board that will not boot.

First boot opens a Wi-Fi network named `espwavestar-xxxx` (the screen shows the steps): join it, open `http://192.168.4.1`, pick your
network from the list and enter its password (up to four networks are kept and tried in order; edit them on the web page). The board restarts and joins it. Then fill in callsign, node number and a web password. Then browse to `http://espwavestar-xxxx.local/` for everything else
(IAX user and secret, a fixed hub, audio, registration).

## Using it

| Control | Does |
|---|---|
| keypad + **Connect** | calls the node (Redial when the field is empty); becomes **Cancel** while calling and **Disconnect** while linked |
| **TALK** | hold to talk (or tap to latch, see Settings); the **BOOT** button on the back is a second talk key |
| **Mute** | a brief mic mute: the microphone sends silence but TALK keeps working and a transmission in progress stays keyed (latch mode: hide a sneeze or a passing siren without dropping the channel); the speaker is not affected |
| keypad while linked | sends DTMF to the node (`*3` + node number on a hub, for example); **A B C D** are DTMF letters, active once connected |
| backspace | one digit; hold to clear |
| gear, or swipe left | Settings: speaker, microphone, brightness, talk mode, key beeps; Wi-Fi setup is on Network, restart on System |
| **PWR** (back) | tap: screen off/on, hold 3 s: power off on battery |
| turn the board | the screen follows the motion sensor: landscape either way, or upright (portrait) either way |

Settings worth knowing (web page or `POST /api/config`): `orient` (0 follow the sensor, 1 landscape, 2 portrait, 3 portrait flipped,
4 landscape flipped), `micChannel`, `micGain`, `txTimeoutS`, `hubHost` (call one server for every node).

## Screens

All images are rendered by the same drawing code the board runs (`tools/ui_preview.cpp`), at the panel's 640x172 (landscape) and
172x640 (portrait).

### Landscape

| Image | What it shows |
|---|---|
| ![idle](docs/screens/main_idle.png) | **Idle.** Nothing typed and no earlier call: Connect is dimmed, the keypad letters are dimmed because they only work once connected. |
| ![typed](docs/screens/main_typed.png) | **Node number typed.** The field shows the digits and a blinking cursor; Connect turns green. |
| ![redial](docs/screens/main_redial.png) | **Redial.** The last node is shown faint in the field and the button reads Redial. |
| ![calling](docs/screens/main_calling.png) | **Calling.** The status card pulses while the node is looked up and authenticated; the button becomes Cancel. |
| ![connected](docs/screens/main_connected.png) | **Connected.** Link time and round trip in the card, the keypad now sends DTMF and the letters A-D are amber, TALK is lit. |
| ![rx](docs/screens/main_rx.png) | **Receiving.** The far end is keyed: the card meter follows the incoming audio and TALK shows "channel busy". |
| ![tx](docs/screens/main_tx.png) | **On air.** TALK is red and pulses; the card shows the larger transmit meter with a peak marker and the verdict line (here "Good level"). |
| ![quiet](docs/screens/main_tx_quiet.png) | **Transmit, too quiet.** Low level and peak: the verdict says "Speak up". |
| ![txmuted](docs/screens/main_tx_muted.png) | **On air, microphone muted.** Still keyed (TALK stays red), but the meter is flat, the verdict reads "Mic muted" and only silence goes out. |
| ![clip](docs/screens/main_tx_clip.png) | **Transmit, clipping.** The peak reached full scale: the verdict says "Too loud". |
| ![muted](docs/screens/main_muted_dtmf.png) | **Microphone muted, DTMF typed.** Mute is amber and reads "Mic off", TALK is still usable and would send silence, the speaker volume is untouched; the field shows the tones sent so far (`*31999`). |
| ![failed](docs/screens/main_failed.png) | **Failed call.** The card names the reason ("Authentication failed"). |
| ![toast](docs/screens/main_pressed_toast.png) | **Pressed key and a message.** Every control shows a pressed state; refusals appear as a toast at the bottom. |
| ![settings](docs/screens/settings.png) | **Settings.** Speaker, microphone and brightness sliders, hold or latch talk mode, key beeps, Wi-Fi setup and restart. |
| ![settings_levels](docs/screens/settings_levels.png) | **Settings: Levels.** Speaker, microphone and brightness sliders. |
| ![settings_mic](docs/screens/settings_mic.png) | **Settings: Mic Mode.** Top, bottom, sum or difference (noise cancelling) microphone mixing, with a trim for the bottom microphone. |
| ![settings_eq](docs/screens/settings_eq.png) | **Settings: TX Equalizer.** Five-band equalizer (200 Hz to 3.2 kHz, plus or minus 12 dB) for the transmit audio, with a Flat reset. |
| ![settings_macros](docs/screens/settings_macros.png) | **Settings: Macros.** The saved DTMF strings (scrollable list); a long tap opens the editor. |
| ![settings_macro_edit](docs/screens/settings_macro_edit.png) | **Macro editor.** The description and the DTMF digits, typed on the on-screen keypad. |
| ![settings_toggles](docs/screens/settings_toggles.png) | **Settings: Toggles.** Talk button hold or latch, key beeps, screen saver time, lock screen during PTT, auto reconnect, and whether the macro list stays open. |
| ![settings_scheduler](docs/screens/settings_scheduler.png) | **Settings: Scheduler.** Six timed events: connect to a node for a set time, or restart the board. Tap one to edit it. |
| ![settings_scheduler_edit](docs/screens/settings_scheduler_edit.png) | **Scheduler event editor.** Hour and minute, connect or restart, duration and node, with an enable switch. |
| ![settings_network](docs/screens/settings_network.png) | **Settings: Network.** Wi-Fi network, host name, IP address and build. |
| ![settings_update](docs/screens/settings_update.png) | **Settings: Update.** Installed and available releases; a Stable | Pre-Release choice (Pre-Release also offers GitHub pre-releases), check for updates, install, or roll back. |
| ![settings_about](docs/screens/settings_about.png) | **Settings: About.** What ESPWaveStar is, who wrote it, and where to find updates. |
| ![wifiopen](docs/screens/settings_wifi_opening.png) | **Wi-Fi setup tapped.** The button turns teal and reads "Opening…" at once, because the portal takes a moment to start. |
| ![wifi](docs/screens/wifi_setup.png) | **Wi-Fi setup.** The three steps for joining the board's own network and choosing yours. |
| ![touch](docs/screens/touch_test.png) | **Touch test** (started from the web API, `touchtest`). A cross to tap in 31 places; used to measure the panel, see `docs/TOUCH.md`. |
| ![boot](docs/screens/boot.png) | **Boot.** Shown while the audio, Wi-Fi and services start. |

### Portrait (board held upright)

Most all of the screens are useable in Portrait mode except selection lists that need wider space to be useful.  Holding the device upright with the LCD facing to the left, use of the bottom physical button (labeled BOOT) will engage PTT. 

There are microphones centered on the top and bottom as viewed when in the horizontal position.  The Settings configuration allows selection of each microphone separately, summed or in differential.  For upright use, choose the bottom mic for best performance.

![portrait, connected](docs/screens/p_main_connected.png)

**Connected**, portrait: status card on top, DTMF pad, TALK, the volume slider and Mute / Disconnect at the bottom.


## Tests (no board needed)

```bash
test/run_all.sh                                # unit tests + IAX2 client vs. mock hub + UI renders
tools/mock_asl_hub.py --port 4569 --secret x   # a stand-in node on your LAN to point the device at (hubHost)
```

## Layout

`firmware/` sketch and sources, `docs/` (`RESEARCH.md` final research and decisions, `REQUIREMENTS.md`, `ARCHITECTURE.md`),
`test/` host tests, `tools/` mock hub, UI preview, font generator. `docs/TOUCH.md` has the touch panel measurements and the correction.

## Provenance and licence

Hardware code is written from the vendor schematics and datasheets and Espressif's APIs; the sibling project Phosphor was used
only to learn what the board needs, not as a source of code (see `docs/PROVENANCE.md`). The AXS15231B panel driver under
`firmware/src/hw/ExternLib` is Espressif's (Apache-2.0, headers kept), and the codec register sequences follow Espressif's
`esp_codec_dev` (Apache-2.0). `net/Https.h` is the author's own code. Fonts are generated from Liberation Sans (SIL OFL 1.1).

ESPWaveStar is licensed under the **PolyForm Noncommercial License 1.0.0** (`LICENSE`): personal use, modification and sharing
are free; selling it or using it for profit is not. Amateur-radio clubs are explicitly welcome to use it at events that charge
admission (a party, dinner or hamfest) as long as nobody makes a profit; see `NOTICE`, which also lists third-party licences.

