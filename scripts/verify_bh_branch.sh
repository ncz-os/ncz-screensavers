#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# scripts/verify_bh_branch.sh — repeatable verification for one bh/* branch.
#
# Answers one question for one branch: does merging it into the release base
# introduce test failures that the base does not already have?  It never merges
# anything for real, never pushes and never touches an existing checkout.
#
# What it does, per invocation:
#   1. refuses a work directory on tmpfs/ramfs (mouse bites the disk instead),
#   2. clones fresh into the work directory and cuts a SCRATCH branch from the
#      release base, merges the bh branch into it there,
#   3. `meson setup` + `meson compile`, then runs `meson test` RUNS times,
#      keeping every run's JSON testlog,
#   4. does the same RUNS times on the release base alone,
#   5. hands both sides to scripts/bh_verify.py, which writes the verdict:
#      {branch, base, runs, flaky, regressions, fixed, exit, ...}.
#
# Usage (on the build host, from a checkout of this repo):
#   scripts/verify_bh_branch.sh bh/corona-rebased-20261030
#   scripts/verify_bh_branch.sh bh/look2-rebased-20261030 --work ~/bh-verify/look2
#
# Options:
#   --repo URL|PATH   repository to clone (default: this checkout's origin)
#   --work DIR        work directory (default: $HOME/bh-verify/<branch>)
#   --base REF        release base (default: origin/release/0.8.19-20261029)
#   --runs N          runs per side (default: 4)
#   --json PATH       where to write the verdict (default: <work>/verdict.json)
#   --expect-baseline-failures N   known baseline failure count (default: 14)
#   --merge-only      stop after the scratch merge and report whether the branch
#                     lands cleanly, without building (for hosts with no EGL or
#                     no wayland-client, where a build is impossible)
#   --keep            leave the scratch clone and builds in place (default: keep
#                     the logs and verdict, remove the build trees only if --clean)
#   --clean           remove the whole work directory after the verdict
#
# Exit: 0 mergeable (--merge-only: the merge is clean), 1 not mergeable (or a
# conflicted merge), 2 harness error.

set -euo pipefail

SCRIPT_DIR=$(
    unset CDPATH
    cd -- "$(dirname -- "$0")" && pwd -P
)
REPO_ROOT=$(
    unset CDPATH
    cd -- "$SCRIPT_DIR/.." && pwd -P
)

BRANCH=""
REPO=""
WORK=""
BASE="origin/release/0.8.19-20261029"
RUNS=4
JSON=""
EXPECT_BASELINE=14
CLEAN=0
MERGE_ONLY=0

usage() {
    sed -n '3,38p' "$0" | sed 's/^# \{0,1\}//'
}

die() { echo "verify_bh_branch: $*" >&2; exit 2; }

while [ $# -gt 0 ]; do
    case "$1" in
        --repo) REPO=${2:?--repo needs a value}; shift 2 ;;
        --work) WORK=${2:?--work needs a value}; shift 2 ;;
        --base) BASE=${2:?--base needs a value}; shift 2 ;;
        --runs) RUNS=${2:?--runs needs a value}; shift 2 ;;
        --json) JSON=${2:?--json needs a value}; shift 2 ;;
        --expect-baseline-failures) EXPECT_BASELINE=${2:?needs a value}; shift 2 ;;
        --merge-only) MERGE_ONLY=1; shift ;;
        --keep) shift ;;
        --clean) CLEAN=1; shift ;;
        -h|--help) usage; exit 0 ;;
        -*) die "unknown option: $1 (try --help)" ;;
        *)
            if [ -n "$BRANCH" ]; then die "name exactly one branch (got '$BRANCH' and '$1')"; fi
            BRANCH=$1; shift ;;
    esac
done

[ -n "$BRANCH" ] || { usage >&2; exit 2; }
case "$RUNS" in ''|*[!0-9]*) die "--runs must be a positive integer, got '$RUNS'" ;; esac
[ "$RUNS" -ge 2 ] || die "--runs must be at least 2 for flakiness to mean anything"

if [ -z "$REPO" ]; then
    REPO=$(git -C "$REPO_ROOT" remote get-url origin 2>/dev/null) || die "no --repo and this checkout has no origin"
fi

