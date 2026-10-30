#!/usr/bin/env python3
"""bh-battery.py -- exercise every camera trajectory and many random systems.

Runs ON a test host (stdlib only; no PIL, no numpy: the arm64 boards have
neither) and drives the engine's own capture mode, so a frame is exactly what the
screensaver would draw, but with the animation clock under our control. That is
what makes "the view is never static" measurable: two frames 20-40 scene-seconds
apart either differ or they do not.

PHASES
  flyby    every --flyby trajectory the engine exposes (auto, orbit, slow-orbit,
           equatorial, polar, plunge, slingshot, drift, random, director, legacy)
  plans    the ten real deep-space encounters in flight-plans.json, each with its
           own flyby/distance/inclination/speed, palette rotated across the set
  scenes   every --scene type (single, binary, merger, tidal-disruption,
           galaxy-zoom, three-body)
  random   N independent systems with --randomize=everything: the engine rolls
           scene + palette + look, which is the "never the same twice" contract

Each run captures several frames, then bh-measure.py reports centring, shadow
radius and frame-to-frame motion. Results land in OUT/summary.tsv (one row per
run) and OUT/runs/<phase>/<name>/ (frames + stderr diag).

USAGE
  bh-battery.py --out ~/bhbattery --size 800x450 --steps 150 --random 16
  bh-battery.py --out ~/bhbattery --phase flyby --limit 2      (smoke test)
"""
import argparse
import json
import os
import pathlib
import shutil
import subprocess
import sys
import time

BIN = "/usr/lib/ncz-screensavers/blackhole_gles3"
MEASURE = pathlib.Path(__file__).resolve().parent / "bh-measure.py"
FLYBY = ["auto", "orbit", "slow-orbit", "equatorial", "polar", "plunge",
         "slingshot", "drift", "random", "director", "legacy"]
SCENES = ["single", "binary", "merger", "tidal-disruption", "galaxy-zoom", "three-body"]
PALETTES = ["kipthorne", "faithful", "eht", "stylized", "slingshot", "whitehole",
            "synthwave", "singularity", "psychedelic", "cygnus"]


def find_display():
    for d in [f"/run/user/{os.getuid()}", "/run/user/1000", "/run/user/0"]:
        p = pathlib.Path(d)
        if not p.is_dir():
            continue
        for s in sorted(p.glob("wayland-*")):
            if s.is_socket() or s.name.endswith("-lock") is False:
                return d, s.name
    return None, None


def read_plans():
    here = pathlib.Path(__file__).resolve().parent
    for c in (pathlib.Path(os.environ.get("NCZ_BH_PLANS", "")),
              here / "flight-plans.json",
              pathlib.Path(os.path.expanduser("~/.local/share/ncz/flight-plans.json")),
              pathlib.Path("/usr/share/ncz-screensavers/flight-plans.json")):
        if c and pathlib.Path(c).is_file():
            d = json.load(open(c))
            return d["plans"] if isinstance(d, dict) and "plans" in d else d
    return []


def run_capture(work, outdir, name, args, frames, at, step, size, steps, timeout):
    outdir.mkdir(parents=True, exist_ok=True)
    pattern = str(outdir / "f%02d.png")
    cmd = ["./blackhole_gles3", f"--capture={pattern}", f"--capture-frames={frames}",
           f"--capture-at={at}", f"--capture-fps={1.0 / step}",
           f"--capture-size={size}", f"--capture-steps={steps}",
           "--capture-supersample=1"] + args
    t0 = time.time()
    try:
        p = subprocess.run(cmd, cwd=str(work), capture_output=True, text=True,
                           timeout=timeout)
        rc, err = p.returncode, (p.stderr or "")
    except subprocess.TimeoutExpired as exc:
        rc, err = 124, f"timeout after {timeout}s: {exc}"
    (outdir / "stderr.txt").write_text(err)
    got = sorted(outdir.glob("f*.png"))
    return rc, got, err, round(time.time() - t0, 1)


def measure(frames):
    if not frames:
        return []
    cmd = [sys.executable, str(MEASURE), "--json", "--motion"] + [str(f) for f in frames]
    p = subprocess.run(cmd, capture_output=True, text=True)
    try:
        return json.loads(p.stdout or "{}")
    except json.JSONDecodeError:
        return {"error": (p.stderr or p.stdout)[-300:]}


