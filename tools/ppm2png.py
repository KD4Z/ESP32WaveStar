#!/usr/bin/env python3
"""Converts the PPM files from ui_preview (or a raw RGB565 /screen dump from the board) to PNG.
   ppm2png.py <dir>                 all *.ppm in <dir>
   ppm2png.py --raw565 in.bin out.png   640x172 little-endian RGB565
"""
import sys, glob, os
from PIL import Image
if sys.argv[1] == '--raw565':
    data = open(sys.argv[2], 'rb').read()
    im = Image.new('RGB', (640, 172))
    px = im.load()
    for i in range(640 * 172):
        v = data[2 * i] | (data[2 * i + 1] << 8)
        px[i % 640, i // 640] = (((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31)
    im.save(sys.argv[3])
else:
    for f in glob.glob(os.path.join(sys.argv[1], '*.ppm')):
        Image.open(f).save(f[:-4] + '.png')
