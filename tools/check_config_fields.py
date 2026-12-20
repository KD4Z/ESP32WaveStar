#!/usr/bin/env python3
"""Fails when Config.cpp registers more settings than MAX_FIELDS (the arrays that hold the table on the stack).
Going over once overwrote the stack and the board crashed on every boot, so build.sh and test/run_all.sh run this first."""
import re, sys, pathlib
src = (pathlib.Path(__file__).resolve().parent.parent / "firmware/src/net/Config.cpp").read_text()
cap = int(re.search(r"constexpr int MAX_FIELDS = (\d+);", src).group(1))
n = len(re.findall(r'^\s+(?:S|B|U8|U16)\("', src, re.M))
print(f"config fields: {n} of {cap}")
if n > cap:
    sys.exit(f"ERROR: Config.cpp registers {n} settings but MAX_FIELDS is {cap}: raise MAX_FIELDS")
