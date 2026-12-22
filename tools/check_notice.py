#!/usr/bin/env python3
"""Fails if the firmware uses a third-party component that NOTICE does not mention (run from anywhere).

Add a row to COMPONENTS when a new library or vendored code appears; remove it when the last use goes away.
"""
import pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
# header or path fragment -> word that NOTICE must contain
COMPONENTS = {
    'WiFiManager.h': 'WiFiManager',
    'HTTPClient.h': 'HTTPClient',
    'WebServer.h': 'WebServer',
    'ESPmDNS.h': 'ESPmDNS',
    'Preferences.h': 'Preferences',
    'ArduinoOTA.h': 'ArduinoOTA',
    'WiFiClientSecure.h': 'WiFiClientSecure',
    'ExternLib/': 'ExternLib',
    'FontData.cpp': 'Liberation Sans',
}
notice = (ROOT / 'NOTICE').read_text()
src = ''
for p in (ROOT / 'firmware').rglob('*'):
    if p.suffix in ('.h', '.cpp', '.ino') and p.is_file():
        src += p.read_text(errors='ignore')
src += (ROOT / 'build.sh').read_text()
libs = re.findall(r'lib install "?([A-Za-z0-9_\- ]+?)[@"]', src)
bad = []
for key, word in COMPONENTS.items():
    used = key in src or (key.endswith('.cpp') and any(ROOT.glob('firmware/**/' + key)))
    if used and word not in notice:
        bad.append(f'{key} is used but NOTICE does not mention "{word}"')
    if not used and word in notice and key not in ('FontData.cpp',):
        print(f'note: NOTICE mentions {word} but no use of {key} was found (remove it if the use is gone)')
for lib in libs:
    if lib.split()[0] not in notice:
        bad.append(f'arduino-cli library "{lib}" is installed by build.sh but not in NOTICE')
for b in bad:
    print('NOTICE out of date:', b)
sys.exit(1 if bad else 0)
