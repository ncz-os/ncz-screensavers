#!/usr/bin/env python3
"""Draw the Black Hole logo: a lensed black hole and accretion disc on a deep-space
roundel, with the NCZ project family wordmark treatment.
usage: make_blackhole_logo.py <out-dir>
"""
import math
import os
import random
import sys
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

S = 2
N = 1000 * S
NAVY = (20, 27, 58)
MAG, BLUE, TEAL = (232, 59, 183), (59, 108, 242), (18, 198, 201)
HOT = (255, 244, 220)
WHITE = (255, 255, 255)


def font(size):
    for p, idx in (("/System/Library/Fonts/Supplemental/Futura.ttc", 2), ("/System/Library/Fonts/Avenir Next.ttc", 8), ("/System/Library/Fonts/Helvetica.ttc", 1)):
        try:
            return ImageFont.truetype(p, size * S, index=idx)
        except Exception:
            pass
    return ImageFont.load_default()


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def disc_color(t):
    """Left (receding) teal-blue, through magenta, to a white-hot approaching flank on the right."""
    t = max(0.0, min(1.0, t))
    if t < .35:
        return lerp(TEAL, BLUE, t / .35)
    if t < .68:
        return lerp(BLUE, MAG, (t - .35) / .33)
    return lerp(MAG, HOT, (t - .68) / .32)


def band_gradient(x0, x1):
    g = Image.new("RGB", (N, N))
    px = g.load()
    for x in range(N):
        c = disc_color((x - x0) / (x1 - x0))
        for y in range(N):
            px[x, y] = c
    return g


def stroke_ellipse_mask(cx, cy, rx, ry, rix, riy, rot=0.0):
    m = Image.new("L", (N, N), 0)
    d = ImageDraw.Draw(m)
    d.ellipse((cx - rx, cy - ry, cx + rx, cy + ry), fill=255)
    d.ellipse((cx - rix, cy - riy, cx + rix, cy + riy), fill=0)
    return m.rotate(rot, center=(cx, cy), resample=Image.BICUBIC) if rot else m


def paste_rgba(base, grad, mask):
    layer = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    layer.paste(grad, (0, 0), mask)
    base.alpha_composite(layer)
    return layer


