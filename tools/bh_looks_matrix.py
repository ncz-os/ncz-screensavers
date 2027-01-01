#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Which looks change which picture, measured.

usage: bh_looks_matrix.py run <build-dir> <out-dir> [--scenes a,b] [--jobs N]
       bh_looks_matrix.py measure <out-dir> > measured.json
       bh_looks_matrix.py check <out-dir> [table.json]

<build-dir> holds engine_test (ports/ios/tests/mac-build.sh). `run` draws every
scene with each engine at a held moment, once as it is and once per line of
cases(); `measure` compares the pictures; `check` compares that with the table
the app reads (apple/Resources/blackhole-looks.json) and fails where they differ.
"""

import argparse
import concurrent.futures
import json
import os
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
TABLE = ROOT / "apple/Resources/blackhole-looks.json"
PIN = "--voxel-quality=high --voxel-resolution=100 --voxel-fps=30 --thermal-control=false --adaptive=false --autotour=off"
# Two draws: another seed, another moment, with and without a catalog object.
CONFIGS = {
    "a": {"BH_SEED": "7", "BH_PIN": PIN},
    "b": {"BH_SEED": "23", "BH_PIN": PIN + " --catalog-object=off", "BH_MOMENT": "47"},
}
GROUPS = ("Look", "Image", "Sky", "Jets", "Overlay")
ALSO = ("temperature", "temperature-profile")
STYLES = (
    "cinematic-disk",
    "cinematic",
    "dark-lens",
    "enhanced",
    "kerr",
    "no-doppler",
    "riaf",
    "schwarzschild",
    "sweep",
    "swirl",
    "thick-torus",
    "thin-disk-relativistic",
)
# Settings that only act on top of another one: compared with that one alone.
UNDER = {
    "corona-extent": ["--corona=2"],
    "corona-temperature": ["--corona=2"],
    "cycle-interval": ["--cycle-palettes=frost,ember"],
    "fringe": ["--palette=whitehole"],
    "hot-sector": ["--palette=stylized"],
    "hardening": ["--palette=thermal"],
    "bloom": ["", "--palette=singularity", "--palette=eht"],
    "beaming": ["", "--palette=stylized", "--palette=thermal"],
    "doppler": ["", "--palette=thermal"],
    "doppler-shift": ["", "--palette=thermal"],
    "telemetry-font": ["--hud-style=classic"],
    # The telescope blur needs an object with a known mass and distance.
    "eht-look": ["", "--preset=m87-star"],
    "eht-beam": ["--preset=m87-star"],
    "eht-distance": ["--preset=m87-star --eht-look=true"],
}
VALUES = {
    "seasonal": ["christmas", "frost"],
    "galaxy-type": ["spiral", "ring", "e0"],
    "galaxy-object": ["m87", "cygnus-a", "off"],
    "cycle-palettes": ["frost,ember"],
    "nebula": ["off", "2"],
    "nebula-kinds": [],
    "hud-readouts": ["object,mass"],
    "hud-hide": ["object,mass,distance,clocks"],
}


def options():
    """(name, type, default, min, max, choices, group) of the engine's table."""
    text = (ROOT / "src/blackhole_opts.h").read_text()
    for name, value in re.findall(r'#define (BH_\w+) "([^"]*)"', text):
        text = re.sub(rf"(?<![\w\"]){name}(?![\w\"])", f'"{value}"', text)
    text = text.split("BH_OPTS[] = {", 1)[1]
    text = re.sub(
        r"#ifdef NCZ_SDL\n(.*?)#else\n.*?#endif\n", r"\1", text, flags=re.DOTALL
    )
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.DOTALL)
    text = re.sub(r'"\s*\n\s*"', "", text)
    s = r'"((?:[^"\\]|\\.)*)"'
    row = re.compile(
        rf"\{{\s*{s},\s*NCZ_OPT_(\w+),\s*{s},\s*([-\d.]+),\s*([-\d.]+),\s*{s},\s*{s},\s*"
        rf"(?:NULL|{s}),\s*{s},\s*{s},\s*{s}\s*\}}"
    )
    for m in row.finditer(text):
        yield m[1], m[2], m[3], float(m[4]), float(m[5]), m[6], m[11]


