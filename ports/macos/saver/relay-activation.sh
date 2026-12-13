#!/bin/bash
# usage: ports/macos/saver/relay-activation.sh <dist-dir> [evidence-dir] [seconds] [--dry-run]
# One real screen saver activation of the frame relay saver, 15 seconds by
# default. THIS TAKES OVER EVERY DISPLAY for that time: run it only when the
# person at the Mac expects it. <dist-dir> holds "NCZ Black Hole.saver" (from
# ports/macos/package.sh). It builds the SaverHarness (only used for its window
# scan) next to it if needed, runs harness/activation-test.sh, then adds the
# relay specific lines to <evidence-dir>/summary.txt:
#   - relay frame rate and frames shown, per view, from the saver's own log
#   - helper engines started, their relay size, first frame time
#   - which processes hold a display sleep assertion (the helpers must not)
#   - window levels (the helpers' windows are hidden; the saver picture is
#     the loginwindow window, and it must now carry the black hole)
# --dry-run changes nothing on screen.
# What proves success on the real host: "first frame" and "fps=" lines for each
# display, no "engine start failed", helper windows absent or hidden, and a
# screenshot (NCZ_SCREENSHOT=1, needs screen recording permission for the
# terminal) or the operator's own eyes showing the picture instead of black.
set -u
dist="${1:?dist dir with NCZ Black Hole.saver}"; ev="${2:-$HOME/Projects/bh-relay-evidence-$(date +%Y%m%d-%H%M%S)}"; secs="${3:-15}"
for a in "$@"; do [ "$a" = "--dry-run" ] && dry="--dry-run"; done
here="$(cd "$(dirname "$0")" && pwd)"
case "$secs" in ''|*[!0-9]*) secs=15;; esac
saver="$dist/NCZ Black Hole.saver"
[ -d "$saver" ] || { echo "no saver in $dist" >&2; exit 2; }
hbuild="$dist/harness"
[ -x "$hbuild/SaverHarness.app/Contents/MacOS/SaverHarness" ] || "$here/harness/build-harness.sh" "$hbuild" >/dev/null || exit 2
mkdir -p "$ev" || exit 2
"$here/harness/activation-test.sh" "$saver" "$hbuild/SaverHarness.app/Contents/MacOS/SaverHarness" "$ev" "$secs" ${dry:-}
{
    echo "--- relay saver specifics ---"
    echo "relay log lines (subsystem relay):"
    grep ':relay\]' "$ev/log.txt" 2>/dev/null | grep -E "init view|didstart|engine started|first frame|frames=|engine not running|engine start failed|stopAnimation" | sed 's/^[^ ]* [^ ]* //' | cut -c1-240 | tail -40
    echo "first frames seen: $(grep -c 'first frame' "$ev/log.txt" 2>/dev/null)  engine start failures: $(grep -c 'engine start failed' "$ev/log.txt" 2>/dev/null)"
    echo "processes holding a display sleep assertion:"
    grep -h PreventUserIdleDisplaySleep "$ev/assertions.txt" 2>/dev/null | sort | uniq -c | head
    echo "helper window rows (layer onscreen size): they must be hidden or absent"
    grep 'owner=NCZ' "$ev/windows.txt" 2>/dev/null | sed -n 's/.*owner=\(.*\) pid=[0-9]* layer=\(-*[0-9]*\) onscreen=\([01]\).*bounds=\([0-9]*x[0-9]*\).*/  \1 layer=\2 onscreen=\3 \4/p' | sort | uniq -c
} | tee -a "$ev/summary.txt"