def diag_facts(err):
    """Pull the engine's own record of what it rolled out of the diag stream."""
    facts = {}
    for tok in ("seed", "palette", "flyby", "scene", "periapsis", "inclination"):
        for line in err.splitlines():
            if f"blackhole launch {tok}=" in line:
                facts[tok] = line.split(f"{tok}=", 1)[1].split()[0]
                break
    return facts


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(pathlib.Path.home() / "bhbattery"))
    ap.add_argument("--size", default="800x450")
    ap.add_argument("--steps", type=int, default=150)
    ap.add_argument("--frames", type=int, default=3)
    ap.add_argument("--step", type=float, default=20.0, help="scene seconds between frames")
    ap.add_argument("--random", type=int, default=16)
    ap.add_argument("--phase", default="all")
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--timeout", type=int, default=600)
    args = ap.parse_args()

    out = pathlib.Path(os.path.expanduser(args.out))
    out.mkdir(parents=True, exist_ok=True)
    work = pathlib.Path.home() / "bhtest"
    (work / "vendor" / "blackhole").mkdir(parents=True, exist_ok=True)
    if not (work / "blackhole_gles3").exists():
        shutil.copy2(BIN, work / "blackhole_gles3")
    shader = "/usr/share/ncz-screensavers/shaders/blackhole.frag"
    shutil.copy2(shader, work / "vendor" / "blackhole" / "blackhole.frag")
    import hashlib
    shader_sha = hashlib.sha256(open(shader, "rb").read()).hexdigest()[:12]

    xdg, wayland = find_display()
    if not xdg:
        sys.exit("bh-battery: no Wayland session found; capture mode needs the GPU")
    os.environ["XDG_RUNTIME_DIR"] = xdg
    os.environ["WAYLAND_DISPLAY"] = wayland
    os.environ["NCZ_DIAG_FRAMEBUFFER"] = "0"

    rows, runs = [], 0
    summary = out / "summary.tsv"
    if not summary.exists():
        summary.write_text("phase\tname\tseed\tfacts\tframes\tcentre_max%\tradius_med%\t"
                           "motion\tchanged%\tverdict\n")

    def do(phase, name, extra, seed, at=2.0, step=None, frames=None):
        nonlocal runs
        runs += 1
        if args.limit and runs > args.limit:
            return False
        frames = frames or args.frames
        step = step or args.step
        d = out / "runs" / phase / name
        rc, got, err, secs = run_capture(work, d, name,
                                         [f"--seed={seed}"] + extra,
                                         frames, at, step, args.size, args.steps,
                                         args.timeout)
        m = measure(got)
        fr = m.get("frames", [])
        centres = [f["centre_pct"] for f in fr if f.get("centre_pct") is not None]
        radii = [f["radius_pct"] for f in fr if f.get("radius_pct") is not None]
        motions = [p["motion"] for p in m.get("pairs", []) if "motion" in p]
        changed = [p["changed_pct"] for p in m.get("pairs", []) if "changed_pct" in p]
        facts = diag_facts(err)
        cmax = max(centres) if centres else ""
        rmed = sorted(radii)[len(radii) // 2] if radii else ""
        mot = round(sum(motions) / len(motions), 4) if motions else ""
        chg = round(sum(changed) / len(changed), 1) if changed else ""
        verdict = "no-frames" if not got else "ok"
        if got and isinstance(cmax, float) and cmax > 5.0:
            verdict = f"off-centre({cmax}%)"
        elif got and isinstance(rmed, float) and not (5.0 <= rmed <= 25.0):
            verdict = f"radius({rmed}%)"
        elif got and motions and max(motions) < 0.005:
            verdict = "static"
        row = [phase, name, str(seed), json.dumps(facts, separators=(",", ":")),
               f"{len(got)}/{frames}", str(cmax), str(rmed), str(mot), str(chg), verdict]
        rows.append(row)
        with open(summary, "a") as fh:
            fh.write("\t".join(row) + "\n")
        print(f"{phase:7} {name:28} rc={rc} {secs:6.1f}s frames={len(got)}/{frames} "
              f"centre={cmax} radius={rmed} motion={mot} -> {verdict}", flush=True)
        return True

    phases = args.phase
    want = lambda p: phases in ("all", p)  # noqa: E731

    if want("flyby"):
        for i, f in enumerate(FLYBY):
            if not do("flyby", f, [f"--flyby={f}", "--palette=kipthorne",
                                   "--scene=single"], seed=4200 + i):
                break

    if want("plans"):
        plans = read_plans()
        if not plans:
            print("bh-battery: no flight-plans.json found; skipping plans", file=sys.stderr)
        for i, pl in enumerate(plans):
            if not do("plans", pl["id"],
                      [f"--flyby={pl.get('flyby', 'auto')}",
                       f"--distance-min={pl.get('distance_min', 0)}",
                       f"--distance-max={pl.get('distance_max', 0)}",
                       f"--inclination={pl.get('inclination', -1)}",
                       f"--speed={pl.get('speed', 1)}",
                       f"--palette={PALETTES[i % len(PALETTES)]}",
                       "--scene=single"] + pl.get("extra_args", []),
                      seed=pl.get("seed", 7300 + i), step=25.0):
                break

    if want("scenes"):
        for i, sc in enumerate(SCENES):
            if not do("scenes", sc, [f"--scene={sc}", f"--flyby={FLYBY[i]}",
                                     f"--palette={PALETTES[(i + 2) % len(PALETTES)]}"],
                      seed=5300 + i, step=30.0):
                break

    if want("random"):
        for i in range(args.random):
            if not do("random", f"sys{i:02d}", ["--randomize=everything",
                                                "--flyby=auto", "--scene=single"],
                      seed=0, step=30.0, frames=2):
                break

    print(f"\nwrote {summary}  ({runs} runs, {len(rows)} this invocation, shader={shader_sha})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
