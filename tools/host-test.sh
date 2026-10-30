#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# host-test.sh - drive the ncz-screensavers test agent on the NCZ-OS test hosts.
#
# Ships tools/host-test-agent.py (plus helpers and the package) to each host,
# runs it inside the user's real Wayland session, and pulls results.json,
# screenshots and logs back.  See docs/LAUNCHER-DESIGN.md.
#
# Hosts come from the file named by NCZ_TEST_HOSTS_FILE (one "ALIAS USER ADDRESS ARCH" line
# per host; see tools/ncz-test-hosts.sh and TOOLS.md); the script stops with an error when it
# is unset.  Authentication is by ssh key (or agent) only: the default transport is
# `ssh -o BatchMode=yes`, so a missing key fails instead of prompting or falling back to a
# password.  NCZ_SSH_OPTS overrides the ssh options.  Host keys are recorded on first use
# (accept-new): after a reinstall, verify the fingerprint once and update known_hosts.
# HOST_TEST_SSH, a command prefix invoked as
#   $HOST_TEST_SSH <alias> <remote command...>
# still replaces the whole transport.  The agent's sudo secret is never stored: it is taken
# from HT_SUDO_PW in the environment, or typed at a hidden prompt when HT_SUDO_PROMPT=1, and
# is forwarded to the agent through stdin only, never on a command line.
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
NCZ_TOOL=host-test
# shellcheck source=tools/ncz-test-hosts.sh
. "$HERE/ncz-test-hosts.sh"

hosts=()
deb_amd64=""
deb_arm64=""
seconds=8
hack_sel=all
phases="env,install,hacks,launcher,idle,color,chooser"
results=""
no_dpms=0
gpu_offload=
allow_panthor=0
perf_mode=default
perf_seconds=10
perf_scale=default
keep=0
dry=0

usage() {
    sed -n '2,19p' "$0"
    cat <<'EOF'

usage: host-test.sh [--host ALIAS|all]... [--deb PATH]
       [--deb-amd64 PATH] [--deb-arm64 PATH] [--seconds N]
       [--hacks all|smoke|ID,ID] [--phases env,install,hacks,launcher,idle,color,chooser]
       [--results DIR] [--no-dpms] [--gpu-offload off|prime|auto] [--keep-installed] [--dry-run]

ALIAS is a host named in the file $NCZ_TEST_HOSTS_FILE (lines: ALIAS USER ADDRESS ARCH).
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --host) hosts+=("${2:?}"); shift 2 ;;
        --deb) deb_amd64="${2:?}"; deb_arm64="$2"; shift 2 ;;
        --deb-amd64) deb_amd64="${2:?}"; shift 2 ;;
        --deb-arm64) deb_arm64="${2:?}"; shift 2 ;;
        --seconds) seconds="${2:?}"; shift 2 ;;
        --hacks) hack_sel="${2:?}"; shift 2 ;;
        --phases) phases="${2:?}"; shift 2 ;;
        --results) results="${2:?}"; shift 2 ;;
        --no-dpms) no_dpms=1; shift ;;
        --perf-mode) perf_mode="${2:?}"; shift 2 ;;
        --perf-seconds) perf_seconds="${2:?}"; shift 2 ;;
        --perf-scale) perf_scale="${2:?}"; shift 2 ;;
        --allow-panthor) allow_panthor=1; shift ;;
        --gpu-offload) gpu_offload="${2:?}"; shift 2 ;;
        --keep-installed) keep=1; shift ;;
        --dry-run) dry=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) echo "unknown option: $1" >&2; usage >&2; exit 2 ;;
    esac
done
ncz_hosts_load
expanded=()
for h in "${hosts[@]}"; do
    if [ "$h" = all ]; then expanded+=("${NCZ_HOST_ORDER[@]}"); else expanded+=("$h"); fi
