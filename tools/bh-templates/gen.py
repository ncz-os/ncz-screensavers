#!/usr/bin/env python3
"""Generate a library of ~100 coherent black-hole looks ("templates").

Why: the engine exposes 57 options. Random rolls explore them badly (a roll can
put a thick torus edge-on with no beaming, which looks like a smudge). A
template is a HAND-DESIGNED ARCHETYPE (a physically coherent group of geometry,
flow, beaming and camera) crossed with a colour model and a small seeded jitter,
so every entry is a look someone would actually ship.

Output: bh-templates.json -- 100 entries, each {id, name, archetype, options}.
`options` maps directly onto the engine's CLI/env option names, so a template
can be replayed exactly (`--option=value ...`) or written into gsettings.
"""
import json, random

PALETTES = ["stylized", "kipthorne", "faithful", "singularity", "slingshot",
            "whitehole", "eht", "psychedelic", "synthwave", "cygnus"]

# Each archetype is a coherent base look. Ranges are sampled per template so the
# ten entries that share an archetype differ in the details, not in kind.
ARCHETYPES = [
    ("interstellar", {
        "scene": "single", "style": "enhanced", "flow": "disk",
        "disk-inclination": (78, 88), "disk-tilt": (0, 12), "spin": (0.3, 0.95),
        "temperature": (5200, 7600), "disk-brightness": (1.0, 1.6),
        "disk-emission": (1.0, 1.4), "beaming": (1.0, 1.6), "doppler": "cinematic",
        "doppler-shift": (0.8, 1.2), "turbulence": (0.5, 1.0), "disk-outer": (26, 40),
        "jet": (0.0, 0.15), "nebula": (0.1, 0.4), "star-density": (0.6, 1.2),
        "bloom": (0.6, 1.0), "exposure": (1.0, 1.3), "lens": (1.0, 1.4),
        "flyby": "equatorial", "speed": (0.7, 1.1), "duration": 300,
    }),
    ("faceon", {
        "scene": "single", "style": "enhanced", "flow": "disk",
        "disk-inclination": (12, 26), "disk-tilt": (0, 20), "spin": (0.0, 0.6),
        "temperature": (4200, 9000), "disk-brightness": (0.8, 1.3),
        "disk-emission": (0.8, 1.2), "beaming": (0.6, 1.0), "doppler": "cinematic",
        "turbulence": (0.6, 1.2), "disk-outer": (30, 48), "hot-sector": (0.2, 0.8),
        "jet": (0.0, 0.1), "nebula": (0.2, 0.6), "star-density": (0.6, 1.4),
        "bloom": (0.5, 0.9), "exposure": (0.9, 1.2), "lens": (0.9, 1.3),
        "flyby": "slow-orbit", "speed": (0.6, 1.0), "duration": 300,
    }),
    ("blazar", {
        "scene": "single", "style": "enhanced", "flow": "disk",
        "disk-inclination": (30, 70), "spin": (0.6, 1.0), "temperature": (7000, 11000),
        "jet": (0.85, 1.0), "jet-length": (26, 44), "jet-axis": "spin",
        "jet-opening": (0.6, 1.4), "jet-asymmetry": (0.0, 0.5), "jet-duty": (0.7, 1.0),
        "disk-brightness": (0.7, 1.1), "beaming": (1.0, 1.5), "doppler": "cinematic",
        "turbulence": (0.4, 0.9), "nebula": (0.0, 0.3), "star-density": (0.4, 1.0),
        "bloom": (0.7, 1.2), "exposure": (1.0, 1.3), "lens": (1.0, 1.5),
        "flyby": "polar", "speed": (0.8, 1.2), "duration": 300,
    }),
    ("tde", {
        "scene": "tidal-disruption", "style": "enhanced", "flow": "disk",
        "disk-inclination": (40, 80), "spin": (0.0, 0.5), "temperature": (3000, 6500),
        "disk-brightness": (0.7, 1.2), "beaming": (0.8, 1.3), "doppler": "cinematic",
        "turbulence": (0.7, 1.3), "disk-outer": (24, 40), "jet": (0.0, 0.4),
        "nebula": (0.2, 0.6), "star-density": (0.8, 1.4), "bloom": (0.6, 1.0),
        "exposure": (0.9, 1.2), "lens": (1.0, 1.4),
        "flyby": "director", "speed": (0.7, 1.0), "duration": 300, "scene-cycle": (90, 130),
    }),
    ("binary", {
        "scene": "binary", "style": "enhanced", "flow": "disk",
        "mass-ratio": (0.15, 0.85), "separation": (10, 22), "ripples": (0.6, 1.6),
        "disk-inclination": (35, 80), "spin": (0.2, 0.9), "temperature": (4500, 9500),
        "disk-brightness": (0.8, 1.3), "doppler": "cinematic", "turbulence": (0.5, 1.1),
        "nebula": (0.1, 0.5), "star-density": (0.6, 1.2), "bloom": (0.6, 1.0),
        "exposure": (0.9, 1.2), "lens": (1.0, 1.5),
        "flyby": "orbit", "speed": (0.6, 1.0), "duration": 300, "scene-cycle": (70, 110),
    }),
    ("merger", {
        "scene": "merger", "style": "enhanced", "flow": "disk",
        "scene-quality": "rich", "mass-ratio": (0.2, 0.9), "separation": (14, 26),
        "ripples": (1.0, 2.0), "disk-inclination": (30, 75), "temperature": (5000, 10000),
        "disk-brightness": (0.9, 1.4), "doppler": "cinematic", "turbulence": (0.6, 1.2),
        "nebula": (0.1, 0.4), "star-density": (0.5, 1.1), "bloom": (0.7, 1.2),
        "exposure": (1.0, 1.3), "lens": (1.1, 1.6),
        "flyby": "director", "speed": (0.6, 0.9), "duration": 300, "scene-cycle": (90, 130),
    }),
    ("threebody", {
        "scene": "three-body", "style": "enhanced", "flow": "disk",
        "separation": (12, 24), "ripples": (0.5, 1.2),
        "disk-inclination": (35, 75), "spin": (0.2, 0.9), "temperature": (4200, 9000),
        "disk-brightness": (0.7, 1.2), "doppler": "cinematic", "turbulence": (0.5, 1.0),
        "jet": (0.0, 0.3), "nebula": (0.2, 0.6), "star-density": (0.6, 1.3),
        "bloom": (0.5, 1.0), "exposure": (0.9, 1.2), "lens": (1.0, 1.5),
        "flyby": "drift", "speed": (0.5, 0.9), "duration": 300,
    }),
    ("galaxy", {
        "scene": "galaxy-zoom", "style": "enhanced", "flow": "disk",
        "nebula": (0.6, 1.2), "star-density": (0.8, 1.6),
        "disk-inclination": (20, 70), "spin": (0.3, 0.9), "temperature": (4000, 9000),
        "disk-brightness": (0.8, 1.3), "turbulence": (0.6, 1.2), "bloom": (0.6, 1.1),
        "exposure": (0.9, 1.2), "lens": (1.0, 1.4),
        "flyby": "director", "speed": (0.5, 0.8), "duration": 300, "scene-cycle": (70, 100),
    }),
    ("riaf", {
        "scene": "single", "style": "enhanced", "flow": "riaf",
        "flow-extent": (1.5, 3.5), "disk-inclination": (25, 80), "spin": (0.5, 0.99),
        "temperature": (2500, 5200), "disk-brightness": (0.5, 0.9),
        "disk-emission": (0.5, 0.9), "beaming": (0.5, 1.0), "turbulence": (0.8, 1.5),
        "nebula": (0.2, 0.7), "star-density": (0.6, 1.2), "bloom": (0.4, 0.8),
        "exposure": (1.1, 1.5), "lens": (1.0, 1.4),
        "flyby": "plunge", "speed": (0.7, 1.1), "duration": 300,
    }),
    ("torus", {
        "scene": "single", "style": "enhanced", "flow": "torus",
        "torus": (0.6, 1.0), "flow-extent": (2.0, 4.0), "disk-inclination": (35, 85),
        "spin": (0.2, 0.8), "temperature": (3000, 6200), "disk-brightness": (0.6, 1.0),
        "beaming": (0.6, 1.1), "turbulence": (0.7, 1.3), "jet": (0.0, 0.25),
        "nebula": (0.3, 0.8), "star-density": (0.5, 1.1), "bloom": (0.5, 0.9),
        "exposure": (1.0, 1.4), "lens": (0.9, 1.3),
        "flyby": "slingshot", "speed": (0.8, 1.2), "duration": 300,
    }),
]

