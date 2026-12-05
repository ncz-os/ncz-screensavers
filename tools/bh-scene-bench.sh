#!/bin/bash
# Per-scene GPU frame-time benchmark, headless (surfaceless EGL), no desktop session needed.
#
#   tools/bh-scene-bench.sh [--binary build/blackhole_gles3] [--size 1920x1080] [--steps 120] [--frames 16] [--out DIR] [scene ...]
#
# Uses the offline capture path, one sample per pixel, and reports gpu_ms: the time of the scene's draw
# up to glFinish, before the frame is read back. The p50 of that is the GPU cost of the scene at this
# size and step count. (render_read_ms also includes the CPU readback and accumulation and says nothing
# about the GPU; the engine's headless real-time loop does no work for the non-default scenes.)
# Select the GPU per process with __EGL_VENDOR_LIBRARY_FILENAMES (glvnd) or DRI_PRIME.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN=$ROOT/build/blackhole_gles3; SIZE=1920x1080; STEPS=120; FRAMES=16; OUT=${TMPDIR:-$ROOT}/bh-scene-bench
while [ $# -gt 0 ]; do case "$1" in
  --binary) BIN=$2; shift 2;; --size) SIZE=$2; shift 2;; --steps) STEPS=$2; shift 2;;
  --frames) FRAMES=$2; shift 2;; --out) OUT=$2; shift 2;;
  -*) echo "unknown option $1" >&2; exit 2;; *) break;; esac; done
SCENES=("$@"); [ ${#SCENES[@]} -eq 0 ] && SCENES=(single binary merger tidal-disruption galaxy-zoom three-body quasar)
mkdir -p "$OUT" || exit 2
for sc in "${SCENES[@]}"; do
  L=$OUT/$sc.log; rm -f "$OUT/$sc"-*.png
  ( cd "$ROOT" && exec env EGL_PLATFORM=surfaceless NCZ_HARNESS_HEADLESS=$SIZE NCZ_BLACKHOLE_PERF_LOG=1 \
      NCZ_BLACKHOLE_CONFIG=$OUT/absent.conf XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-$OUT} \
      timeout 300 "$BIN" --telemetry=false --seed=12345 --scene="$sc" --capture="$OUT/$sc-%d.png" \
      --capture-frames="$FRAMES" --capture-fps=2 --capture-at=6 --capture-size="$SIZE" --capture-supersample=1 --capture-steps="$STEPS" ) >"$L" 2>&1
  r=$(grep -m1 '^RENDERER=' "$L" | cut -c10-60)
  n=$(grep -c 'gpu_ms=' "$L")
  if [ "$n" -lt 4 ]; then echo "$sc: no frames [$r] ($(grep -m1 -E 'guard|rror' "$L" | cut -c1-90))"; rm -f "$OUT/$sc"-*.png; continue; fi
  grep -o 'gpu_ms=[0-9.]*' "$L" | cut -d= -f2 | tail -n +3 | sort -n | \
    awk -v sc="$sc" -v r="$r" '{a[NR]=$1} END{m=a[int(NR/2)+1]; printf "%s: gpu p50=%.1f ms (%.0f fps) [%s]\n", sc, m, 1000/m, r}'
  rm -f "$OUT/$sc"-*.png
done
