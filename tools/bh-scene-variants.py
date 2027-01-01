#!/usr/bin/python3
"""Count the distinct Black Hole program variants the engine can select.

Design-measurement tool for docs/BLACKHOLE-SCENE-ENGINE-DESIGN.md section 2.3:
the design claims the unified scene engine cuts the scene-keyed program
families from 7 to 4 scene-independent ones. This script measures the "today"
side of that claim straight from source, with no engine build and no GPU:

  1. the warm-variant table in src/bh_warm_variants.c (rows x axes),
  2. the per-scene row distribution (one row per scene id),
  3. the distinct BH_SCENE values the engine can emit (src/blackhole_scenes.h),
  4. the emitted compile-time define blocks in src/gles3_blackhole.c load(),
  5. the integrator-family split in vendor/blackhole/blackhole.frag
     (BH_MULTI scenes vs the single-hole family).

Every number it prints is also asserted against the source, so the design
document's citations cannot drift silently. Exit status is nonzero when any
check fails. Explicit raise SystemExit checks are used (not assert), so the
tool stays strict under `python3 -O` too.

Usage: python3 tools/bh-scene-variants.py [--repo DIR]
"""
import argparse
import re
import sys
from pathlib import Path

# What the design document claims for the current tree. Keep in sync with
# docs/BLACKHOLE-SCENE-ENGINE-DESIGN.md sections 1.5 and 2.3.
EXPECTED_WARM_ROWS = 21
EXPECTED_SCENE_VALUES = 20         # BH_SCENES minus "random"
EXPECTED_ROWS_PER_SCENE = {
    "single": 6, "binary": 2, "merger": 2, "tidal-disruption": 2,
    "galaxy-zoom": 4, "three-body": 2, "quasar": 1,
    "birth-collapse": 1, "birth-neutron": 1,
    # no row of their own in the variant table
    "pulsar": 0, "magnetar": 0,
    "xray-binary": 0, "precessing-jets": 0, "colliding-winds": 0,
    "supernova-remnant": 0, "type-ia": 0, "wormhole": 0,
    "core-collapse": 0, "grb": 0, "grb-far": 0,
}
# BH_MULTI is defined for exactly these scene ids (blackhole.frag).
MULTI_SCENES = {1, 2, 5}
# Compile-time axes present in load()'s primary snprintf format string.
EXPECTED_PRIMARY_AXES = {
    "BH_SCENE", "BH_LIGHT", "BH_THERMAL", "BH_INFALL_CAMERA", "BH_HOST_GALAXY",
    "BH_AMBIENT_VOLUMES", "BH_INFALL_SPRITE", "BH_KERR", "BH_TIDAL",
    "BH_LITE", "BH_TDE_SOLID", "BH_NO_DISK_FOLDS", "BH_NO_DISK_EMISSION", "BH_VOXEL_DDA",
    "BH_ZOOM_NO_JET", "BH_ZOOM_BAKED_NOISE",
}


def check(cond: bool, msg: str):
    """Assert-like guard that survives `python3 -O` (asserts are stripped)."""
    if not cond:
        raise SystemExit(msg)


def read(repo: Path, rel: str) -> str:
    path = repo / rel
    if not path.is_file():
        raise SystemExit(f"missing source file: {path}")
    return path.read_text(encoding="utf-8")


def scene_names(repo: Path):
    """The --scene enum names, in BH_SC_* order (blackhole_scenes.h)."""
    text = read(repo, "src/blackhole_scenes.h")
    m = re.search(r'#define BH_SCENES "([^"]+)"', text)
    if not m:
        raise SystemExit("BH_SCENES define not found in src/blackhole_scenes.h")
    names = [n for n in m.group(1).split(",") if n.strip() != ""]
    enum = re.search(r"enum \{\s*(BH_SC_[^}]*)\}", text)
    if not enum:
        raise SystemExit("scene enum not found in src/blackhole_scenes.h")
    ids = [i.strip() for i in enum.group(1).split(",") if i.strip() != "BH_SC_COUNT"]
    shipped = [n for n in names if n != "random"]
    if len(ids) != len(shipped):
        raise SystemExit(f"scene enum ({len(ids)}) and BH_SCENES minus random "
                         f"({len(shipped)}) disagree: {ids} vs {shipped}")
    return shipped, ids