done
hosts=("${expanded[@]}")
[ ${#hosts[@]} -gt 0 ] || hosts=("${NCZ_HOST_ORDER[@]}")
[ -n "$results" ] || results="./host-test-results/$(date -u +%Y%m%dT%H%M%SZ)"

rsh() { # rsh <alias> <remote command...>
    local alias="$1"; shift
    if [ -n "${HOST_TEST_SSH:-}" ]; then
        # shellcheck disable=SC2086
        $HOST_TEST_SSH "$alias" "$@"
        return
    fi
    # shellcheck disable=SC2086
    ssh $NCZ_SSH_OPTS "${NCZ_HOST_USER[$alias]}@${NCZ_HOST_ADDR[$alias]}" "$@"
}

hostlock() { # hostlock <alias> <host-lock.sh args...>
    local a="$1"; shift
    local q
    q=$(printf '%q ' "$@")
    rsh "$a" "sh -s -- $q" < "$HERE/host-lock.sh"
}

# Wait (up to 3 minutes) for a quiet machine before starting; HOST_TEST_SKIP_LOAD=1 skips the check.
wait_quiet() {
    local a="$1" i load
    [ "${HOST_TEST_SKIP_LOAD:-0}" = 1 ] && return 0
    for i in $(seq 1 18); do
        load=$(rsh "$a" 'cut -d" " -f1 /proc/loadavg' 2>/dev/null | head -n1)
        awk -v l="${load:-0}" 'BEGIN { exit !(l < 2.0) }' && return 0
        sleep 10
    done
    echo "[$a] load stays at ${load:-?} (needs < 2); not starting (HOST_TEST_SKIP_LOAD=1 to override)" >&2
    return 1
}

remote_cleanup() { # stop anything this harness may have left running on the host
    # The agent runs in its own session; its pid is in agent.pid, so the whole group can be
    # stopped by pid (no name matching, which can hit the cleanup command itself).
    rsh "$1" 'ncz-screensaver stop >/dev/null 2>&1; f="$HOME/ncz-host-test/agent.pid"; if [ -r "$f" ]; then p=$(cat "$f"); kill -TERM -- "-$p" 2>/dev/null; sleep 1; kill -KILL -- "-$p" 2>/dev/null; rm -f "$f"; fi; true' >/dev/null 2>&1
}

run_host() {
    local h="$1" arch deb outdir stage
    if [ -z "${NCZ_HOST_ARCH[$h]:-}" ]; then echo "unknown host $h (not in $NCZ_TEST_HOSTS_FILE)" >&2; return 2; fi
    arch="${NCZ_HOST_ARCH[$h]}"
    deb=""
    [ "$arch" = amd64 ] && deb="$deb_amd64"
    [ "$arch" = arm64 ] && deb="$deb_arm64"
    if [[ ",$phases," == *,install,* ]] && [ -z "$deb" ]; then
        echo "[$h] no .deb for $arch; the install phase will be skipped by the agent"
    fi
    outdir="$results/$h"
    if [ "$dry" = 1 ]; then
        echo "[$h] arch=$arch deb=${deb:-none} phases=$phases hacks=$hack_sel seconds=$seconds results=$outdir"
        return 0
    fi
    mkdir -p "$outdir"
    wait_quiet "$h" || return 1
    if ! hostlock "$h" acquire test "host-test.sh@$(hostname)" "phases=$phases" --expect 90 --wait "${HOST_TEST_LOCK_WAIT:-900}"; then
        echo "[$h] could not take the host lock; not starting" >&2
        return 1
    fi
    local refresher
    (while sleep 300; do hostlock "$h" refresh >/dev/null 2>&1; done) &
    refresher=$!
    trap 'kill $refresher 2>/dev/null; remote_cleanup "$h"; hostlock "$h" release >/dev/null 2>&1; exit 130' INT TERM
    stage="$(mktemp -d)"
    cp "$HERE/host-test-agent.py" "$HERE/host_test_image.py" "$HERE/wl_poke.py" "$HERE/greetd_login.py" "$stage/"
    [ -n "$deb" ] && cp "$deb" "$stage/ncz-screensavers.deb"
    echo "[$h] shipping agent${deb:+ and package}"
    remote_cleanup "$h"
    if ! rsh "$h" 'rm -rf "$HOME/ncz-host-test" && mkdir -p "$HOME/ncz-host-test" && tar -x -C "$HOME/ncz-host-test"' \
        < <(tar -C "$stage" -c .); then
        echo "[$h] FAIL: could not ship files" >&2
        rm -rf "$stage"
        return 1
    fi
    rm -rf "$stage"

    local args="--phases $phases --hacks $hack_sel --seconds $seconds --workdir \$HOME/ncz-host-test/results"
    [ -n "$deb" ] && args="$args --deb \$HOME/ncz-host-test/ncz-screensavers.deb"
    [ "$no_dpms" = 1 ] && args="$args --no-dpms"
    [ -n "$gpu_offload" ] && args="$args --gpu-offload $gpu_offload"
    args="$args --perf-mode $perf_mode --perf-seconds $perf_seconds --perf-scale $perf_scale"
    [ "$allow_panthor" = 1 ] && args="$args --allow-panthor"
    echo "[$h] running agent (phases=$phases)"
    # First stdin line carries the sudo secret (empty line = none).
    local pw="${HT_SUDO_PW:-}"
    if [ -z "$pw" ] && [ "${HT_SUDO_PROMPT:-0}" = 1 ]; then
        read -r -s -p "[$h] sudo password (empty = none): " pw < /dev/tty && echo >&2
    fi
    printf '%s\n' "$pw" | rsh "$h" "IFS= read -r HT_SUDO_PW; export HT_SUDO_PW; cd \$HOME/ncz-host-test && setsid -w sh -c 'echo \$\$ > \$HOME/ncz-host-test/agent.pid; exec timeout -k 30 ${HOST_TEST_TIMEOUT:-5400} python3 host-test-agent.py $args'" \
        > "$outdir/agent.stdout" 2> "$outdir/agent.stderr"
    local rc=$?
    echo "[$h] agent exit=$rc; collecting results"
    kill $refresher 2>/dev/null
    trap - INT TERM
    rsh "$h" 'cd "$HOME/ncz-host-test/results" 2>/dev/null && tar -c .' 2>/dev/null | tar -x -C "$outdir" 2>/dev/null
    remote_cleanup "$h"
    hostlock "$h" release >/dev/null 2>&1
    return "$rc"
}

overall=0
declare -A status
for h in "${hosts[@]}"; do
    run_host "$h"
    rc=$?
    status[$h]=$rc
    [ "$rc" -eq 0 ] || overall=1
done

echo
echo "host        result   detail"
for h in "${hosts[@]}"; do
    detail="-"
    js="$results/$h/results.json"
    if [ -f "$js" ]; then
        detail="$(python3 - "$js" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
s = d.get("summary", {})
print(f"pass={s.get('pass', 0)} fail={s.get('fail', 0)} skip={s.get('skip', 0)}")
PY
)"
    fi
    if [ "${status[$h]}" -eq 0 ]; then r=PASS; else r=FAIL; fi
    printf '%-11s %-8s %s\n' "$h" "$r" "$detail"
done
echo "results: $results"
exit "$overall"
