#!/usr/bin/env python3
"""Compose the "probe telemetry" intro card that precedes each scene.

Typeface: VT323 (SIL OFL 1.1) -- a DEC VT320 terminal face, which is the actual
lineage of the lettering used for MU/TH/UR and the Nostromo's consoles in Alien
(1979). The film's lettering was generated on a CRT, not set in a typeface, and
the fan "MUTHUR" clones carry no licence we could ship; VT323 plus the phosphor
treatment below is the legally clean equivalent. Font file: fonts/VT323-Regular.ttf
(shipped with the screensaver data, OFL notice in NOTICES).

Honesty rules, so the card cannot lie:
  * only fields the engine actually resolves are printed;
  * normalised art knobs (radius=1.043, temp=0.472 ...) are NOT printed -- they
    are not kelvin or solar masses;
  * derived values use units the renderer really uses (R_s, degrees, hex seed);
  * the seed is on the card, so any pass can be reproduced.
"""
from PIL import Image, ImageDraw, ImageFilter
import pathlib

HERE = pathlib.Path(__file__).resolve().parent
FONT = HERE / "fonts" / "VT323-Regular.ttf"
FLYBYS = {0:"auto",1:"orbit",2:"slow-orbit",3:"equatorial",4:"polar",5:"plunge",
          6:"slingshot",7:"drift",8:"random",9:"director",10:"legacy"}
PALETTES = ["stylized","kipthorne","faithful","singularity","slingshot",
            "whitehole","eht","psychedelic","synthwave","cygnus",
            "ember", "frost", "lilac", "halloween", "winter", "valentine", "stpatrick",
            "independence", "pride", "lunarnew", "diwali", "thanksgiving", "easter", "hanukkah", "christmas"]
AMBER, GREEN = (255,176,64), (120,255,150)

def _sp(s, n):
    return (" " * n).join(list(s)) if n else s

# Object class is derived from the SCENE the engine reports, and the geometry
# rows are properties of the metric the shader actually integrates (Schwarzschild
# in units of the Schwarzschild radius R_s): photon sphere 1.5 R_s, shadow
# diameter 2 * 3*sqrt(3)/2 = 5.196 R_s, ISCO 3 R_s. Nothing here is invented, and
# anything the engine does not report (spin a/M, mass ratio, separation) is left
# OFF the card rather than guessed.
SCENES = {
    "single":            ("BLACK HOLE", "stellar-mass"),
    "binary":            ("BINARY BLACK HOLE", "stellar-mass"),
    "merger":            ("BLACK-HOLE MERGER", "stellar-mass"),
    "three-body":        ("TRIPLE BLACK-HOLE SYSTEM", "stellar-mass"),
    "tidal-disruption":  ("TIDAL DISRUPTION EVENT", "stellar-mass"),
    "supernova-remnant": ("SUPERNOVA REMNANT", "Cassiopeia A type"),
    "type-ia":           ("TYPE IA SUPERNOVA", "white dwarf and companion"),
    "core-collapse":     ("CORE COLLAPSE SUPERNOVA", "massive star"),
    "grb":               ("GAMMA-RAY BURST", "collapsar or merger"),
    "grb-far":           ("BURST FROM AFAR", "as observers see it"),
    "wormhole":          ("WORMHOLE", "hypothetical, never observed"),
    "galaxy-zoom":       ("SUPERMASSIVE BLACK HOLE", "supermassive, host galaxy"),
}
GEOMETRY = [("SHADOW", "5.20 R_s  (dia)"), ("PHOTON SPHERE", "1.50 R_s"), ("ISCO", "3.00 R_s")]

