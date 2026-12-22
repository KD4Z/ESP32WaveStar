#!/usr/bin/env bash
# Host tests: unit tests of the portable code, the IAX2 client against the mock hub, and the UI renderer (smoke).
# No board, no Arduino. Needs g++ and python3.
set -euo pipefail
cd "$(dirname "$0")/.."
B=test/host/build
mkdir -p "$B"
python3 tools/check_config_fields.py
python3 tools/check_notice.py
CXX="g++ -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -pthread"
$CXX -o $B/unit_tests test/host/unit_tests.cpp firmware/src/ui/Ui.cpp firmware/src/gfx/Canvas.cpp firmware/src/gfx/FontData.cpp
$CXX -o $B/iax_cli test/host/iax_cli.cpp firmware/src/iax/Iax2Client.cpp
$CXX -o $B/ui_preview tools/ui_preview.cpp firmware/src/ui/Ui.cpp firmware/src/gfx/Canvas.cpp firmware/src/gfx/FontData.cpp
echo "== unit tests"; $B/unit_tests
echo "== IAX2 client against the mock hub"; python3 test/host/run_iax_tests.py | grep -v '^EVENT'
echo "== UI renders"; mkdir -p $B/ui && $B/ui_preview $B/ui && ls $B/ui/*.ppm | wc -l
