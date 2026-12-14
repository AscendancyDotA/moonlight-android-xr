#!/usr/bin/env python3
"""A 1920x1080 checkerboard with a grid of lines, for seeing whether the diorama is flat.

    python tools/round7/make_checker.py <out.png>
"""
import sys

from PIL import Image, ImageDraw

W, H, CELL = 1920, 1080, 120
img = Image.new("RGB", (W, H))
d = ImageDraw.Draw(img)
for y in range(0, H, CELL):
    for x in range(0, W, CELL):
        dark = ((x // CELL) + (y // CELL)) % 2
        d.rectangle([x, y, x + CELL - 1, y + CELL - 1],
                    fill=(40, 40, 48) if dark else (225, 225, 230))
for x in range(0, W + 1, CELL * 2):
    d.line([(x, 0), (x, H)], fill=(220, 60, 60), width=4)
for y in range(0, H + 1, CELL * 2):
    d.line([(0, y), (W, y)], fill=(60, 120, 220), width=4)
img.save(sys.argv[1])