SLUG=$(printf '%s' "$BRANCH" | tr '/ ' '__')
if [ -z "$WORK" ]; then
    WORK="${BH_VERIFY_WORK:-$HOME/bh-verify}/$SLUG"
fi
if [ -z "$JSON" ]; then
    JSON="$WORK/verdict.json"
fi
case "$JSON" in
    /*) ;;
    *) JSON="$PWD/$JSON" ;;
esac

# The build must happen on disk: a tmpfs work tree OOMs the host mid-compile and
# silently truncates the logs we are about to reason about.
fs_type() {
    if stat -f -c %T "$1" >/dev/null 2>&1; then
        stat -f -c %T "$1"
    else
        stat -f %T "$1"
    fi
}

# Validate the branch before creating anything: a typo must not leave a work
# directory (or a clone) behind.
if ! GIT_SSH_COMMAND=${GIT_SSH_COMMAND:-ssh} git ls-remote --exit-code "$REPO" "refs/heads/$BRANCH" >/dev/null 2>&1; then
    die "branch '$BRANCH' is not on the remote ($REPO)"
fi

mkdir -p "$WORK"
WORK_REAL=$(
    unset CDPATH
    cd -- "$WORK" && pwd -P
)
# fs_type prints a filesystem type on GNU stat and something unhelpful on BSD
# stat; anything that is not a plain type name is reported as unknown.
FS=$(fs_type "$WORK_REAL" 2>/dev/null || true)
case "$FS" in
    tmpfs|ramfs) die "work directory $WORK_REAL is on $FS; point --work at real disk" ;;
    ''|*/*|*[[:space:]]*) FS=unknown ;;
esac

HEADROOM_KB=$(df -Pk "$WORK_REAL" | awk 'NR==2 {print $4}')
if [ "${HEADROOM_KB:-0}" -lt 4194304 ]; then
    echo "verify_bh_branch: WARNING under 4 GiB free on $WORK_REAL (${HEADROOM_KB}KB)" >&2
fi

echo "verify_bh_branch: branch=$BRANCH base=$BASE runs=$RUNS work=$WORK_REAL fs=$FS"

CLONE="$WORK_REAL/src"
rm -rf "$CLONE" "$WORK_REAL/merged" "$WORK_REAL/baseline" "$WORK_REAL/build-merged" "$WORK_REAL/build-baseline"
mkdir -p "$WORK_REAL/merged" "$WORK_REAL/baseline"

git clone --quiet --no-checkout "$REPO" "$CLONE" || die "clone failed"
cd "$CLONE"
git config user.name  "bh-verify" >/dev/null
git config user.email "bh-verify@localhost" >/dev/null

verdict_on_failure() {
    # Emit a verdict document for a condition that is not a test result, so the
    # caller always gets machine-readable output on every path.
    local reason=$1 code=$2
    mkdir -p "$(dirname "$JSON")"
    cat > "$JSON" <<EOF
{
  "branch": "$BRANCH",
  "base": "$BASE",
  "runs": 0,
  "flaky": [],
  "regressions": [],
  "fixed": [],
  "exit": $code,
  "verdict": "$reason"
}
EOF
    echo "verify_bh_branch: $reason (see $JSON)" >&2
    exit "$code"
}