def excluded():
    text = (ROOT / "ports/ios/app/SimSettings.swift").read_text()
    block = text.split("static let excluded", 1)[1].split("]\n", 1)[0]
    return set(re.findall(r'"([a-z-]+)": "', block))


def settings():
    """The options a viewer can change that could be a matter of looks."""
    skip = excluded()
    return [
        o for o in options() if o[0] not in skip and (o[6] in GROUPS or o[0] in ALSO)
    ]


def values(option):
    name, kind, default, low, high, choices, _ = option
    if name in VALUES:
        return VALUES[name]
    if kind == "BOOL":
        return ["false" if default == "true" else "true"]
    if kind == "ENUM":
        return [c for c in choices.split(",") if c != default]
    if kind in ("FLOAT", "INT") and high > low:
        return [f"{v:g}" for v in (low, high) if v != float(default)]
    return []


def cases():
    """[(line name, options, name of the line it is compared with)]."""
    out, seen = [], {"": "base"}

    def line(opts, name, ref):
        if opts not in seen:
            seen[opts] = name
            out.append((name, opts, ref))
        return seen[opts]

    palettes = next(o for o in options() if o[0] == "palette")
    # Palettes first: each is painted over the running scene.
    for p in palettes[5].split(","):
        line(f"--palette={p}", f"theme.{p}", "base")
    # Controls repeat a pinned value: the same request, the scene started again.
    line("--voxel-fps=30", "control.1", "base")
    for style in STYLES:
        extra = " --disk-blackbody=off" if style == "cinematic-disk" else ""
        ref = line("--palette=kipthorne", "theme.kipthorne", "base")
        line(f"--preset={style}{extra} --palette=kipthorne", f"style.{style}", ref)
        ref = line("--palette=frost", "theme.frost", "base")
        line(f"--preset={style}{extra} --palette=frost", f"style.{style}~frost", ref)
    line("--voxel-fps=30 --voxel-quality=high", "control.styles", "base")
    hud = None
    # "randomize" deals a look that stays with the engine: after every other line.
    for option in sorted(settings(), key=lambda o: o[0] == "randomize"):
        name = option[0]
        if name == "randomize":
            line("--voxel-resolution=100", "control.2", "base")
        if name == "palette":
            continue
        overlay = option[6] == "Overlay"
        if overlay and hud is None:
            hud = line("--hud-opacity=0.85", "hud.base", "base")
        for n, under in enumerate(UNDER.get(name, [""])):
            if under:
                tag = (
                    ("hud.under." if overlay else "under.")
                    + under.split("=", 1)[0][2:]
                    + "-"
                    + under.split("=", 1)[1]
                )
                ref = line(
                    under,
                    tag.replace(",", "+").replace(" --", "+"),
                    hud if overlay else "base",
                )
            else:
                ref = hud if overlay else "base"
            for v in values(option):
                opts = f"{under} --{name}={v}".strip()
                prefix = "hud" if overlay else "opt"
                suffix = f"~{n}" if n else ""
                line(opts, f"{prefix}.{name}.{v.replace(',', '+')}{suffix}", ref)
    return out


def scenes():
    text = (ROOT / "ports/ios/app/Scenes.swift").read_text()
    block = text.split("enum SceneKind", 1)[1].split("var id:", 1)[0]
    out = []
    for body in re.findall(r"^    case (.*)$", block, flags=re.MULTILINE):
        for part in body.split(","):
            raw = re.search(r'= "([^"]+)"', part)
            out.append(raw[1] if raw else part.strip())
    return out


