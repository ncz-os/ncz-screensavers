#!/bin/bash
# Black Hole hang gate: run presets headless and paced on a real GPU and fail on any GPU hang.
#
#   tools/bh-hang-gate.sh [--binary build/blackhole_gles3] [--device pci-0000_00_02_0]
#                         [--size 876x548] [--seconds 60] [--steps 120] [--quality auto|lite|full]
#                         [--as-user USER] [--min-fps N] [--out DIR] [preset ...]
#   tools/bh-hang-gate.sh --self-test
#
# Each preset renders --seconds of scene time, two frames per scene second from scene time 6 s,
# through the capture path: every frame is drawn at --size with --steps ray steps and read back
# before the next one starts, so nothing is queued and the time per frame is the real draw time.
# (The plain headless loop does not draw the director-flown scenes, so it cannot be used here.)
# --size defaults to 876x548, the fixed SVGA render size of the lite class on a 16:10 panel (800x600
# on 4:3, 922x520 on 16:9). --steps defaults to 120, the live step floor and the cap
# of the lite class (capture-steps below 80 is rejected and the capture silently runs 700). A watcher reads the kernel log twice a second and kills the run on the first line that
# reports a GPU hang, reset, fence or ring timeout; that preset fails, and so does the gate.
# A preset also fails when it draws no frame, when the process dies, or when it is slower than
# --min-fps. With no preset named, every preset under options/presets/blackhole is run.
# --device is a DRI_PRIME value for this process only (the weak GPU of the product, e.g. the
# Intel one); --as-user runs the saver as a user who may open the render node (needs sudo).
# Reading the kernel log needs sudo -n or a readable dmesg; without it the gate refuses to run.
set -u
PATTERN='GPU HANG|context reset due to GPU hang|Resetting .* for preemption time out|Fence expiration time out|amdgpu.*(ring .* timeout|GPU reset|timed out)|nouveau.*(fifo|fault)|NVRM: Xid|\*ERROR\* .*(ring|reset|hang)'
klog(){ sudo -n dmesg 2>/dev/null || dmesg 2>/dev/null || journalctl -k --no-pager 2>/dev/null; }
if [ "${1:-}" = --self-test ]; then
  ok=0
  for l in 'i915 0000:00:02.0: [drm] GPU HANG: ecode 9:1:85d77ffb, in blackhole_gles3 [239473]' \
           'i915 0000:00:02.0: [drm] Resetting rcs0 for preemption time out' \
           'Fence expiration time out i915-0000:00:02.0:blackhole_gles3<227420>:16a!' \
           'amdgpu 0000:03:00.0: [drm] *ERROR* ring gfx_0.0.0 timeout, signaled seq=1, emitted seq=3'; do
    echo "$l" | grep -Eq "$PATTERN" || { echo "pattern misses: $l"; ok=1; }
  done
  for l in 'workqueue: i915_hpd_poll_init_work [i915] hogged CPU for >10000us' 'usb 1-1: new high-speed USB device'; do
    echo "$l" | grep -Eq "$PATTERN" && { echo "pattern wrongly matches: $l"; ok=1; }
  done
  [ $ok = 0 ] && echo "self-test ok"; exit $ok
fi
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN=$ROOT/build/blackhole_gles3; DEV=""; SIZE=876x548; STEPS=120; SECS=60; QUAL=auto; ASUSER=""; MINFPS=0; OUT=$ROOT/bh-hang-gate
while [ $# -gt 0 ]; do case "$1" in
  --binary) BIN=$2; shift 2;; --device) DEV=$2; shift 2;; --size) SIZE=$2; shift 2;; --seconds) SECS=$2; shift 2;; --steps) STEPS=$2; shift 2;;
  --quality) QUAL=$2; shift 2;; --as-user) ASUSER=$2; shift 2;; --min-fps) MINFPS=$2; shift 2;; --out) OUT=$2; shift 2;;
  --) shift; break;; -*) echo "unknown option $1" >&2; exit 2;; *) break;; esac; done