SCRATCH="bh-verify/$SLUG"
git checkout --quiet -B "$SCRATCH" "$BASE" || verdict_on_failure "base_missing" 2
# The clone is --no-checkout, so a branch arrives only as a remote-tracking ref;
# merge that (merging a bare branch name fails with 'not something we can
# merge', which is not a conflict and must not be reported as one).
MERGE_REF=$BRANCH
case "$MERGE_REF" in
    origin/*) ;;
    *) MERGE_REF="origin/$BRANCH" ;;
esac
if ! git rev-parse --verify --quiet "$MERGE_REF^{commit}" >/dev/null; then
    verdict_on_failure "branch_not_fetched" 2
fi
# Both streams: git prints conflict detection and conflicted paths on stdout,
# and this log is the evidence a merge_conflict verdict is checked against.
if ! git merge --no-ff --quiet -m "bh-verify: scratch merge of $BRANCH into $BASE" "$MERGE_REF" >"$WORK_REAL/merge.log" 2>&1; then
    git merge --abort 2>/dev/null || true
    cp "$WORK_REAL/merge.log" "$WORK_REAL/merge-conflict.log" 2>/dev/null || true
    if grep -qi 'not something we can merge' "$WORK_REAL/merge.log"; then
        verdict_on_failure "branch_not_fetched" 2
    fi
    verdict_on_failure "merge_conflict" 1
fi
MERGED_SHA=$(git rev-parse --short HEAD)

if [ "$MERGE_ONLY" -eq 1 ]; then
    # No build: report the merge and stop. A branch that does not merge cannot
    # be rescued by any test result, and this host cannot build the tree.
    mkdir -p "$(dirname "$JSON")"
    cat > "$JSON" <<EOF
{
  "branch": "$BRANCH",
  "base": "$BASE",
  "merged_sha": "$MERGED_SHA",
  "merge": "clean",
  "runs": 0,
  "flaky": [],
  "regressions": [],
  "fixed": [],
  "exit": 0,
  "verdict": "merge_ok_unbuilt"
}
EOF
    echo "verify_bh_branch: merge clean ($MERGED_SHA); build skipped by --merge-only (see $JSON)"
    if [ "$CLEAN" -eq 1 ]; then
        cd /
        case "$WORK_REAL" in
            ""|"/"|"$HOME"|"$HOME/"|"/home"|"/home/"|"/mnt"|"/mnt/")
                echo "verify_bh_branch: refusing to rm -rf '$WORK_REAL'" >&2 ;;
            *) rm -rf "$WORK_REAL" ;;
        esac
    fi
    exit 0
fi

run_side() {
    local side=$1 bdir=$2
    mkdir -p "$bdir"
    meson setup --wipe "$bdir" > "$WORK_REAL/$side-setup.log" 2>&1 \
        || { echo "verify_bh_branch: meson setup failed for $side" >&2; tail -20 "$WORK_REAL/$side-setup.log" >&2; return 2; }
    meson compile -C "$bdir" > "$WORK_REAL/$side-compile.log" 2>&1 \
        || { echo "verify_bh_branch: meson compile failed for $side" >&2; tail -20 "$WORK_REAL/$side-compile.log" >&2; return 2; }
    local i
    for i in $(seq 1 "$RUNS"); do
        # A failing test is data, not an error: keep going and record the run.
        meson test -C "$bdir" --no-rebuild --print-errorlogs --logbase "run$i" \
            > "$WORK_REAL/$side/run$i.log" 2>&1 || true
        if [ -f "$bdir/meson-logs/run$i.json" ]; then
            cp "$bdir/meson-logs/run$i.json" "$WORK_REAL/$side/run$i.json"
        fi
        echo "verify_bh_branch: $side run $i/$RUNS recorded"
    done
    return 0
}

run_side merged "$WORK_REAL/build-merged" || verdict_on_failure "build_failed" 2

git checkout --quiet -B "bh-verify-baseline-$SLUG" "$BASE" || verdict_on_failure "base_missing" 2
BASELINE_SHA=$(git rev-parse --short HEAD)
run_side baseline "$WORK_REAL/build-baseline" || verdict_on_failure "build_failed" 2

set +e
python3 "$SCRIPT_DIR/bh_verify.py" compare \
    --merged-dir "$WORK_REAL/merged" \
    --baseline-dir "$WORK_REAL/baseline" \
    --branch "$BRANCH" \
    --base "$BASE" \
    --runs "$RUNS" \
    --json "$JSON" \
    --expect-baseline-failures "$EXPECT_BASELINE"
RC=$?
set -e

echo "verify_bh_branch: merged=$MERGED_SHA baseline=$BASELINE_SHA rc=$RC"
if [ "$RC" -eq 2 ]; then
    verdict_on_failure "harness_error" 2
fi

if [ "$CLEAN" -eq 1 ]; then
    cd /
    case "$WORK_REAL" in
        ""|"/"|"$HOME"|"$HOME/"|"/home"|"/home/"|"/mnt"|"/mnt/")
            echo "verify_bh_branch: refusing to rm -rf '$WORK_REAL'" >&2 ;;
            *) rm -rf "$WORK_REAL" ;;
    esac
fi
exit "$RC"