def strip_c_comments(text):
    """Remove C comments while preserving line numbering."""
    tokens = re.compile(r"""("(?:[^"\\]|\\.)*"|'(?:[^'\\]|\\.)*')|(/\*.*?(?:\*/|$)|//[^\n]*)""", re.S)
    return tokens.sub(
        lambda m: m[0] if m[1] else re.sub(r'[^\n]', ' ', m[0]), text
    )


def strip_c_string_literals(text):
    """Keep C string-literal contents; blank comments and non-literal text."""
    out = []
    i = 0
    while i < len(text):
        two = text[i:i + 2]
        if two == '/*':
            end = text.find('*/', i + 2)
            end = len(text) if end < 0 else end + 2
            out.append('\n' * text[i:end].count('\n'))
            i = end
        elif two == '//':
            end = text.find('\n', i + 2)
            if end < 0:
                end = len(text)
            i = end
        elif text[i] == '"':
            end = i + 1
            while end < len(text):
                if text[end] == '\\':
                    end += 2
                elif text[end] == '"':
                    end += 1
                    break
                else:
                    end += 1
            out.append(text[i:end])
            i = end
        elif text[i] == "'":
            end = i + 1
            while end < len(text):
                if text[end] == '\\':
                    end += 2
                elif text[end] == "'":
                    end += 1
                    break
                else:
                    end += 1
            out.append(' ')
            i = end
        else:
            out.append(text[i])
            i += 1
    return ''.join(out)


def warm_rows(repo: Path):
    """Distinct warm-variant rows: (scene id, axis tuple)."""
    text = strip_c_comments(read(repo, "src/bh_warm_variants.c"))
    table = re.search(r"bh_warm_table\[\]\s*=\s*\{(.*?)\n\};", text, re.S)
    if not table:
        raise SystemExit("bh_warm_table not found in src/bh_warm_variants.c")
    rows = []
    for row in re.finditer(r"\{\s*(BH_SC_\w+)\s*,([^{}]*)\}", table.group(1)):
        scene = row.group(1)
        fields = [field.strip() for field in row.group(2).split(',') if field.strip()]
        if not fields:
            raise SystemExit(f"warm-variant row has no axes: {row.group(0)!r}")
        try:
            axes = tuple(int(field) for field in fields)
        except ValueError:
            raise SystemExit(f"unparsed warm-variant row: {row.group(0)!r}")
        if (scene, axes) in rows:
            raise SystemExit(f"duplicate warm-variant row: {scene} {axes}")
        rows.append((scene, axes))
    return rows


def emit_axes(repo: Path):
    """Compile-time define axes named in load()'s primary snprintf format.

    The call is located by matching parentheses, so format-string semicolons
    do not truncate it. C comments are removed first and non-literal C text is
    blanked, preventing prose in load() from being mistaken for a define.
    """
    text = strip_c_comments(read(repo, "src/gles3_blackhole.c"))
    text = re.sub(r'char\s+def\s*\[\s*[0-9A-Za-z_]+\s*\]', 'char def[]', text)
    start = re.search(r'\bdef\s*\[\s*\]\s*;', text)
    if not start:
        raise SystemExit("define buffer not found in src/gles3_blackhole.c")
    start_pos = start.end()
    call = re.compile(r'\bsnprintf\s*\(\s*def\s*[,)]').search(text, start_pos)
    if not call:
        raise SystemExit("primary define snprintf not found in load()")
    open_paren = text.index('(', call.start())
    depth = 1
    pos = open_paren + 1
    in_string = False
    escaped = False
    while pos < len(text) and depth:
        ch = text[pos]
        if in_string:
            if escaped:
                escaped = False
            elif ch == '\\':
                escaped = True
            elif ch == '"':
                in_string = False
        elif ch == '"':
            in_string = True
        elif ch == '(':
            depth += 1
        elif ch == ')':
            depth -= 1
            if depth == 0:
                break
        pos += 1
    if depth:
        raise SystemExit("unterminated primary define snprintf in load()")
    call_text = strip_c_string_literals(text[open_paren:pos + 1])
    primary = set(re.findall(r'#define\s+(BH_\w+)', call_text))
    return sorted(primary)