PRESETS=("$@")
[ ${#PRESETS[@]} -eq 0 ] && for f in "$ROOT"/assets/screensaver-chooser/options/presets/blackhole/*.conf; do PRESETS+=("$(basename "$f" .conf)"); done
klog >/dev/null || { echo "cannot read the kernel log (need sudo -n or a readable dmesg)" >&2; exit 2; }
mkdir -p "$OUT" || exit 2
[ -n "$ASUSER" ] && chmod 777 "$OUT"
RUNDIR=${XDG_RUNTIME_DIR:-$OUT}; [ -n "$ASUSER" ] && RUNDIR=/run/user/$(id -u "$ASUSER")
fail=0
for preset in "${PRESETS[@]}"; do
  L=$OUT/$preset.log; P=$OUT/$preset.pid; rm -f "$P"; base=$(klog | wc -l)
  envs="EGL_PLATFORM=surfaceless NCZ_HARNESS_HEADLESS=$SIZE NCZ_BLACKHOLE_PERF_LOG=1 NCZ_BLACKHOLE_QUALITY=$QUAL NCZ_BLACKHOLE_CONFIG=$OUT/absent.conf XDG_RUNTIME_DIR=$RUNDIR"
  FRAMES=$((SECS*2)); rm -f "$OUT/$preset"-*.png
  [ -n "$DEV" ] && envs="$envs DRI_PRIME=$DEV"
  cmd="echo \$\$ > $P; cd $ROOT && exec env $envs $BIN --telemetry=false --seed=12345 --preset=$preset --capture=$OUT/$preset-%d.png --capture-frames=$FRAMES --capture-fps=2 --capture-at=6 --capture-size=$SIZE --capture-supersample=1 --capture-steps=$STEPS"
  if [ -n "$ASUSER" ]; then touch "$P"; chmod 666 "$P"; sudo -n runuser -u "$ASUSER" -- sh -c "$cmd" >"$L" 2>&1 &
  else sh -c "$cmd" >"$L" 2>&1 & fi
  sp=$!; why=""; t=0
  for w in $(seq 1 25); do [ -s "$P" ] && break; sleep .2; done
  pid=$(cat "$P" 2>/dev/null)
  K(){ if [ -n "$ASUSER" ]; then sudo -n kill "$@" 2>/dev/null; else kill "$@" 2>/dev/null; fi; }
  while [ $t -lt $((SECS*6)) ]; do
    sleep .5; t=$((t+1))
    bad=$(klog | tail -n +$((base+1)) | grep -E "$PATTERN" | head -2)
    [ -n "$bad" ] && { why="kernel: $bad"; break; }
    K -0 "$pid" || break                              # finished its frames
  done
  K -TERM "$pid"; sleep 1; K -KILL "$pid"; wait $sp 2>/dev/null
  bad=$(klog | tail -n +$((base+1)) | grep -E "$PATTERN" | head -2); [ -z "$why" ] && [ -n "$bad" ] && why="kernel: $bad"
  n=$(grep -c "render_read_ms=" "$L")
  line="no frames"
  if [ "$n" -ge 8 ]; then
    line=$(grep -o "render_read_ms=[0-9.]*" "$L" | cut -d= -f2 | tail -n +$((n/5+1)) | sort -n | awk '{a[NR]=$1; s+=$1} END{ i=int(NR*0.95); if(i<1)i=1; printf "p50=%.1f p95=%.1f max=%.0f ms fps=%.1f", a[int(NR/2)+1], a[i], a[NR], 1000*NR/s }')
    line="frames=$n/$FRAMES $line"
  fi
  [ -z "$why" ] && [ "$n" -lt "$FRAMES" ] && [ "$n" -ge 8 ] && why="stopped early"
  ls "$OUT/$preset"-*.png 2>/dev/null | grep -v -e "-$((FRAMES/4)).png" -e "-$((FRAMES/2)).png" -e "-$((FRAMES-2)).png" | xargs -r rm -f
  q=$(grep -m1 -o "quality=\(lite\|full\)" "$L")
  top=$(grep -o "steps effective=[0-9]*" "$L" | cut -d= -f2 | sort -n | tail -1)
  [ -z "$why" ] && [ -n "$top" ] && [ "$top" != "$STEPS" ] && why="ran $top steps, not the $STEPS asked for"
  fps=$(echo "$line" | sed -n 's/.*fps=\([0-9.]*\).*/\1/p')
  [ -z "$why" ] && [ "$line" = "no frames" ] && why="no frames"
  [ -z "$why" ] && [ -n "$fps" ] && awk -v f="$fps" -v m="$MINFPS" 'BEGIN{exit !(f<m)}' && why="below $MINFPS fps"
  if [ -n "$why" ]; then echo "FAIL $preset [$q] $line :: $why"; fail=1; else echo "PASS $preset [$q] $line"; fi
done
exit $fail
