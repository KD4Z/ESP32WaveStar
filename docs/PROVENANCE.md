# Provenance

Goal: no code copied from the GPL-3.0 sibling project Phosphor, so ESPWaveStar can choose its own licence.

| Area | Status |
|---|---|
| `hw/Battery.*` | Rewritten as `hw::Battery` (median of a burst, own filter and charge inference). Pin and divider from the V2 schematic. |
| `hw/Display.*` | Own design (rotation, double buffering, TE-based V1/V2 detection). Reset pulse and backlight PWM restructured. Remaining overlap is includes and `esp_lcd` configuration structs, which the API dictates. |
| `hw/Codecs.cpp` | Register sequences follow Espressif's `esp_codec_dev` (Apache-2.0); values are hardware facts. Credited to Espressif. |
| `net/Https.h` | Written by this project's author; the author owns it and may reuse it under any licence. |
| Wi-Fi portal and network list | Own implementation (`net/WifiCreds.h`, `WifiPortal.*`, `app/WifiLink.*`); `DNSServer` and `WebServer` come from the Arduino-ESP32 core. |
| `ExternLib/` | Espressif, Apache-2.0, headers kept. |
| Fonts | Liberation Sans, SIL OFL 1.1. |

Check: `cd ~/src && python3 -I ESPWaveStar/tools/provenance_scan.py` lists the share of each file's lines that also appear in Phosphor.
Last run: only `net/Https.h` (own code) is at 100%; every other file is at or below ~35%, made of includes, braces and API-forced calls.

Licence: PolyForm Noncommercial 1.0.0 (`LICENSE`), third parties in `NOTICE`. Still to do: hardware test of the new Battery class.