def sample(rng, spec, key):
    v = spec.get(key)
    if isinstance(v, tuple) and len(v) == 2 and all(isinstance(x, (int, float)) for x in v):
        lo, hi = v
        x = rng.uniform(lo, hi)
        return round(x, 3) if isinstance(lo, float) or isinstance(hi, float) else int(round(x))
    return v

def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--count", type=int, default=200,
                    help="how many templates to generate (the space is 57 knobs; "
                         "100 is a seed set, not a limit)")
    ap.add_argument("--seed", type=int, default=20261029)
    ap.add_argument("--out", default="bh-templates.json")
    ap.add_argument("--archetypes", default="",
                    help="comma list to restrict (e.g. interstellar,blazar)")
    args = ap.parse_args()
    only = {a for a in args.archetypes.split(",") if a}
    archs = [(n, b) for n, b in ARCHETYPES if not only or n in only]
    if not archs:
        raise SystemExit(f"no archetype matches --archetypes {args.archetypes!r}")
    out = []
    tid = 0
    # Round-robin over archetypes so any prefix of the library is archetype-diverse.
    n_arch = max(len(archs), 1)
    i = 0
    while len(out) < args.count:
        name, base = archs[i % n_arch]
        pal = PALETTES[(i // n_arch) % len(PALETTES)]
        i += 1
        tid += 1
        rng = random.Random(f"{args.seed}:{name}:{pal}:{tid}")
        opts = {}
        for key in base:
            opts[key] = sample(rng, base, key)
        opts["palette"] = pal
        opts.update({"mass": "auto", "nebula": "auto", "nebula-palette": "auto",
                     "sky-extras": "on", "ejecta": "on"})
        if name == "galaxy":
            opts.update({"galaxy-object": "auto", "galaxy-type": "auto"})
            # A template must always move: a probe flies past, and the view
            # re-rolls every five minutes.
        opts.setdefault("duration", 300)
        # A template pins the ARCHETYPE (geometry, flow, colour family) but the
        # view must never freeze: randomize=everything re-rolls the look and the
        # scene every duration seconds, so a long-running saver is never the same
        # picture twice. (An earlier revision set this to "off", which is what
        # made every capture look identical apart from colour.)
        opts["randomize"] = "everything"
        out.append({
            "id": f"t{tid:04d}",
            "name": f"{name}-{pal}",
            "archetype": name,
            "options": opts,
        })
    # sanity: no option may be null/none
    for t in out:
        for k, v in t["options"].items():
            assert v is not None and v != "", (t["id"], k)
    with open(args.out, "w") as f:
        json.dump({"schema": "ncz-blackhole-templates/v1", "count": len(out),
                   "seed": args.seed, "templates": out}, f, indent=1)
    print(f"wrote bh-templates.json: {len(out)} templates, "
          f"{len({t['archetype'] for t in out})} archetypes x {len(PALETTES)} palettes")

if __name__ == "__main__":
    main()