def main(out):
    img = Image.new("RGBA", (N, N), WHITE + (255,))
    cx, cy, R = 500 * S, 305 * S, 268 * S

    # roundel: deep space with a soft rim
    rd = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    rdd = ImageDraw.Draw(rd)
    rdd.ellipse((cx - R, cy - R, cx + R, cy + R), fill=(7, 10, 30, 255))
    for i in range(60):
        t = i / 60
        rdd.ellipse((cx - R * (1 - t * .5), cy - R * (1 - t * .5), cx + R * (1 - t * .5), cy + R * (1 - t * .5)), fill=(10 + int(10 * t), 14 + int(16 * t), 44 + int(24 * t), 255))
    rim = Image.new("L", (N, N), 0)
    ImageDraw.Draw(rim).ellipse((cx - R, cy - R, cx + R, cy + R), fill=255)
    img.alpha_composite(rd)
    d = ImageDraw.Draw(img)
    rnd = random.Random(11)
    for _ in range(90):
        a = rnd.uniform(0, math.tau)
        rr = R * math.sqrt(rnd.uniform(0.02, 0.93))
        x, y = cx + rr * math.cos(a), cy + rr * math.sin(a)
        r_ = rnd.choice((1.2, 1.8, 2.6)) * S
        v = rnd.randint(150, 255)
        d.ellipse((x - r_, y - r_, x + r_, y + r_), fill=(v, v, 255))

    sh = 92 * S                         # shadow radius
    gx0, gx1 = cx - 235 * S, cx + 235 * S

    grad = band_gradient(gx0, gx1)
    glow_src = Image.new("RGBA", (N, N), (0, 0, 0, 0))

    # lensed far side of the disc: arches over the top and under the bottom of the shadow
    halo_mask = stroke_ellipse_mask(cx, cy, sh + 62 * S, sh + 62 * S, sh + 14 * S, sh + 14 * S)
    halo_cut = Image.new("L", (N, N), 0)
    ImageDraw.Draw(halo_cut).rectangle((0, 0, N, cy + 6 * S), fill=255)
    top_arch = ImageChops.multiply(halo_mask, halo_cut)
    bot_mask = stroke_ellipse_mask(cx, cy, sh + 30 * S, sh + 30 * S, sh + 10 * S, sh + 10 * S)
    bot_cut = Image.new("L", (N, N), 0)
    ImageDraw.Draw(bot_cut).rectangle((0, cy + 6 * S, N, N), fill=255)
    bot_arch = ImageChops.multiply(bot_mask, bot_cut)

    # flat disc band: thin ellipse, front half crosses over the shadow
    band = stroke_ellipse_mask(cx, cy + 6 * S, 235 * S, 46 * S, 96 * S, 13 * S)
    front_cut = Image.new("L", (N, N), 0)
    ImageDraw.Draw(front_cut).rectangle((0, cy + 6 * S, N, N), fill=255)
    back_cut = Image.new("L", (N, N), 0)
    ImageDraw.Draw(back_cut).rectangle((0, 0, N, cy + 6 * S), fill=255)
    band_front = ImageChops.multiply(band, front_cut)
    band_back = ImageChops.multiply(band, back_cut)

    # glow
    for m in (top_arch, bot_arch, band_front, band_back):
        paste_rgba(glow_src, grad, m)
    halo = glow_src.filter(ImageFilter.GaussianBlur(22 * S))
    img.alpha_composite(halo)
    img.alpha_composite(halo)

    # draw back parts, then the shadow, then front part
    paste_rgba(img, grad, top_arch)
    paste_rgba(img, grad, bot_arch)
    paste_rgba(img, grad, band_back)
    d = ImageDraw.Draw(img)
    d.ellipse((cx - sh, cy - sh, cx + sh, cy + sh), fill=(0, 0, 0, 255))
    d.ellipse((cx - sh - 3 * S, cy - sh - 3 * S, cx + sh + 3 * S, cy + sh + 3 * S), outline=HOT + (255,), width=3 * S)
    paste_rgba(img, grad, band_front)
    # hot highlight on the approaching flank
    hl = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    ImageDraw.Draw(hl).ellipse((cx + 150 * S, cy - 4 * S, cx + 232 * S, cy + 34 * S), fill=HOT + (200,))
    img.alpha_composite(hl.filter(ImageFilter.GaussianBlur(10 * S)))

    # clip everything inside the roundel; keep the white page outside
    out_img = Image.new("RGBA", (N, N), WHITE + (255,))
    clip = Image.new("L", (N, N), 0)
    ImageDraw.Draw(clip).ellipse((cx - R, cy - R, cx + R, cy + R), fill=255)
    out_img.paste(img, (0, 0), clip)
    img = out_img
    d = ImageDraw.Draw(img)
    d.ellipse((cx - R, cy - R, cx + R, cy + R), outline=NAVY, width=14 * S)

    # wordmark
    wf = font(128)
    word = "BLACK HOLE"
    track = 10 * S
    widths = [d.textlength(ch, font=wf) for ch in word]
    total = sum(widths) + track * (len(word) - 1)
    x = (N - total) / 2
    y = 760 * S
    for ch, cw in zip(word, widths):
        if ch == "B":
            m = Image.new("L", (N, N), 0)
            ImageDraw.Draw(m).text((x, y), ch, font=wf, fill=255, anchor="ls")
            g = band_gradient(int(x), int(x + cw))
            img.paste(g, (0, 0), m)
        else:
            d.text((x, y), ch, font=wf, fill=NAVY, anchor="ls")
        x += cw + track

    tf = font(34)
    words = [("RAYTRACED", MAG), ("SCREENSAVER", BLUE)]
    gap = 22 * S
    tw = sum(d.textlength(t, font=tf) for t, _ in words) + gap
    x0 = (N - tw) / 2
    ty = 835 * S
    xx = x0
    for t, col in words:
        d.text((xx, ty), t, font=tf, fill=col, anchor="ls")
        xx += d.textlength(t, font=tf) + gap
    for xs, xe in ((130 * S, x0 - 30 * S), (x0 + tw - gap + 30 * S, 870 * S)):
        d.line([(xs, ty - 13 * S), (xe, ty - 13 * S)], fill=BLUE, width=3 * S)

    sf = font(28)
    parts = [("WINDOWS", NAVY), ("|", MAG), ("MAC", NAVY), ("|", TEAL), ("LINUX", NAVY)]
    sg = 18 * S
    sw = sum(d.textlength(t, font=sf) for t, _ in parts) + sg * (len(parts) - 1)
    xx = (N - sw) / 2
    for t, col in parts:
        d.text((xx, 895 * S), t, font=sf, fill=col, anchor="ls")
        xx += d.textlength(t, font=sf) + sg

    ff = font(22)
    foot = "FULLSCREEN  -  LIVE TELEMETRY  -  OPEN SOURCE"
    d.text(((N - d.textlength(foot, font=ff)) / 2, 945 * S), foot, font=ff, fill=NAVY, anchor="ls")

    base = img.convert("RGB").resize((1000, 1000), Image.LANCZOS)
    os.makedirs(out, exist_ok=True)
    base.save(os.path.join(out, "blackhole-logo-1000.png"))
    for s in (480, 240, 96):
        base.resize((s, s), Image.LANCZOS).save(os.path.join(out, "blackhole-logo-%d.png" % s))
    # icon: the roundel alone on a dark rounded square
    c = 500 * 1.0
    mark = base.crop((int(c - 280), 305 - 280, int(c + 280), 305 + 280)).resize((1024, 1024), Image.LANCZOS)
    icon = Image.new("RGB", (1024, 1024), (7, 10, 30))
    icon.paste(mark, (0, 0))
    icon.save(os.path.join(out, "blackhole-icon-1024.png"))
    print("wrote", out)


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "out")