def unseen(out, engine, config, scene):
    """The lines still worth drawing: settings not yet seen to change the scene,
    with the lines they are compared with and the controls."""
    rows = (
        measure(out, [(engine, config, scene)])["looks"].get(engine, {}).get(scene, {})
    )
    all_cases = cases()
    keep = {
        n
        for n, _, _ in all_cases
        if n.startswith("control")
        or (key_of(n) and not rows.get(key_of(n), {}).get("hit"))
    }
    refs = {n: r for n, _, r in all_cases}
    for name in list(keep):
        while (name := refs.get(name)) and name != "base":
            keep.add(name)
    return [c for c in all_cases if c[0] in keep]


def run(build, out, names, jobs, engines):
    build, out = build.resolve(), out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    todo = out / "cases.tsv"
    todo.write_text("".join(f"{n}\t{o}\n" for n, o, _ in cases()))

    def one(job):
        engine, config, scene = job
        d = out / engine / config / scene
        if (d / "done").exists():
            return job, 0
        d.mkdir(parents=True, exist_ok=True)
        # No memory of earlier scenes: the same request draws the same object.
        env = dict(
            os.environ,
            NCZ_BH_SCENE_MEMORY="off",
            **CONFIGS[config],
            BH_ONLY=f",{scene},",
            BH_ENGINE=engine,
            BH_SIZE="480x270",
            NCZ_PRESET_DIR=str(build / "presets"),
            CFFIXED_USER_HOME=str(out / "home" / scene),
        )
        (out / "home" / scene).mkdir(parents=True, exist_ok=True)
        todo_here = todo
        if config != "a":
            todo_here = d / "cases.tsv"
            todo_here.write_text(
                "".join(f"{n}\t{o}\n" for n, o, _ in unseen(out, engine, "a", scene))
            )
        with open(d / "out.tsv", "w") as log:
            code = subprocess.run(
                [build / "engine_test", "matrix", d, todo_here],
                env=env,
                stdout=log,
                cwd=build,
                stderr=subprocess.DEVNULL,
                check=False,
            ).returncode
        if not code:
            (d / "done").touch()
        print(engine, config, scene, "rc", code, flush=True)
        return job, code

    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        failed = []
        # A config at a time: the second reads what the first found.
        for config in CONFIGS:
            failed += [
                j
                for j, code in pool.map(
                    one, [(e, config, s) for e in engines for s in names]
                )
                if code
            ]
    print("failed:", failed)


# A picture "changes" when this share of its pixels (percent) differs plainly,
# and more than a start of the same picture again does.
STILL = 3.0  # percent two draws of the same request may differ
FLOOR = 0.5  # percent of pixels: a change to the picture that can be seen
HUD_FLOOR = 0.08  # readouts are small text: fewer pixels, plainly seen
SPARSE = (
    "stars",
    "star-density",
    "bright-stars",
    "sky-extras",
)  # single pixels: as readouts
ENGINES = ("voxel", "ray")


def key_of(line):
    """The setting a line of cases() measures; None for references and controls."""
    kind, _, rest = line.partition(".")
    if kind == "theme":
        return "theme"
    if kind == "style":
        return "style." + rest.split("~")[0]
    if kind in ("opt", "hud") and rest != "base" and not rest.startswith("under."):
        return rest.split(".")[0]
    return None


def picture(path):
    import numpy as np

    data = path.read_bytes()
    head = data.split(b"\n", 3)
    w, h = map(int, head[1].split())
    return np.frombuffer(head[3], np.uint8, w * h * 3).reshape(h, w, 3).astype(np.int16)


def changed(a, b):
    return 100.0 * float((abs(a - b).sum(axis=2) > 24).mean())


def lit(a):
    return float((a.max(axis=2) > 40).mean())


