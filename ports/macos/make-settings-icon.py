#!/usr/bin/env python3
"""usage: make-settings-icon.py <blackhole-icon.png> <out.png>
Black Hole icon with a slider badge, so the settings app is told apart from the app."""
import sys
from PIL import Image, ImageDraw

src, out = sys.argv[1], sys.argv[2]
im = Image.open(src).convert("RGBA").resize((1024, 1024))
d = ImageDraw.Draw(im)
cx, cy, r = 700, 700, 300
d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(24, 22, 20, 255), outline=(255, 158, 26, 255), width=22)
for i, (y, knob) in enumerate(((-130, -90), (0, 90), (130, -20))):
    d.rounded_rectangle((cx - 170, cy + y - 14, cx + 170, cy + y + 14), radius=14, fill=(255, 158, 26, 255))
    d.ellipse((cx + knob - 40, cy + y - 40, cx + knob + 40, cy + y + 40), fill=(255, 235, 200, 255), outline=(24, 22, 20, 255), width=8)
im.save(out)
