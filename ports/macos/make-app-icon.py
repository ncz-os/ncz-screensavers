#!/usr/bin/env python3
"""usage: make-app-icon.py <roundel-art.png> <out.png>
macOS icon: the roundel centred on a dark squircle (824 px body, transparent margin, soft shadow)."""
import sys
from PIL import Image, ImageDraw, ImageFilter

src, out = sys.argv[1], sys.argv[2]
N, BODY, MARGIN = 1024, 824, 100
art = Image.open(src).convert("RGB").resize((N, N), Image.LANCZOS)
disc = Image.new("L", (N, N), 0)
ImageDraw.Draw(disc).ellipse((30, 30, N - 30, N - 30), fill=255)
art.putalpha(disc)
art = art.crop((30, 30, N - 30, N - 30)).resize((830, 830), Image.LANCZOS)

def squircle(size, n=5.0, ss=4):
    big = size * ss
    m = Image.new("L", (big, big), 0)
    px = m.load()
    c = (big - 1) / 2
    for y in range(big):
        dy = abs(y - c) / c
        for x in range(big):
            if abs((x - c) / c) ** n + dy ** n <= 1:
                px[x, y] = 255
    return m.resize((size, size), Image.LANCZOS)

mask = squircle(BODY)
body = Image.new("RGBA", (BODY, BODY), (9, 13, 38, 255))
body.paste(art, ((BODY - 830) // 2, (BODY - 830) // 2), art)
canvas = Image.new("RGBA", (N, N), (0, 0, 0, 0))
shadow = Image.new("RGBA", (N, N), (0, 0, 0, 0))
shadow.paste((0, 0, 0, 110), (MARGIN, MARGIN + 10), mask)
canvas.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(14)))
canvas.paste(body, (MARGIN, MARGIN), mask)
canvas.save(out)
