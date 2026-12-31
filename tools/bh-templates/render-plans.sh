#!/bin/bash
# render-plans.sh <flight-plans.json> <outdir> [ids...]
set -u
J=${1:?}; OUT=${2:?}; shift 2
J="$(realpath "$J")"
BIN=${BIN:-/usr/lib/ncz-screensavers/blackhole_gles3}
mkdir -p "$OUT"; OUT="$(realpath "$OUT")"; cd "$(dirname "$0")" || exit 1
export XDG_RUNTIME_DIR=/run/user/$(id -u)
export WAYLAND_DISPLAY=$(basename "$(ls /run/user/$(id -u)/wayland-* 2>/dev/null | head -1)")
python3 - "$J" "$OUT" "$BIN" "$@" <<'PY'
import json, subprocess, sys, zlib
jf,out,binp=sys.argv[1],sys.argv[2],sys.argv[3]; want=set(sys.argv[4:])
for p in json.load(open(jf))["plans"]:
    if want and p["id"] not in want: continue
    seed=zlib.crc32(p["id"].encode())%100000
    args=[binp,"--scene=single","--style=enhanced","--flyby="+p["flyby"],
          f"--distance-min={p['distance_min']}",f"--distance-max={p['distance_max']}",
          f"--inclination={p['inclination']}",f"--speed={p['speed']}",
          "--palette=kipthorne","--turbulence=0.9","--beaming=1.2","--jet=0",
          f"--capture={out}/{p['id']}-%02d.png","--capture-frames=2","--capture-at=14",
          "--capture-fps=0.02","--capture-size=480x270","--capture-steps=160",
          "--capture-supersample=1",f"--seed={seed}"]
    r=subprocess.run(args,capture_output=True,text=True,timeout=180)
    print(f"{p['id']:22} {'ok' if r.returncode==0 else 'FAIL'}")
PY
