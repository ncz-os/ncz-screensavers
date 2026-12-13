#!/bin/bash
# usage: ports/macos/saver/relay-leak-test.sh <dist-dir> [work-dir]
# Helper lifetime tests in the sandboxed harness with the HOST KEPT ALIVE
# between sessions (the leak on the real host came from a host process that
# survived its sessions). Nothing is put on the display except small ordinary
# windows. <dist-dir> holds "NCZ Black Hole.saver" and, in harness/, the built
# SaverHarnessSandbox.app (build with harness/build-harness.sh <dist>/harness).
#   T1  3 consecutive sessions, 2 views: helpers == views (<= displays) while a
#       session runs; 0 helpers and no shm files 5 s after the last stop
#   T2  SIGTERM to one helper while visible: exactly one restart; none after stop
#   T4  heartbeat stops (view alive but not visible): the helper exits by itself
#       within about 4 s with status 75 and removes its shm file
#   T5  3 views over 2 screens (two on one screen): ONE helper in total (sized to
#       the primary screen), every view shows frames (mirror) with non-black mean
#       luminance, the compile screen is up right after start
#   T6  the order the real system host uses: views created with no window, windows at
#       level -2147483625, startAnimation before / after the view is in its window,
#       and never at all (self-start after 3 s): every view shows frames, 1 helper
#   T3  host forgets stopAnimation (windows ordered out, views kept): helpers
#       gone within 5 s without any stop call, host still alive
set -u
dist="${1:?dist dir}"; work="${2:-$dist/leak-test}"; mkdir -p "$work"
saver="$dist/NCZ Black Hole.saver"
hbin="$dist/harness/SaverHarnessSandbox.app/Contents/MacOS/SaverHarness"
[ -d "$saver" ] && [ -x "$hbin" ] || { echo "need $saver and $hbin" >&2; exit 2; }
ctmp="$HOME/Library/Containers/com.ncz-os.blackhole.saver-harness-sandbox/Data/tmp"
fail=0
helpers() { ps -axo pid=,ppid=,comm= | awk -v h="$1" '$2==h && /NCZ-BlackHole/ {n++} END{print n+0}'; }
shmfiles() { ls "$ctmp" 2>/dev/null | grep -c '^ncz-bh-relay-.*\.shm$'; }
check() { # name cond-result detail
    if [ "$2" = 1 ]; then echo "PASS  $1  $3"; else echo "FAIL  $1  $3"; fail=1; fi
}
run() { # name args... ; sets H (harness pid) and log
    name="$1"; shift
    "$hbin" --saver "$saver" --size 640x360 "$@" > "$work/$name.log" 2>&1 &
    H=$!
}
t0="$(date '+%Y-%m-%d %H:%M:%S')"

# T1
run t1 --views 2 --cycles 3 --seconds 10 --linger 8
maxh=0; seen_after=-1; last_stop=0; peak_during=0
while kill -0 "$H" 2>/dev/null; do
    n=$(helpers "$H"); [ "$n" -gt "$maxh" ] && maxh=$n
    if grep -q "cycle=2 view=1 after-stop" "$work/t1.log" 2>/dev/null; then
        [ "$last_stop" = 0 ] && last_stop=$(date +%s)
        if [ $(( $(date +%s) - last_stop )) -ge 5 ] && [ "$seen_after" = -1 ]; then seen_after=$(helpers "$H"); shm_after=$(shmfiles); fi
    fi
    sleep 1
done
check "T1 helpers while running <= displays(2) and > 0" $([ "$maxh" -ge 1 ] && [ "$maxh" -le 2 ] && echo 1 || echo 0) "max helpers seen=$maxh"
check "T1 0 helpers 5 s after the final stop (host alive)" $([ "$seen_after" = 0 ] && echo 1 || echo 0) "helpers=$seen_after"
check "T1 shm files gone" $([ "${shm_after:-9}" = 0 ] && echo 1 || echo 0) "files=${shm_after:-?}"
check "T1 every cycle left no helper behind" $([ "$(grep -c 'after-stop .*engine_pid=0' "$work/t1.log")" = 6 ] && echo 1 || echo 0) "after-stop lines with engine_pid=0: $(grep -c 'after-stop .*engine_pid=0' "$work/t1.log")/6"

# T2
run t2 --views 2 --seconds 20 --term-helper --linger 6
while kill -0 "$H" 2>/dev/null; do sleep 1; done
r=$(sed -n 's/.*after-term .*restarts=\([0-9]*\).*/\1/p' "$work/t2.log" | head -1)
check "T2 SIGTERM to a visible helper restarts exactly one" $([ "$r" = 1 ] && echo 1 || echo 0) "restarts after term=${r:-?}"
check "T2 no respawn after stop" $([ "$(grep -c 'after-stop .*engine_pid=0' "$work/t2.log")" = 2 ] && echo 1 || echo 0) "$(grep 'after-stop' "$work/t2.log" | sed 's/.*after-stop//' | tr '\n' ';')"

# T3
run t3 --views 2 --seconds 10 --no-stop --linger 9
got=-1; out_at=0
while kill -0 "$H" 2>/dev/null; do
    if grep -q "windows ordered out, views NOT stopped" "$work/t3.log" 2>/dev/null; then
        [ "$out_at" = 0 ] && out_at=$(date +%s)
        if [ $(( $(date +%s) - out_at )) -ge 5 ] && [ "$got" = -1 ]; then got=$(helpers "$H"); gshm=$(shmfiles); alive=1; fi
    fi
    sleep 1