def measure(out, only=None, engines=ENGINES):
    """{engine: {scene: {key: [best change %, line, config, blanks]}}}, noise."""
    found, noise = {}, {}
    refs = {name: ref for name, _, ref in cases()}
    for engine in engines:
        for config in CONFIGS:
            for d in sorted((out / engine / config).glob("*")):
                scene = d.name
                if only and (engine, config, scene) not in only:
                    continue
                if not (d / "done").exists():
                    sys.exit(f"{d}: not finished")
                load = lambda name, d=d, scene=scene, engine=engine: (
                    picture(p)
                    if (p := d / f"{scene}-{engine}-{name}.ppm").exists()
                    else None
                )
                base = load("base")
                if base is None:  # an engine that does not draw this scene
                    continue
                still = max(
                    (
                        changed(base, c)
                        for n in ("control.1", "control.styles", "control.2")
                        if (c := load(n)) is not None
                    ),
                    default=0.0,
                )
                noise[f"{engine}/{config}/{scene}"] = round(still, 3)
                if still > STILL:  # the harness, not the setting, moved the picture
                    print(
                        f"{d}: the same request drew {still:.2f}% differently",
                        file=sys.stderr,
                    )
                threshold = 1.5 * still
                rows = found.setdefault(engine, {}).setdefault(scene, {})
                for name, ref in refs.items():
                    key = key_of(name)
                    shot, was = load(name), load(ref)
                    if key is None or shot is None or was is None:
                        continue
                    share = changed(shot, was)
                    fine = name.startswith("hud.") or key in SPARSE
                    hit = share > max(HUD_FLOOR if fine else FLOOR, threshold)
                    blanks = lit(was) > 0.002 and lit(shot) < 0.1 * lit(was)
                    row = rows.setdefault(
                        key,
                        {
                            "best": 0.0,
                            "hit": False,
                            "line": name,
                            "config": config,
                            "blanks": 0,
                            "draws": 0,
                            "bare": False,
                        },
                    )
                    row["draws"] += 1
                    row["blanks"] += blanks
                    row["hit"] |= hit
                    # Seen with nothing else set: no other option is needed.
                    row["bare"] |= hit and ref.startswith(
                        ("base", "hud.base", "theme.")
                    )
                    if share >= row["best"]:
                        row.update(best=round(share, 3), line=name, config=config)
    return {"looks": found, "noise": noise}


def check(out, table, tv=False):
    """Disagreements between the table and the pictures."""
    table = json.loads(table.read_text())
    seen = measure(out, engines=("voxel",) if tv else ENGINES)
    got = seen["looks"]
    wrong = [
        f"{where}: the same request drew {still}% differently"
        for where, still in seen["noise"].items()
        if still > STILL
    ]
    for engine, scenes_ in got.items():
        engine = "tv" if tv else engine  # Apple TV's own build, voxels only
        for scene, rows in scenes_.items():
            listed = set(table["looks"][scene].get(engine, []))
            exceptions = table.get("byCode", {}).get(scene, {}).get(engine, {})
            for key, row in rows.items():
                if key not in table["settings"]:
                    wrong.append(f"{key}: not in the table's settings")
                elif (
                    key not in exceptions
                    and row["hit"] != (key in listed)
                    and not (row["blanks"] and key not in listed)
                ):
                    wrong.append(
                        f"{engine} {scene} {key}: table says {key in listed}, "
                        f"pictures {row['best']}% ({row['line']}, {row['config']})"
                    )
    return wrong


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("command", choices=("run", "cases", "measure", "check"))
    ap.add_argument("paths", nargs="*", type=pathlib.Path)
    ap.add_argument("--scenes")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--engines", default="voxel,ray")
    ap.add_argument(
        "--tv", action="store_true", help="check: the renders are Apple TV's"
    )
    opts = ap.parse_args()
    if opts.command == "cases":
        for c in cases():
            print(*c, sep="\t")
    elif opts.command == "measure":
        json.dump(
            measure(opts.paths[0], engines=opts.engines.split(",")),
            sys.stdout,
            indent=1,
            sort_keys=True,
        )
    elif opts.command == "check":
        wrong = check(
            opts.paths[0], opts.paths[1] if len(opts.paths) > 1 else TABLE, opts.tv
        )
        print(*wrong, sep="\n")
        return 1 if wrong else 0
    else:
        run(
            *opts.paths,
            opts.scenes.split(",") if opts.scenes else scenes(),
            opts.jobs,
            opts.engines.split(","),
        )


if __name__ == "__main__":
    sys.exit(main())
