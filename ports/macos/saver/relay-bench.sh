#!/bin/bash
# usage: ports/macos/saver/relay-bench.sh <engine binary> <relay-probe binary> <work dir> [scenes] [sizes] [fps]
# Runs the engine with --saver-relay for each scene and size and prints one
# line each: published fps, frame age, reader copy cost, engine CPU share and
# memory. Nothing is shown on screen (the engine window is hidden).
set -u
eng="$1"; probe="$2"; work="$3"
scenes="${4:-single binary merger galaxy-zoom three-body quasar tidal-disruption}"
sizes="${5:-1920x1080 3840x2160}"
fps="${6:-60}"
mkdir -p "$work"
cpu_s() { ps -p "$1" -o cputime= | awk -F'[:.]' '{ if (NF==3) print $1*60+$2+$3/100; else print $1*3600+$2*60+$3+$4/100 }'; }
printf '%-18s %-10s %7s %9s %9s %8s %6s\n' scene size fps age_ms_mean copy_ms cpu% rss_MB
for size in $sizes; do
  for scene in $scenes; do
    shm="$work/relay-$$.shm"; rm -f "$shm"
    "$eng" --saver-relay="$shm" --relay-size="$size" --relay-fps="$fps" --scene="$scene" > "$work/engine-$scene-$size.log" 2>&1 &
    pid=$!
    sleep "${WARM:-14}"
    c0=$(cpu_s "$pid"); t0=$(date +%s)
    out="$("$probe" "$shm" --seconds "${SECS:-10}" --copy-bench --ppm "$work/frame-$scene-$size.ppm" --ppm-after 100 2>&1)"
    c1=$(cpu_s "$pid"); t1=$(date +%s)
    rss=$(ps -p "$pid" -o rss= | awk '{printf "%.0f", $1/1024}')
    kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null
    rm -f "$shm"
    fpsv=$(echo "$out" | sed -n 's/.* = \([0-9.]*\) fps.*/\1/p')
    age=$(echo "$out" | sed -n 's/.*frame age mean=\([0-9.]*\) ms.*/\1/p')
    cp=$(echo "$out" | sed -n 's/.*mean \([0-9.]*\) ms$/\1/p')
    cpu=$(awk -v a="$c0" -v b="$c1" -v t=$((t1 - t0)) 'BEGIN{ if (t>0) printf "%.0f", (b-a)/t*100 }')
    printf '%-18s %-10s %7s %9s %9s %8s %6s\n' "$scene" "$size" "${fpsv:-?}" "${age:-?}" "${cp:-?}" "$cpu" "$rss"
  done
done
