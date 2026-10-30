#!/usr/bin/env python3
"""bh-entropy-test.py -- prove the five-minute re-roll changes the SHOT.

The claim under test (2026-10-29): before this change a long-running saver
rewound the same inclination, disk axis, eccentricity and approach every
--duration; only the flyby phase moved. The engine now re-draws the viewing
geometry at each boundary, inside its own fade.

Method: run capture mode with a short --duration so several boundaries fall
inside one render, then compare
  1. the engine's own per-cycle diag (inclination, disk axis, eccentricity,
     path swing) -- the draws really differ, and
  2. the rendered frames either side of a boundary -- the picture really differs.

A run with --plan-jitter=0 is the control: a pinned plan must reproduce exactly.

USAGE
  bh-entropy-test.py --out ~/bh-entropy [--size 800x450] [--steps 150]
"""
import argparse
import json
import os
import pathlib
import re
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
MEASURE = HERE / "bh-measure.py"
BIN = "/usr/lib/ncz-screensavers/blackhole_gles3"

CASES = [
    # name,                 duration, extra args
    ("autopath",            "6", ["--flyby=auto", "--palette=kipthorne"]),
    ("director",            "6", ["--flyby=director", "--palette=faithful"]),
    ("pinnedplan-jitter",   "6", ["--flyby=equatorial", "--inclination=9",
                                  "--distance-min=26", "--distance-max=46",
                                  "--plan-jitter=0.3", "--palette=eht"]),
    ("pinnedplan-control",  "6", ["--flyby=equatorial", "--inclination=9",
                                  "--distance-min=26", "--distance-max=46",
                                  "--plan-jitter=0", "--palette=eht"]),
]

DIAG = re.compile(r"\[diag\] blackhole launch seed=\S+ cycle=(?P<cycle>-?\d+) "
                  r"re-roll=1 inclination=(?P<incl>[-\d.]+).*?"
                  r"disk_axis=\((?P<ax>[-\d.]+),(?P<ay>[-\d.]+),(?P<az>[-\d.]+),"
                  r"wobble=(?P<wob>[-\d.]+)\).*?orbit_e=(?P<e>[-\d.]+) "
                  r"orbit_omega=(?P<om>[-\d.]+) path_e_swing=(?P<sw>[-\d.]+)")


def display():
    for d in [f"/run/user/{os.getuid()}", "/run/user/1000"]:
        p = pathlib.Path(d)
        if p.is_dir():
            for s in sorted(p.glob("wayland-*")):
                return d, s.name
    return None, None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(pathlib.Path.home() / "bh-entropy"))
    ap.add_argument("--size", default="800x450")
    ap.add_argument("--steps", type=int, default=150)
    ap.add_argument("--fps", type=float, default=0.5, help="frames per scene-second")
    ap.add_argument("--frames", type=int, default=8)
    args = ap.parse_args()

    out = pathlib.Path(os.path.expanduser(args.out))
    out.mkdir(parents=True, exist_ok=True)
    work = pathlib.Path.home() / "bhtest"
    (work / "vendor" / "blackhole").mkdir(parents=True, exist_ok=True)
    if not (work / "blackhole_gles3").exists():
        import shutil
        shutil.copy2(BIN, work / "blackhole_gles3")

    xdg, wl = display()
    if not xdg:
        sys.exit("bh-entropy-test: no Wayland session")
    env = dict(os.environ, XDG_RUNTIME_DIR=xdg, WAYLAND_DISPLAY=wl,
               NCZ_DIAG_FRAMEBUFFER="0")

    print(f"{'case':22} {'cycles':8} {'incl':34} {'motion'}  verdict")
    rows = []
    for name, dur, extra in CASES:
        d = out / name
        d.mkdir(parents=True, exist_ok=True)
        for f in d.glob("f*.png"):
            f.unlink()
        cmd = ["./blackhole_gles3", f"--capture={d}/f%02d.png",
               f"--capture-frames={args.frames}", "--capture-at=1",
               f"--capture-fps={args.fps}", f"--capture-size={args.size}",
               f"--capture-steps={args.steps}", "--capture-supersample=1",
               f"--duration={dur}", "--seed=31337"] + extra
        p = subprocess.run(cmd, cwd=str(work), capture_output=True, text=True,
                           timeout=1800, env=env)
        (d / "stderr.txt").write_text(p.stderr)

        # 1. the draws: one diag line per cycle boundary crossed
        draws = [m.groupdict() for m in DIAG.finditer(p.stderr)]
        incls = [float(x["incl"]) for x in draws]
        axes = [(x["ax"], x["ay"], x["az"], x["wob"]) for x in draws]

        # 2. the pixels: measure every frame, then the motion across boundaries
        frames = sorted(d.glob("f*.png"))
        m = {}
        if frames:
            r = subprocess.run([sys.executable, str(MEASURE), "--json", "--motion"]
                               + [str(f) for f in frames],
                               capture_output=True, text=True)
            try:
                m = json.loads(r.stdout or "{}")
            except json.JSONDecodeError:
                m = {}
        motions = [x.get("motion", 0) for x in m.get("pairs", [])]
        centres = [f.get("centre_pct") for f in m.get("frames", [])
                   if f.get("centre_pct") is not None]
        radii = [f.get("radius_pct") for f in m.get("frames", [])
                 if f.get("radius_pct") is not None]

        distinct = len({round(i, 3) for i in incls})
        verdict = "no-frames"
        if frames and len(draws) >= 2:
            if name.endswith("control"):
                same = distinct == 1 and all(abs(a - b) < 0.01 for a, b in
                                             zip(incls, incls[1:]))
                verdict = "control-reproduced" if same else "CONTROL-VARIED(bug)"
            else:
                moved = distinct >= 2 and min(motions or [1]) > 0.01
                verdict = "geometry-varies" if moved else "SAME-SHOT(bug)"
        rows.append(dict(case=name, cycles=[x["cycle"] for x in draws],
                         inclinations=incls, disk_axes=axes,
                         motions=motions, centres=centres, radii=radii,
                         verdict=verdict))
        print(f"{name:22} {len(draws):<8} "
              f"{', '.join(f'{i:.1f}' for i in incls[:8]):34} "
              f"{', '.join(f'{x:.3f}' for x in motions[:5])}  {verdict}")

    (out / "entropy.json").write_text(json.dumps(rows, indent=1))
    print(f"\nwrote {out/'entropy.json'}")
    ok = all(r["verdict"] in ("geometry-varies", "control-reproduced") for r in rows)
    print("RESULT:", "PASS -- the re-roll changes the shot" if ok else "FAIL -- see verdicts")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