def integrator_split(repo: Path):
    """Which scene ids compile the multi-hole integrator (blackhole.frag)."""
    text = read(repo, "vendor/blackhole/blackhole.frag")
    m = re.search(r"#if BH_SCENE==([0-9 ]+)\s*\|\|\s*BH_SCENE==([0-9 ]+)\s*\|\|\s*BH_SCENE==([0-9 ]+)\s*\n#define BH_MULTI 1", text)
    if not m:
        raise SystemExit("BH_MULTI gate not found in vendor/blackhole/blackhole.frag")
    return {int(g) for g in m.groups()}


def check_repo(repo: Path):
    """Measure the source tree and enforce every documented count."""
    shipped, ids = scene_names(repo)
    print(f"scene values (--scene, excluding random): {len(shipped)} -> {', '.join(shipped)}")
    check(len(shipped) == EXPECTED_SCENE_VALUES,
          f"expected {EXPECTED_SCENE_VALUES} scenes, got {len(shipped)}")

    rows = warm_rows(repo)
    print(f"warm-variant table rows: {len(rows)}")
    check(len(rows) == EXPECTED_WARM_ROWS,
          f"expected {EXPECTED_WARM_ROWS} warm rows, got {len(rows)}")

    per_scene = {}
    for scene, axes in rows:
        per_scene[scene] = per_scene.get(scene, 0) + 1
        check(len(axes) == 11, f"{scene}: expected 11 warm flags, got {axes}")
        if scene != "BH_SC_GALAXY":
            check(axes[-2:] == (0, 0), f"{scene}: unexpected zoom flags {axes[-2:]}")
    zoom = {axes for scene, axes in rows if scene == "BH_SC_GALAXY"}
    check(zoom == {(0,) * 9 + (jet_off, baked) for jet_off in (0, 1) for baked in (0, 1)},
          f"expected all four base zoom jet/noise combinations, got {sorted(zoom)}")
    for i, enum_id in enumerate(ids):
        name = shipped[i]
        want = EXPECTED_ROWS_PER_SCENE.get(name)
        if want is None:
            raise SystemExit(f"no expected row count for scene {name}")
        got = per_scene.get(enum_id, 0)
        print(f"  {name:16s} ({enum_id:12s}): {got} warm rows (design doc expects {want})")
        check(got == want, f"{name}: expected {want} warm rows, got {got}")

    primary = emit_axes(repo)
    check(set(primary) == EXPECTED_PRIMARY_AXES,
          f"primary axes {sorted(primary)} != expected {sorted(EXPECTED_PRIMARY_AXES)}")
    print(f"compile-time axes named in load()'s primary format: {len(primary)} -> {', '.join(primary)}")

    multi = integrator_split(repo)
    check(multi == MULTI_SCENES, f"BH_MULTI scenes {multi} != expected {MULTI_SCENES}")
    single_family = [n for i, n in enumerate(shipped) if i not in multi]
    print(f"integrator families: multi-hole = {sorted(multi)}; single-hole family = {single_family}")
    print(f"scene-keyed program families today: {len(shipped)} (the design targets 4 scene-independent ones)")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--repo", default=".", help="repository root (default: cwd)")
    args = ap.parse_args()
    repo = Path(args.repo).resolve()
    check_repo(repo)
    print("bh-scene-variants: all checks pass; counts match the design document")
    return 0


if __name__ == "__main__":
    sys.exit(main())
