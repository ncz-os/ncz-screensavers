#!/usr/bin/env python3
"""Render the themed disk image background: dark space frame, amber text, arrow."""
import sys
from PIL import Image, ImageDraw, ImageFont, ImageEnhance

src, out = sys.argv[1], sys.argv[2]
W, H, S = 660, 400, 2
img = Image.open(src).convert("RGB")
scale = max(W * S / img.width, H * S / img.height)
img = img.resize((int(img.width * scale), int(img.height * scale)), Image.LANCZOS)
left, top = (img.width - W * S) // 2, (img.height - H * S) // 2
img = img.crop((left, top, left + W * S, top + H * S))
img = ImageEnhance.Brightness(img).enhance(0.30)
d = ImageDraw.Draw(img)
amber = (255, 158, 26)

def font(size):
    for p in ("/System/Library/Fonts/Menlo.ttc", "/System/Library/Fonts/Monaco.ttf", "/System/Library/Fonts/SFNSMono.ttf"):
        try:
            return ImageFont.truetype(p, size * S)
        except OSError:
            pass
    return ImageFont.load_default()

def centered(text, y, size, fill):
    f = font(size)
    w = d.textlength(text, font=f)
    d.text(((W * S - w) / 2, y * S), text, font=f, fill=fill)

centered("NCZ BLACK HOLE", 28, 22, amber)
centered("DOUBLE-CLICK THE INSTALLER TO INSTALL", 66, 11, (235, 235, 235))
card = Image.new("RGBA", img.size, (0, 0, 0, 0))
cd = ImageDraw.Draw(card)
for cx in (215, 445):
    cd.rounded_rectangle([((cx - 100) * S, 106 * S), ((cx + 100) * S, 266 * S)], radius=18 * S, fill=(244, 244, 246, 238))
img = Image.alpha_composite(img.convert("RGBA"), card).convert("RGB")
d = ImageDraw.Draw(img)
centered("WWW.NCZ-OS.COM", 362, 11, amber)
img.save(out, dpi=(72 * S, 72 * S))