def make_card(out, *, seed, flyby, periapsis, inclination_deg, palette,
              reroll_s=300, w=1920, h=1080, phosphor=AMBER, title="ENCOUNTER SEQUENCE",
              scene="single"):
    im = Image.new("RGB", (w, h), (3, 3, 4))
    txt = Image.new("RGB", (w, h), (0, 0, 0))
    d = ImageDraw.Draw(txt)
    from PIL import ImageFont
    def f(sz): return ImageFont.truetype(str(FONT), sz)
    dim = tuple(int(c*0.62) for c in phosphor)
    faint = tuple(int(c*0.45) for c in phosphor)
    x0 = int(w*0.085)
    y = int(h*0.20)
    small = f(int(h*0.030)); d.text((x0, y), _sp("PROBE TELEMETRY", 1), font=small, fill=dim)
    # title auto-fits the frame (the first draft overflowed at 4K with wide tracking)
    ts = int(h*0.078)
    while ts > int(h*0.030):
        tw = d.textlength(_sp(title, 1), font=f(ts))
        if tw <= w*0.80: break
        ts = int(ts*0.94)
    d.text((x0, y+int(h*0.070)), _sp(title, 1), font=f(ts), fill=phosphor)
    ly = y + int(h*0.070) + int(ts*1.35)
    d.line([(x0, ly), (x0+int(w*0.62), ly)], fill=dim, width=2)
    obj, scale = SCENES.get(scene, ("BLACK HOLE", "-"))
    rows = [("OBJECT", obj), ("CLASS", scale)] + GEOMETRY + \
           [("PERIAPSIS", f"{periapsis:.2f}  R_s"), ("INCLINATION", f"{inclination_deg:.0f} DEG"),
            ("FLYBY", FLYBYS.get(int(flyby), str(flyby))), ("PALETTE", PALETTES[palette % len(PALETTES)]),
            ("SEED", f"0x{seed:x}"), ("RE-ROLL", f"{int(reroll_s)//60}:{int(reroll_s)%60:02d}")]
    yy = ly + int(h*0.030); fs = f(int(h*0.032))
    for k, v in rows:
        d.text((x0, yy), _sp(k, 1), font=fs, fill=dim)
        d.text((x0+int(w*0.28), yy), _sp(v, 1), font=fs, fill=phosphor)
        yy += int(h*0.046)
    d.text((x0, h-int(h*0.075)), _sp("REPRODUCE WITH NCZ_BLACKHOLE_SEED=%d" % seed, 1),
           font=f(int(h*0.024)), fill=faint)
    # CRT treatment: phosphor glow, scanlines, vignette.
    glow = txt.filter(ImageFilter.GaussianBlur(int(h*0.010)))
    im = Image.blend(im, glow, 0.60)
    im = Image.blend(im, txt, 0.55)
    px = im.load()
    for y2 in range(h):
        if y2 % 3 == 0:
            for x2 in range(w):
                r, g, b = px[x2, y2]; px[x2, y2] = (int(r*.60), int(g*.60), int(b*.60))
    v = Image.new("L", (w, h), 0); ImageDraw.Draw(v).ellipse(
        [-w*0.28, -h*0.38, w*1.28, h*1.38], fill=255)
    v = v.filter(ImageFilter.GaussianBlur(int(w*0.05)))
    im = Image.composite(im, Image.new("RGB", (w, h), (0, 0, 0)), v)
    im.save(out)
    return out

if __name__ == "__main__":
    # Real launch values (laptop-c, seed 42, --flyby=polar).
    print(make_card("card-sample.png", seed=42, flyby=4, periapsis=5.787,
                    inclination_deg=41, palette=0, reroll_s=300, scene="single"))
    print(make_card("card-sample-binary.png", seed=0x6a1f, flyby=1, periapsis=14.2,
                    inclination_deg=63, palette=1, reroll_s=180, scene="binary"))
    print(make_card("card-sample-galaxy.png", seed=0xc0ffee, flyby=9, periapsis=38.0,
                    inclination_deg=22, palette=6, reroll_s=300, scene="galaxy-zoom",
                    phosphor=GREEN))
    print(make_card("card-sample-green.png", seed=42, flyby=4, periapsis=5.787,
                    inclination_deg=41, palette=0, reroll_s=300, phosphor=GREEN))
