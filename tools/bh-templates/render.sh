#!/bin/bash
# render.sh <templates.json> <outdir> [ids...]
# Render one still per template through the installed engine, so a template
# library can be LOOKED AT. Any subset of ids may be given.
set -u
J=${1:?templates.json}; OUT=${2:?outdir}; shift 2
J="$(realpath "$J")"
BIN=${BIN:-/usr/lib/ncz-screensavers/blackhole_gles3}
mkdir -p "$OUT"
OUT="$(realpath "$OUT")"
cd "$(dirname "$0")" || exit 1
export XDG_RUNTIME_DIR=/run/user/$(id -u)
export WAYLAND_DISPLAY=$(basename "$(ls /run/user/$(id -u)/wayland-* 2>/dev/null | head -1)")
python3 - "$J" "$OUT" "$BIN" "$@" <<'PY'
import json, subprocess, sys, os, zlib
jf, out, binp = sys.argv[1], sys.argv[2], sys.argv[3]
want = set(sys.argv[4:])
d = json.load(open(jf))
n = 0
for t in d["templates"]:
    if want and t["id"] not in want:
        continue
    args = [binp]
    for k, v in t["options"].items():
        if isinstance(v, bool):
            v = "true" if v else "false"
        args.append(f"--{k}={v}")
    args += [f"--capture={out}/{t['id']}-%02d.png", "--capture-frames=2",
             "--capture-at=18", "--capture-fps=0.02", "--capture-size=480x270",
             "--capture-steps=140", "--capture-supersample=1",
             # A DIFFERENT SEED PER TEMPLATE. Rendering the whole library with
             # one fixed seed gave every template the same camera phase, so the
             # grid looked like one still in ten colourways -- that was the
             # harness, not the engine.
             # Deterministic per-template seed (crc32, not hash(): Python's
             # hash is salted per process, so a re-run would reshuffle the
             # library).
             f"--seed={zlib.crc32(t['id'].encode()) % 100000}"]
    r = subprocess.run(args, capture_output=True, text=True, timeout=180)
    ok = r.returncode == 0
    print(f"{t['id']} {t['name']:28} {'ok' if ok else 'FAIL ' + (r.stderr.strip().splitlines() or [''])[-1][:60]}")
    n += 1
print("rendered", n)
PY