done
check "T3 views never stopped: helpers gone within 5 s of the windows leaving the screen" $([ "$got" = 0 ] && echo 1 || echo 0) "helpers=$got"
check "T3 shm files gone" $([ "${gshm:-9}" = 0 ] && echo 1 || echo 0) "files=${gshm:-?}"
sleep 1
check "T3 no helper process of this test remains after the host exits" $([ "$(ps -axo comm= | grep -c "$saver")" = 0 ] && echo 1 || echo 0) ""

# T5
run t5 --views 3 --seconds 14 --linger 4
maxh5=0
while kill -0 "$H" 2>/dev/null; do n=$(helpers "$H"); [ "$n" -gt "$maxh5" ] && maxh5=$n; sleep 1; done
check "T5 exactly one scene helper for 3 views" $([ "$maxh5" = 1 ] && echo 1 || echo 0) "max helpers=$maxh5"
ok=1; detail=""
for v in 0 1 2; do
    line=$(grep "cycle=0 view=$v stats" "$work/t5.log")
    shown=$(echo "$line" | sed -n 's/.*view_shown=\([0-9]*\).*/\1/p'); luma=$(echo "$line" | sed -n 's/.*luma=\([-0-9.]*\).*/\1/p')
    role=$(echo "$line" | sed -n 's/.*role=\([0-9]\).*/\1/p')
    good=$(awk -v s="${shown:-0}" -v l="${luma:--1}" 'BEGIN{print (s>100 && l>0.3)?1:0}')
    [ "$good" = 1 ] || ok=0
    detail="$detail v$v:role=$role,shown=$shown,luma=$luma"
done
check "T5 every view shows frames, non-black (shown>100, luma>0.3)" $ok "$detail"
early=$(grep -c "view=[0-2] early .*veil=1" "$work/t5.log")
check "T5 compile screen up on every view right after start" $([ "$early" = 3 ] && echo 1 || echo 0) "views with veil=1 at 0.4 s: $early/3"
check "T5 no shm files left" $([ "$(shmfiles)" = 0 ] && echo 1 || echo 0) ""

# T6
for mode in start-first window-first never-start; do
    for nm in "" "nomain"; do
        tag="t6-$mode${nm:+-nomain}"
        if [ -n "$nm" ]; then export NCZ_RELAY_TEST_NO_MAINSCREEN=1; else unset NCZ_RELAY_TEST_NO_MAINSCREEN; fi
        run "$tag" --views 3 --seconds 12 --host-order "$mode" --linger 1
        mh=0
        while kill -0 "$H" 2>/dev/null; do n=$(helpers "$H"); [ "$n" -gt "$mh" ] && mh=$n; sleep 1; done
        ok=1; detail=""
        for v in 0 1 2; do
            line=$(grep "cycle=0 view=$v stats" "$work/$tag.log")
            shown=$(echo "$line" | sed -n 's/.*view_shown=\([0-9]*\).*/\1/p'); luma=$(echo "$line" | sed -n 's/.*luma=\([-0-9.]*\).*/\1/p')
            good=$(awk -v s="${shown:-0}" -v l="${luma:--1}" 'BEGIN{print (s>50 && l>0.5)?1:0}'); [ "$good" = 1 ] || ok=0
            detail="$detail v$v:shown=$shown,luma=$luma"
        done
        check "T6 $mode${nm:+ (mainScreen nil)}: 1 helper, every view shows frames" $([ "$mh" = 1 ] && [ "$ok" = 1 ] && echo 1 || echo 0) "helpers=$mh$detail"
    done
done
unset NCZ_RELAY_TEST_NO_MAINSCREEN

# T4 (engine only, no host): needs relay-probe next to the dist dir (cc -O2 -o <dist>/relay-probe ports/macos/saver/relay-probe.c)
eng="$saver/Contents/Resources/NCZ Black Hole.app/Contents/MacOS/NCZ-BlackHole"; probe="$dist/relay-probe"
if [ -x "$probe" ]; then
    shm="$work/t4.shm"; rm -f "$shm"
    "$eng" --saver-relay="$shm" --relay-size=640x360 --watch-parent > "$work/t4.log" 2>&1 &
    E=$!
    "$probe" "$shm" --seconds 6 --heartbeat-for 5 > "$work/t4-probe.log" 2>&1
    t_hb_end=$(date +%s); gone=-1
    for i in 1 2 3 4 5 6 7 8; do kill -0 "$E" 2>/dev/null || { gone=$(( $(date +%s) - t_hb_end )); break; }; sleep 1; done
    wait "$E"; rc=$?
    check "T4 heartbeat stale: helper exits itself (status 75)" $([ "$rc" = 75 ] && echo 1 || echo 0) "exit status=$rc, ${gone}s after the probe stopped, log: $(grep -c 'heartbeat stale exit' "$work/t4.log") stale-exit line"
    check "T4 shm file removed by the helper" $([ ! -e "$shm" ] && echo 1 || echo 0) ""
else
    echo "SKIP  T4 (no $probe)"
fi

sleep 2
/usr/bin/log show --start "$t0" --style compact --predicate 'subsystem == "com.ncz-os.blackhole.saver" AND category == "relay"' 2>/dev/null | sed 's/^[^ ]* [^ ]* //' | grep -E "helper count|not visible|end session|exited status|engine not running|not starting|stopAnimation" | cut -c1-200 > "$work/relay-log.txt"
echo "relay log lines kept in $work/relay-log.txt: $(wc -l < "$work/relay-log.txt")"
exit $fail
