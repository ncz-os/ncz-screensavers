#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# scripts/bh-verify.sh — black hole wave 2 verification harness.
#
# For each bh/*-rebased-<date> branch the harness answers the question the
# structured approvals never did: does the branch still MERGE onto the release
# line, and does the merged tree pass the project's meson suite four
# consecutive times without regressing against the same four rounds on the
# unmodified release line?
#
# Per branch:
#
#   1. clone this repository into <scratch>/repo and reset it onto the base
#      (release/0.8.19-20261029 by default);
#   2. merge origin/<branch> onto it. A conflict stops that branch: no tests
#      run and the record names the conflicted paths (a half-merged tree would
#      only measure the conflict);
#   3. run `meson setup` + `meson compile` + `meson test` four consecutive
#      times in four separate build dirs inside the clone
#      (<scratch>/repo/.bh-verify-build{1..4}; see git_merge() for why they
#      cannot sit beside the source tree);
#   4. run the same four rounds on the unmodified base (logs in
#      <scratch>/base-runs, build dirs <scratch>/repo/.bh-verify-base{1..4},
#      records appended one round per line to <scratch>/base-runs/rounds.json),
#      once per invocation and reused for every branch (or replayed from an
#      earlier scratch root with --compare-base);
#   5. diff the per-test results and report the merged tree's regressions.
#
# Workers have no GL display. Only the headless meson suite runs. A test the
# suite reports as SKIP (meson/official-TAP "SKIP", exit 77), or whose output
# shows it needed a display ("failed to open display", "cannot open X
# display", "EGL_NOT_INITIALIZED", ...), is classified SKIP-no-display and
# never counts as a regression. A binary the worker cannot dlopen (loader exit
# 127/126) is SKIP-no-loader, and a test that cannot find its vendored asset in
# a relocated build tree is SKIP-no-asset; both never count as regressions.
#
# One JSON line per branch is printed on stdout (and appended to
# <scratch>/results.jsonl so an interrupted run still has a table):
#
#   {"branch":"bh/x","merged":true,"merged_sha":"...","base":"release/...",
#    "head":"...","runs":[0,0,0,0],"compile_rc":[0,0,0,0],
#    "regressions":[],"results":[{"ok":..,"fail":0,"skip":8,...},...],
#    "summary":{...},"skipped_no_display":["..."],
#    "skipped_no_loader":[],"skipped_no_asset":[],"conflicts":[],
#    "verified":true,"scratch":"<dir>","duration_s":123}
#
# The error field is set in two cases: a branch the source repository does
# not have (missing-branch record), and a merged branch whose regression
# comparison could not run -- its rounds file was empty or unreadable when
# the compare step read it (a truncated or interrupted write), or the compare
# itself exited non-zero. In the second case "regressions" holds the
# fallback [] that the shell writes after a failed compare, but it must not
# be read as "no regressions": the comparison never ran, so the branch is
# unverified ("verified":false) and the run exits 1.
#
# Every record carries skipped_no_display, skipped_no_loader and
# skipped_no_asset. A branch the source repository does not have also
# carries "error":"missing branch <name> from <repo>": the missing-branch
# path sets it so a reader of the table knows the merged:false record
# means the branch was not found, not that it failed to merge.
#
# Progress, warnings and errors go to stderr, so
# `scripts/bh-verify.sh > table.jsonl` is machine readable.
#
# Usage:
#   scripts/bh-verify.sh [options] [<branch>...]
#   scripts/bh-verify.sh                  # every bh/*-rebased-* branch
#
# Options:
#   --base REF       base branch to merge onto (default release/0.8.19-20261029)
#   --repo PATH      local repository to clone from (default: this checkout)
#   --remote NAME    remote whose refs hold the branches (default origin)
#   --scratch DIR    scratch root; must live under $HOME (default: this job's
#                    workspace). Refuses any scratch root whose filesystem is
#                    a tmpfs ($TMPDIR, /dev/shm, a tmpfs $HOME, ...).
#   --runs N         consecutive rounds per tree (default 4)
#   --jobs N         parallel ninja jobs (default: nproc)
#   --compare-base DIR
#                    compare against a scratch root recorded by an earlier run
#                    (the base rounds in its base-runs/rounds.json) instead of
#                    measuring the base; the root needs that file, so the
#                    earlier run must have been invoked with --keep
#   --no-base        do not measure the base (no regression classification)
#   --keep           keep the scratch root (clone, build dirs, logs); without
#                    it the scratch root is deleted at the end of the run
#   -h|--help        this text
#
# Exit status: 0 when every requested branch was verified (merged and
# regression-free), 1 when a branch failed to merge, failed a round, or
# regressed, 2 on a usage or environment error.
#
# The script is read-only for the repository it is invoked from: it never
# commits, never merges into a delivered branch, and never pushes.

set -u

# Variables this script assigns are only shell-local unless the script is
# reached through `bash script` with an already-exported environment
# (`set -a` exports every assignment made until `set +a`), so a variable the
# caller exported (HOME, DISPLAY, FAKE_MESON_PLAN, ...) must land in the shell
# environment and not just in the script's own variable namespace. Without
# this the caller's environment disappears at the first assignment;
# `bash script` may leave it unexported, so import it explicitly.
import_environment() {
    local line
    for line in $(env | sed -n 's/^\([A-Za-z_][A-Za-z0-9_]*\)=.*/\1/p'); do
        case $line in
            _|PWD|OLDPWD|SHLVL) continue ;;
        esac
        export "$line"
    done
}
import_environment
unset -f import_environment

SCRIPT_NAME=$(basename "$0")
DEFAULT_BASE=release/0.8.19-20261029
DEFAULT_BRANCH_GLOB='bh/*-rebased-*'

BASE=$DEFAULT_BASE
REPO=''
REMOTE=origin
SCRATCH=''
RUNS=4
JOBS=''
DO_BASE=1
KEEP=0
COMPARE_BASE=''

log() { printf '%s: %s\n' "$SCRIPT_NAME" "$*" >&2; }
die() { log "error: $*"; exit 2; }

usage() {
    awk 'NR > 1 { if ($0 !~ /^#/) exit; print }' "$0" | sed 's/^# \{0,1\}//'
}

while [ $# -gt 0 ]; do
    case $1 in
        --base) BASE=${2:?--base needs a value}; shift 2 ;;
        --repo) REPO=${2:?--repo needs a value}; shift 2 ;;
        --remote) REMOTE=${2:?--remote needs a value}; shift 2 ;;
        --scratch) SCRATCH=${2:?--scratch needs a value}; shift 2 ;;
        --runs) RUNS=${2:?--runs needs a value}; shift 2 ;;
        --jobs) JOBS=${2:?--jobs needs a value}; shift 2 ;;
        --compare-base) COMPARE_BASE=${2:?--compare-base needs a value}; shift 2 ;;
        --no-base) DO_BASE=0; shift ;;
        --keep) KEEP=1; shift ;;
        -h|--help) usage; exit 0 ;;
        --) shift; break ;;
        -*) die "unknown option: $1 (see --help)" ;;
        *) break ;;
    esac
done

case $RUNS in
    ''|*[!0-9]*) die "--runs must be a positive integer, got '$RUNS'" ;;
esac
if [ "$RUNS" -lt 1 ]; then
    die "--runs must be >= 1"
fi
if [ -n "$COMPARE_BASE" ]; then
    if [ "$DO_BASE" -eq 1 ]; then
        die "--compare-base and the base rounds are mutually exclusive"
    fi
    DO_BASE=2
fi

HERE=$(cd -- "$(dirname -- "$0")" && pwd)
REPO_ROOT=$(cd -- "$HERE/.." && pwd)
if [ -z "$REPO" ]; then
    REPO=$REPO_ROOT
fi

command -v git >/dev/null 2>&1 || die "git not found"
command -v meson >/dev/null 2>&1 || die "meson not found"
command -v python3 >/dev/null 2>&1 || die "python3 not found"

if [ -z "$JOBS" ]; then
    JOBS=$(nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || echo 1)
fi

HOME_REAL=$(cd -- "$HOME" && pwd)
if [ -z "$SCRATCH" ]; then
    SCRATCH=$REPO_ROOT/scratch
fi
# filesystem_type <path>: the filesystem type holding <path>, or empty when it
# cannot be determined (no findmnt, no /proc, ...).
#
# `stat -f -c %T` prints the type NAME on GNU coreutils but a numeric magic
# (or just "UNKNOWN") on musl/other stats, so translate the tmpfs/ramfs/
# devtmpfs magics back to names here. Only those magics are translated: an
# unknown numeric id is left as-is and the caller's case match then fails
# closed (the build is allowed) rather than guessing from the number.
filesystem_type() {
    local path=$1 probe type
    if command -v findmnt >/dev/null 2>&1; then
        type=$(findmnt -no FSTYPE -T "$path" 2>/dev/null)
        if [ -n "$type" ]; then
            printf '%s\n' "$type"
            return 0
        fi
    fi
    if command -v stat >/dev/null 2>&1; then
        probe=$(stat -f -c %T -- "$path" 2>/dev/null)
        case $probe in
            # TMPFS_MAGIC, RAMFS_MAGIC, DEVTMPFS_MAGIC.
            # A system whose stat prints %#x without leading zero-padding
            # outputs 0x1021994 for tmpfs (not 0x01021994); match the padded
            # and unpadded forms in both the 0x-prefixed and bare spellings.
            0x01021994|0x1021994|01021994|1021994) probe=tmpfs ;;
            0x858458f6|858458f6) probe=ramfs ;;
            0x1373|1373)        probe=devtmpfs ;;
        esac
        if [ -n "$probe" ]; then
            printf '%s\n' "$probe"
            return 0
        fi
    fi
    printf '\n'
}

# Normalise the path textually: the scratch root is validated before anything
# is created, so a rejected root leaves no directory behind.
# normalize_path <path>: collapse `.` and `..` components textually (the path
# may not exist yet, so readlink -f cannot be used). A relative path is
# anchored at $PWD first, so the result is always absolute.
normalize_path() {
    local p=${1:-} comp out='' saved_ifs
    case $p in
        '') p=$PWD ;;
        /*) ;;
        *) p=$PWD/$p ;;
    esac
    # Word splitting on `/` needs the caller's IFS restored afterwards; a
    # subshell would lose `out`, so save and restore the scalar instead.
    # Globbing is disabled for the split as well: a path component holding
    # `*`, `?` or `[` must stay a literal component, not expand to matching
    # filenames (set -f inside the loop body would not cover the `for` list).
    saved_ifs=$IFS
    local saved_glob=0
    case $- in *f*) saved_glob=1 ;; esac
    IFS=/
    set -f
    for comp in $p; do
        case $comp in
            ''|.) ;;
            ..) out=${out%/*} ;;
            *) out=$out/$comp ;;
        esac
    done
    set +f
    [ "$saved_glob" -eq 1 ] && set -f
    IFS=$saved_ifs
    printf '%s\n' "${out:-/}"
}

# nearest_existing <path>: <path> when it exists, else its nearest existing
# ancestor (used to probe the filesystem before creating anything).
nearest_existing() {
    local path=$1
    while [ ! -e "$path" ] && [ "$path" != "/" ] && [ -n "$path" ]; do
        path=$(dirname -- "$path")
    done
    printf '%s\n' "$path"
}

case $SCRATCH in
    /*) ;;
    *) SCRATCH=$(pwd)/$SCRATCH ;;
esac
SCRATCH=$(normalize_path "$SCRATCH")
# `?*`, not `*`: $HOME itself is not "under" $HOME (the run ends with
# `rm -rf -- "$SCRATCH"`, so accepting it deleted the home tree).
case $SCRATCH/ in
    "$HOME_REAL"/?*) ;;
    *) die "refusing to use $SCRATCH: must live under \$HOME ($HOME_REAL)" ;;
esac
# A build tree is tens of gigabytes; a tmpfs is RAM, so never build there.
# The question is where the build dirs will actually land, not what the path
# looks like: a scratch root under $TMPDIR is refused because $TMPDIR is a
# tmpfs, while a relocated $HOME on a tmpfs is refused for the same reason.
# When <scratch>/repo already exists (a --keep or --compare-base run) the
# build dirs live under it, so probe that; otherwise probe the nearest
# existing ancestor of the scratch root.
probe=$SCRATCH
if [ -d "$SCRATCH/repo" ]; then
    probe=$SCRATCH/repo
fi
probe=$(nearest_existing "$probe")
fs_type=$(filesystem_type "$probe")
case $fs_type in
    tmpfs|ramfs|devtmpfs)
        die "refusing to use $SCRATCH: scratch builds must not live on a tmpfs ($probe is $fs_type)" ;;
esac
mkdir -p -- "$SCRATCH" || die "cannot create scratch dir $SCRATCH"
# -P, not the logical default: a symlink under $HOME may resolve to $HOME
# itself, and the textual guard above only sees the link's own spelling. The
# run ends with `rm -rf -- "$SCRATCH"`, so canonicalize and re-check here.
SCRATCH=$(cd -P -- "$SCRATCH" && pwd -P)
case $SCRATCH/ in
    "$HOME_REAL"/?*) ;;
    *) die "refusing to use $SCRATCH: must live under \$HOME ($HOME_REAL)" ;;
esac

# --- helpers ---------------------------------------------------------------

# slug <branch>: bh/some-branch-rebased-20261030 -> bh-some-branch-rebased-20261030
slug() {
    printf '%s' "$1" | sed 's#[^A-Za-z0-9._-]#-#g'
}

# git_merge <clone> <base-sha> <branch-ref>
# Resets <clone> onto <base-sha> and merges <branch-ref> into it. Returns 0
# when the merge succeeded; a conflict is left staged for conflicted_paths().
git_merge() {
    local clone=$1 base_sha=$2 branch_ref=$3 rc
    # Build dirs live inside the clone (see measure_base), and neither
    # `checkout --force` nor `reset --hard` removes untracked paths, so clear
    # them here: the next branch must not be configured against this one's
    # build tree.
    rm -rf "$clone"/.bh-verify-build* "$clone"/.bh-verify-base*
    git -C "$clone" checkout -q --force --detach "$base_sha" >&2 || return 2
    git -C "$clone" reset -q --hard "$base_sha" >&2 || return 2
    # The merge commit needs an author/committer. $GIT_AUTHOR_* is not
    # honoured for a commit whose identity git has to derive, and a worker has
    # no ~/.gitconfig (GIT_CONFIG_GLOBAL may point at /dev/null), so ask the
    # source repository for its configured identity and pass it through the
    # command environment. Nothing is written to any config.
    local an=${GIT_AUTHOR_NAME:-$SRC_AUTHOR_NAME}
    local ae=${GIT_AUTHOR_EMAIL:-$SRC_AUTHOR_EMAIL}
    local cn=${GIT_COMMITTER_NAME:-$an}
    local ce=${GIT_COMMITTER_EMAIL:-$ae}
    # A blank identity is the one failure git cannot retry around: name the
    # field that is actually empty instead of blaming GIT_AUTHOR_NAME/EMAIL
    # (which the caller may never have set in the first place).
    if [ -z "$an" ] || [ -z "$ae" ]; then
        log "git_merge: no author identity (name='$an' email='$ae');" \
            "set user.name/user.email in $REPO or GIT_AUTHOR_NAME/EMAIL"
        return 2
    fi
    GIT_AUTHOR_NAME=$an GIT_AUTHOR_EMAIL=$ae \
    GIT_COMMITTER_NAME=$cn GIT_COMMITTER_EMAIL=$ce \
        git -C "$clone" merge -q --no-ff --no-edit "$branch_ref" >/dev/null 2>&1
    rc=$?
    if [ "$rc" -eq 128 ]; then
        log "git_merge: git rejected the merge (exit 128);" \
            "check the identity '$an <$ae>' and the ref '$branch_ref'"
    fi
    return "$rc"
}

# conflicted_paths <clone>: one unmerged path per line.
conflicted_paths() {
    git -C "$1" diff --name-only --diff-filter=U
}

# meson_run <build-dir> <source-dir> <log-file>
# One meson setup + compile + test round. Prints "<setup_rc> <compile_rc>
# <test_rc>" - the only thing this function writes to stdout.
meson_run() {
    local bdir=$1 src=$2 logf=$3 setup_rc compile_rc test_rc
    meson setup "$bdir" "$src" >>"$logf" 2>&1
    setup_rc=$?
    if [ "$setup_rc" -ne 0 ]; then
        printf '%s 255 255\n' "$setup_rc"
        return 0
    fi
    meson compile -C "$bdir" -j "$JOBS" >>"$logf" 2>&1
    compile_rc=$?
    if [ "$compile_rc" -ne 0 ]; then
        printf '%s %s 255\n' "$setup_rc" "$compile_rc"
        return 0
    fi
    meson test -C "$bdir" --print-errorlogs >>"$logf" 2>&1
    test_rc=$?
    printf '%s %s %s\n' "$setup_rc" "$compile_rc" "$test_rc"
}

# --- result analysis -------------------------------------------------------
#
# meson writes one JSON object per line to meson-logs/testlog.json; older
# builds only have testlog.txt ("3/69 suite:name OK 0.1s"). Both are parsed
# here, every test is classified (ok|fail|skip|skip_no_display|
# skip_no_loader|skip_no_asset), and a merged round is compared against the
# base rounds test by test.

BH_ANALYZE=$(cat <<'PY'
import json
import os
import re
import sys

NO_DISPLAY_HINTS = (
    "failed to open display",
    "cannot open display",
    "cannot open x display",
    "unable to open x display",
    "display is not available",
    "wayland_display",
    "egl_not_initialized",
    "egl_bad_display",
    "gst_gl",
    "llvmpipe",
    "software renderer",
    "libegl.so",
    "libgles",
    "libwayland",
)
NO_LOADER_RCS = (126, 127)
NO_ASSET_HINTS = (
    "cannot locate",
    "cannot find",
    "failed to locate",
)

KINDS = ("ok", "fail", "skip", "skip_no_display", "skip_no_loader",
         "skip_no_asset")


def _suite_name(name):
    # meson records the suite prefix: "ncz-screensavers:ncz_options".
    if ":" in name:
        return name.split(":", 1)[1]
    return name


def load_json_log(path):
    out = {}
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as fh:
            text = fh.read()
    except OSError:
        return None
    rows = []
    stripped = text.strip()
    if not stripped:
        return None
    if stripped.startswith("["):
        try:
            rows = json.loads(stripped)
        except ValueError:
            return None
    else:
        for line in stripped.splitlines():
            line = line.strip()
            if not line:
                continue
            try:
                rows.append(json.loads(line))
            except ValueError:
                return None
    for row in rows:
        if not isinstance(row, dict) or not row.get("name"):
            continue
        name = _suite_name(str(row["name"]))
        res = str(row.get("result") or "").upper()
        rc = row.get("returncode", row.get("return_code"))
        try:
            rc = int(rc) if rc is not None else 0
        except (TypeError, ValueError):
            rc = 0
        msg = " ".join(str(row.get(k) or "")
                       for k in ("stdout", "stderr", "message"))
        out[name] = (res, rc, msg)
    return out or None


TEXT_RX = re.compile(
    r"^\s*\d+/\d+\s+(\S+)\s+"
    r"(OK|FAIL|SKIP|TIMEOUT|ERROR|EXPECTEDFAIL|UNEXPECTEDPASS)\b"
)


def load_text_log(path):
    out = {}
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as fh:
            for line in fh:
                m = TEXT_RX.match(line)
                if not m:
                    continue
                status = m.group(2).upper()
                out[_suite_name(m.group(1))] = (status, 0, line)
    except OSError:
        return None
    return out or None


def classify(status, rc, msg):
    text = (msg or "").lower()
    if status in ("SKIP", "EXPECTEDFAIL"):
        if any(h in text for h in NO_DISPLAY_HINTS):
            return "skip_no_display"
        return "skip"
    if status == "OK":
        return "ok"
    if rc in NO_LOADER_RCS:
        return "skip_no_loader"
    if any(h in text for h in NO_DISPLAY_HINTS):
        return "skip_no_display"
    if any(h in text for h in NO_ASSET_HINTS):
        return "skip_no_asset"
    return "fail"


def round_record(build_dir):
    results = None
    for cand, loader in (("meson-logs/testlog.json", load_json_log),
                         ("meson-logs/testlog.txt", load_text_log)):
        results = loader(os.path.join(build_dir, cand))
        if results:
            break
    if not results:
        return None
    summary = {k: 0 for k in KINDS}
    tests = {}
    for name, (status, rc, msg) in sorted(results.items()):
        kind = classify(status, rc, msg)
        summary[kind] += 1
        tests[name] = kind
    return {"summary": summary, "tests": tests}


def load_rounds(path):
    """A list of round records from a path or a list of them.

    The shell hands `compare` file names, but a MISMATCH between a JSON array
    and newline-delimited objects has bitten this harness before, so accept
    both rather than silently comparing nothing.
    """
    if not path:
        return []
    try:
        with open(path, encoding="utf-8") as fh:
            text = fh.read()
    except OSError:
        return []
    stripped = text.strip()
    if not stripped:
        return []
    if stripped.startswith("["):
        try:
            data = json.loads(stripped)
        except ValueError:
            return []
        return [r for r in data if isinstance(r, dict)]
    rounds = []
    for line in stripped.splitlines():
        line = line.strip()
        if not line:
            continue
        try:
            record = json.loads(line)
        except ValueError:
            return []
        if isinstance(record, dict):
            rounds.append(record)
    return rounds


def compare(rounds, base_rounds):
    base_seen = {}
    for rnd in base_rounds:
        for name, kind in (rnd.get("tests") or {}).items():
            base_seen.setdefault(name, []).append(kind)
    # "Known-failing" means failing in EVERY base round: a test the release
    # line itself cannot pass is not the branch's fault. A test that fails on
    # the merged tree while passing on at least one clean round is the
    # branch's problem; a test the base never ran at all is reported too,
    # since the branch introduced it. Only a test that is broken on the base
    # every single round is excused, and with no base rounds nothing is.
    base_fail = set(
        name
        for name, kinds in base_seen.items()
        if len(kinds) == len(base_rounds) and all(k == "fail" for k in kinds)
    )
    regressions = []
    for rnd in rounds:
        for name, kind in sorted((rnd.get("tests") or {}).items()):
            if kind != "fail":
                continue
            if name in base_fail:
                continue
            entry = {  # noqa: E501 - one field per line keeps the diff small
                "test": name,
                "run": rnd.get("run"),
                "base": base_seen.get(name, []),
            }
            if entry not in regressions:
                regressions.append(entry)
    return regressions


def main(argv):
    """argv[0] is a program name, argv[1] the mode, argv[2:] its operands.

    Every caller hands main() an explicit list whose first element is the
    program name ("bh-verify"), so the mode sits at argv[1] and the operands
    follow. `python3 -c PROG ARG...` puts ARG1 at sys.argv[1] (not at
    sys.argv[0], which CPython sets to "-c"), so the shell-side drivers pass
    their operands to main() starting at argv[2] -- see analyze_round().
    One word of plain prose after `python3 -c` in that position must not
    look like Python, hence the short docstring.

    Returns the exit status; every mode prints its result on stdout. Called
    both as a program (below) and inlined by analyze_round(), which tags the
    returned record with the round index.
    """
    if len(argv) < 3:
        print("usage: bh-verify round BUILD_DIR | compare MERGED BASE",
              file=sys.stderr)
        return 2
    mode = argv[1]
    if mode == "round":
        record = round_record(argv[2])
        if record is None:
            record = {"error": "no readable meson test log",
                      "summary": {k: 0 for k in KINDS}, "tests": {}}
        print(json.dumps(record))
        return 0
    if mode == "compare":
        merged_path = argv[2] if len(argv) > 2 else ""
        base_path = argv[3] if len(argv) > 3 else ""
        rounds = load_rounds(merged_path)
        base = load_rounds(base_path)
        if not rounds:
            print("no merged-round records in " + merged_path, file=sys.stderr)
            return 2
        print(json.dumps(compare(rounds, base)), file=sys.stdout)
        sys.stdout.flush()
        return 0
    print("unknown mode " + mode, file=sys.stderr)
    return 2


PY
)

# analyze_round <build-dir> <run-index>: one round as a JSON object, tagged
# with the round index.
#
# The analyzer body (BH_ANALYZE) defines main(); `python3 -c` runs it with the
# build dir and the run index as ordinary arguments. `python3 - round DIR`
# was wrong twice over: with `-` Python reads the program from stdin, so
# `round` was taken as a script file name ("can't open file 'round'") and
# neither the mode nor the build dir ever reached main().
#
# Under `python3 -c PROG ARG1 ARG2` CPython sets sys.argv to
# ['-c', ARG1, ARG2]: the program text is NOT an argv element, so ARG1 is
# argv[1] (the build dir) and ARG2 is argv[2] (the run index). main() is
# handed its own explicit list, ['bh-verify', 'round', bdir], so the mode
# always lands at argv[1] regardless of the command line.
analyze_round() {
    local bdir=$1 run=$2
    # Only the definition is appended here: `BH_ANALYZE` ends with a blank
    # line, and an import after it would start a new top-level block.
    python3 -c "$BH_ANALYZE
import json

# main() returns the exit status and prints the record on stdout; the record
# is rebuilt from what it printed so the round index can be attached.
# io and sys are re-imported here on purpose: this driver code is appended to
# BH_ANALYZE's text and must not depend on what that text happens to import.
import io
import sys
_bdir, _run = sys.argv[1], sys.argv[2]
_buf = io.StringIO()
_stdout = sys.stdout
sys.stdout = _buf
_status = main(['bh-verify', 'round', _bdir])
sys.stdout = _stdout
if _status != 0 or not _buf.getvalue().strip():
    # The record is what the caller parses; an empty stdout must never reach
    # it as a bare newline, so report the failure on stderr and keep stdout
    # empty. The caller then substitutes a placeholder round.
    sys.stderr.write('analyze round %s: analyzer exited %d\n' % (_run, _status))
    raise SystemExit(0)
# The record is cached next to the meson logs: a record that reaches this
# driver intact proves the round parsed, so nothing downstream has to parse
# the build dir again.
with open(_bdir + '/round.json', 'w', encoding='utf-8') as _fh:
    _fh.write(_buf.getvalue())
record = json.loads(_buf.getvalue())
record['run'] = int(_run)
print(json.dumps(record))" "$bdir" "$run"
}

# --- main ------------------------------------------------------------------

if ! git rev-parse --resolve-git-dir "$REPO/.git" >/dev/null 2>&1; then
    die "$REPO is not a git repository"
fi

# resolve_commit <name>: commit id for a bare branch name, which lives under
# refs/remotes/<remote>/ in most checkouts rather than refs/heads/.
resolve_commit() {
    local name=$1 cand sha
    for cand in "$name" "refs/remotes/$REMOTE/$name" "refs/heads/$name"; do
        if sha=$(git -C "$REPO" rev-parse --verify --quiet "$cand^{commit}"); then
            printf '%s\n' "$sha"
            return 0
        fi
    done
    return 1
}

# normalize_ref <name>: the ref a fetch should copy from the source repo.
normalize_ref() {
    local name=$1
    if git -C "$REPO" rev-parse --verify --quiet "refs/heads/$name^{commit}" >/dev/null 2>&1; then
        printf 'refs/heads/%s\n' "$name"
    else
        printf 'refs/remotes/%s/%s\n' "$REMOTE" "$name"
    fi
}

# The identity a throwaway merge commit is authored with: the caller's git
# identity when one is configured, else the identity configured in $REPO.
SRC_AUTHOR_NAME=$(git -C "$REPO" config --get user.name 2>/dev/null || true)
SRC_AUTHOR_EMAIL=$(git -C "$REPO" config --get user.email 2>/dev/null || true)
if [ -z "$SRC_AUTHOR_NAME" ] || [ -z "$SRC_AUTHOR_EMAIL" ]; then
    SRC_AUTHOR_NAME=${SRC_AUTHOR_NAME:-bh-verify}
    SRC_AUTHOR_EMAIL=${SRC_AUTHOR_EMAIL:-bh-verify@localhost}
    log "warning: $REPO has no user.name/user.email; merge commits are authored by" \
        "$SRC_AUTHOR_NAME <$SRC_AUTHOR_EMAIL>"
fi

BASE_SHA=$(resolve_commit "$BASE") ||
    die "cannot resolve base '$BASE' in $REPO (try: git fetch $REMOTE)"
BASE_REF=$(normalize_ref "$BASE")

BRANCHES=()
if [ $# -gt 0 ]; then
    BRANCHES=("$@")
else
    while IFS= read -r ref; do
        BRANCHES+=("$ref")
    done < <(
        git -C "$REPO" for-each-ref --format='%(refname:short)' \
            "refs/remotes/$REMOTE/$DEFAULT_BRANCH_GLOB" |
            sed "s#^$REMOTE/##" | sort
    )
fi
if [ ${#BRANCHES[@]} -eq 0 ]; then
    die "no branches matched; name at least one"
fi

log "base=$BASE ($BASE_SHA)"
log "repo=$REPO"
log "scratch=$SCRATCH"
log "runs=$RUNS jobs=$JOBS branches=${#BRANCHES[@]}"

# Scratch clone every branch is measured in: merges are throwaway, each one
# starts from a hard reset onto the base.
CLONE=$SCRATCH/repo
if [ ! -d "$CLONE/.git" ]; then
    log "cloning $REPO -> $CLONE"
    git clone -q --no-checkout "$REPO" "$CLONE" || die "clone failed"
fi

# Make sure every ref we need exists in the clone; the source is a local
# repository, so a fetch copies its refs verbatim. The base is fetched first:
# a clone made with --no-checkout only has the source's HEAD branch, so the
# release line itself is usually missing from refs/heads/ and refs/remotes/.
if ! git -C "$CLONE" rev-parse --verify --quiet "$BASE_SHA^{commit}" >/dev/null 2>&1; then
    git -C "$CLONE" fetch -q "$REPO" "+$BASE_REF:refs/bh-verify/base" >/dev/null 2>&1 ||
        die "cannot fetch $BASE ($BASE_REF) into $CLONE"
fi
if ! git -C "$CLONE" rev-parse --verify --quiet "$BASE_SHA^{commit}" >/dev/null 2>&1; then
    die "scratch clone $CLONE has no $BASE ($BASE_SHA)"
fi

for b in "${BRANCHES[@]}"; do
    found=0
    for cand in "refs/bh-verify/$b" "refs/remotes/$REMOTE/$b" "refs/heads/$b"; do
        if git -C "$CLONE" rev-parse --verify --quiet "$cand^{commit}" >/dev/null 2>&1; then
            found=1
            break
        fi
    done
    if [ "$found" -eq 0 ]; then
        src_ref=$(normalize_ref "$b")
        if ! git -C "$CLONE" fetch -q "$REPO" "+$src_ref:refs/bh-verify/$b" >/dev/null 2>&1; then
            log "warning: cannot fetch $b into the scratch clone"
        fi
    fi
done
BASE_ROUNDS=()
# STATE_DIR holds what survives a branch: the base rounds and the record log.
# It is the scratch root itself, not a per-branch build dir.
STATE_DIR=$SCRATCH

# measure_base: four rounds on the unmodified release line.
measure_base() {
    local i bdir logf round setup_rc compile_rc rc failed=0
    log "base rounds: $RUNS on the unmodified release line"
    # Created before the first write into it: the per-round logs and the
    # rounds.json record below all live here, and $SCRATCH is the only
    # directory the caller is guaranteed to have made.
    mkdir -p "$SCRATCH/base-runs"
    git -C "$CLONE" checkout -q --force --detach "$BASE_SHA" || die "cannot check out $BASE"
    git -C "$CLONE" reset -q --hard "$BASE_SHA" || die "cannot reset onto $BASE"
    BASE_ROUNDS=()
    for i in $(seq 1 "$RUNS"); do
        # Build dirs live INSIDE the clone. Several tests locate their assets
        # by walking up from the build dir (find_src() tries "", "../",
        # "../../", "../../../"), so a build dir beside the source tree misses
        # them and the release line goes red with nothing actually wrong.
        bdir=$CLONE/.bh-verify-base$i
        logf=$SCRATCH/base-runs/run$i.log
        rm -rf "$bdir"
        read -r setup_rc compile_rc rc < <(meson_run "$bdir" "$CLONE" "$logf")
        round=$(analyze_round "$bdir" "$i")
        if [ -z "$round" ]; then
            log "error: base: round $i produced no record; see $logf"
            round='{"run":'"$i"',"summary":{},"tests":{}}'
        fi
        BASE_ROUNDS+=("$round")
        log "base run $i: setup=$setup_rc compile=$compile_rc test=$rc"
        if [ "$setup_rc" -ne 0 ] || [ "$compile_rc" -ne 0 ] || [ "$rc" -ne 0 ]; then
            failed=1
        fi
    done
    if [ "$failed" -ne 0 ]; then
        log "warning: the unmodified release line did not pass all $RUNS rounds"
    fi
    # The base rounds live outside the clone's build dirs: the per-round union
    # of the build dirs that meson_run() touched is cleared before each branch
    # merge, and the base evidence has to survive it. They are written both
    # where a later run looks for them (base-runs/rounds.json, the location
    # --compare-base replays) and at the scratch root, which is the copy each
    # branch record ships. Both are JSON Lines, which load_base_rounds() and
    # the analyzer's `compare` mode both read.
    write_rounds "${BASE_ROUNDS[@]}" > "$SCRATCH/base-runs/rounds.json"
    cp "$SCRATCH/base-runs/rounds.json" "$STATE_DIR/base-rounds.json"
}

# load_base_rounds <dir>: the base rounds recorded by an earlier run.
# The rounds live in <dir>/base-runs/rounds.json, the file measure_base()
# writes; older scratch roots only have the root-level base-rounds.json copy.
load_base_rounds() {
    local dir=$1 file='' line
    for cand in "$dir/base-runs/rounds.json" "$dir/base-rounds.json"; do
        if [ -s "$cand" ]; then
            file=$cand
            break
        fi
    done
    if [ -z "$file" ]; then
        return 1
    fi
    BASE_ROUNDS=()
    while IFS= read -r line; do
        [ -n "$line" ] || continue
        BASE_ROUNDS+=("$line")
    done < <(python3 -c '
import json, sys
with open(sys.argv[1], encoding="utf-8") as fh:
    text = fh.read().strip()
# measure_base() writes JSON Lines, but a hand-edited or older record may be
# a JSON array: accept both rather than replaying nothing.
if text.startswith("["):
    records = json.loads(text)
else:
    records = [json.loads(line) for line in text.splitlines() if line.strip()]
for record in records:
    if isinstance(record, dict):
        print(json.dumps(record))
' "$file")
    if [ ${#BASE_ROUNDS[@]} -eq 0 ]; then
        return 1
    fi
    return 0
}

# write_rounds <round-json>...: a JSON array of the round records, one
# record per output line (JSON Lines). Each argument is already a complete
# JSON object, so they are written verbatim: piping them through `printf |
# python3` reads stdin lazily first and turns an argument list that already
# holds a parsed array into a nested one.
write_rounds() {
    if [ $# -eq 0 ]; then
        printf '[]\n'
        return 0
    fi
    local record newline=$'\n'
    for record in "$@"; do
        printf '%s%s' "$record" "$newline"
    done
}

if [ "$DO_BASE" -eq 1 ]; then
    measure_base
elif [ "$DO_BASE" -eq 2 ]; then
    if [ ! -d "$COMPARE_BASE" ]; then
        die "--compare-base $COMPARE_BASE: no such directory"
    fi
    load_base_rounds "$COMPARE_BASE" ||
        die "--compare-base $COMPARE_BASE: no base rounds (looked for" \
            "base-runs/rounds.json and base-rounds.json)"
    log "comparing against the recorded base rounds in $COMPARE_BASE"
fi

STATE_FILE=$SCRATCH/results.jsonl
: > "$STATE_FILE"

# emit <json>: print the record and keep it in the state file.
emit() {
    printf '%s\n' "$1" | tee -a "$STATE_FILE"
}

# branch_record <branch> <merged> <head> <merged_sha> <runs_rc> <compile_rc>
#               <setup_rc> <rounds-json-store> <regressions-json-store> <dur>
#               <scratch> [<error> [<compare_error>]]
# Eleven mandatory arguments, then two optional ones. `error` is set only
# when the branch never got as far as being merged (its ref is missing);
# `compare_error` is set when the merged branch's regression comparison could
# not run, in which case the regressions file holds a fallback `[]` that must
# NOT be read as "no regressions": the record carries the error and is never
# verified. Every call shape (11, 12 or 13 words) pads to the same 13 fields
# inside the heredoc, so the positions below are the contract.
branch_record() {
    python3 - "$@" <<'PY'
import json
import os
import sys

# error is optional, compare_error after it: 11, 12 or 13 arguments arrive.
# See the shell-side header above for what each optional field means.
#
# The call is `python3 - "$@" <<heredoc`. Under this invocation
# `sys.argv` is `["-"] + $@` (verified: with N words of $@, len(sys.argv)
# is N+1), so drop the interpreter's own slot and pad to 13: every call shape
# yields exactly 13 fields, the two optional trailing fields empty when the
# call did not pass them. A change to the call pattern (a different way of
# handing $@ to the interpreter) must update this drop -- the positions of
# the 13 fields below are the contract the caller relies on.
argv_tail = list(sys.argv[1:])
if len(argv_tail) > 13:
    print("branch_record: at most 13 fields, got %d" % len(argv_tail),
          file=sys.stderr)
    raise SystemExit(2)
argv_tail += [""] * (13 - len(argv_tail))
(branch, merged, head, merged_sha, runs_rc, compile_rc, setup_rc,
 rounds_path, reg_path, duration, scratch, error, compare_error) = argv_tail

def load(path, fallback):
    try:
        with open(path, encoding="utf-8") as fh:
            text = fh.read()
    except OSError:
        return fallback
    text = text.strip()
    if not text:
        return fallback
    try:
        if text.startswith("["):
            return json.loads(text)
        return [json.loads(line) for line in text.splitlines() if line.strip()]
    except ValueError:
        return fallback

rounds = load(rounds_path, [])
regressions = load(reg_path, [])

def ints(text):
    return [int(x) for x in text.split(",") if x.strip() != ""]

kinds = ("ok", "fail", "skip", "skip_no_display", "skip_no_loader",
         "skip_no_asset")
summary = {k: 0 for k in kinds}
skipped = {"skip_no_display": set(), "skip_no_loader": set(),
           "skip_no_asset": set()}
per_run = []
for record in rounds:
    totals = record.get("summary") or {}
    for kind in kinds:
        summary[kind] += int(totals.get(kind) or 0)
    per_run.append({kind: int(totals.get(kind) or 0) for kind in kinds})
    for name, kind in (record.get("tests") or {}).items():
        if kind in skipped:
            skipped[kind].add(name)

runs = ints(runs_rc)
setups = ints(setup_rc)
# setup_rc may be a single value (older callers) or one value per round. Only
# enforce the per-round count when a full list was supplied, and always require
# every supplied setup status to be zero so a failed setup cannot be verified.
setups_all_zero = all(rc == 0 for rc in setups)
setups_count_ok = len(setups) in (0, 1) or len(setups) == len(per_run)
verified = (
    str(merged) == "true"
    and not error
    and not compare_error
    and len(runs) == len(per_run)
    and all(rc == 0 for rc in runs)
    and setups_count_ok
    and setups_all_zero
    and not regressions
)
record = {
    "branch": branch,
    "merged": str(merged) == "true",
    "base": os.environ.get("BH_BASE", ""),
    "head": head,
    "merged_sha": merged_sha or None,
    "runs": runs,
    "compile_rc": ints(compile_rc),
    "setup_rc": ints(setup_rc),
    "regressions": regressions,
    "results": per_run,
    "summary": summary,
    "skipped_no_display": sorted(skipped["skip_no_display"]),
    "skipped_no_loader": sorted(skipped["skip_no_loader"]),
    "skipped_no_asset": sorted(skipped["skip_no_asset"]),
    "conflicts": [],
    "verified": verified,
    "scratch": scratch,
    "duration_s": int(duration or 0),
}
if error:
    record["error"] = error
if compare_error:
    record["error"] = record.get("error") or compare_error
print(json.dumps(record))
PY
}

OVERALL=0
export BH_BASE=$BASE

# compare_regressions <merged-rounds-file> <base-rounds-file>
# Runs the analyzer's `compare` mode and writes the result to
# <merged-rounds-file>..../regressions.json (the caller's redirection).
# Everything else the function and the analyzer print goes to stderr, which
# the caller redirects into the branch's regressions.err.
# Returns the analyzer's exit status: 2 when there were no readable
# merged-round records at all (a truncated or interrupted write), any other
# non-zero status when the comparison itself failed. The caller must NOT
# treat such a failure as "no regressions": a comparison that did not run
# cannot certify the branch, so the branch record is marked with an error
# and never verified.
#
# The merged rounds file is checked BEFORE the analyzer runs: a missing or
# unreadable file is exactly the "truncated or interrupted write" case, and
# saying so on stderr here gives the branch record a precise error instead of
# the analyzer's generic "no merged-round records". A file that is empty or
# whitespace-only holds no round records, so the analyzer is skipped too and
# the branch is unverified for the same reason.
compare_regressions() {
    local merged=$1 base=$2
    if [ ! -e "$merged" ]; then
        printf 'merged rounds file %s does not exist\n' "$merged" >&2
        return 2
    fi
    if [ ! -r "$merged" ]; then
        printf 'merged rounds file %s is not readable\n' "$merged" >&2
        return 2
    fi
    if [ ! -s "$merged" ] || [ -z "$(tr -d '[:space:]' < "$merged")" ]; then
        printf 'merged rounds file %s holds no round records\n' "$merged" >&2
        return 2
    fi
    # A rounds file is JSON Lines here; accept a JSON array too, the same
    # shapes the analyzer's load_rounds() reads, so a corrupt file is caught
    # before a comparison is even attempted. One line of plain prose after
    # `python3 -c` must not look like code: the validator is a single call.
    # Its stderr carries the parser's line/column for a corrupt record, and
    # travels with the other messages to wherever the caller sends stderr.
    if ! python3 -c \
        'import json,sys; t=open(sys.argv[1],encoding="utf-8").read().strip(); json.loads(t) if t.startswith("[") else [json.loads(l) for l in t.splitlines() if l.strip()]' \
        "$merged"; then
        printf 'merged rounds file %s is not readable JSON\n' "$merged" >&2
        return 2
    fi
    # main() takes argv[0] as the program name and argv[1] as the mode; under
    # `python3 -c PROG ARG1 ARG2`, sys.argv[1] and sys.argv[2] are the two
    # file names.
    python3 -c "$BH_ANALYZE
import sys
sys.exit(main(['bh-verify', 'compare', sys.argv[1], sys.argv[2]]))" \
        "$merged" "$base"
}

# ensure_branch_ref <branch>: make the clone resolve <branch> and print the
# clone ref holding it. A bare branch name is already there as
# refs/remotes/<remote>/<branch>, but when the source is the checkout that
# holds the bh/*-rebased-* branches they are local commits that the clone's
# remote-tracking refs do not cover, so fetch exactly that branch into
# refs/bh-verify/bh/<branch> (the loop below checks that ref first).
# Note: a glob refspec is deliberately not used -- `git fetch` rejects
# "+refs/heads/bh/*-rebased-*:refs/bh-verify/bh/*-rebased-*" as an invalid
# refspec and would silently leave the branches unresolved.
ensure_branch_ref() {
    local branch=$1 cand
    for cand in "refs/bh-verify/$branch" "refs/remotes/$REMOTE/$branch" \
        "refs/heads/$branch"; do
        if git -C "$CLONE" rev-parse --verify --quiet "$cand^{commit}" \
            >/dev/null 2>&1; then
            printf '%s\n' "$cand"
            return 0
        fi
    done
    return 1
}

# fetch_branch <branch>: copy the branch's commit from the source repository
# into the clone, under refs/bh-verify/<branch>.
fetch_branch() {
    local branch=$1 cand
    for cand in "refs/heads/$branch" "refs/remotes/$REMOTE/$branch"; do
        if ! git -C "$REPO" rev-parse --verify --quiet "$cand^{commit}" \
            >/dev/null 2>&1; then
            continue
        fi
        if git -C "$CLONE" fetch -q "$REPO" "+$cand:refs/bh-verify/$branch" \
            >/dev/null 2>&1; then
            return 0
        fi
    done
    return 1
}

# branch_scratch <branch>: the per-branch evidence dir under the scratch root.
# Every path that reports on a branch (the MISSING record, the conflict record
# and the measured rounds) asks for it here, so no path can expand an unset
# BR_SCRATCH under `set -u`, and no branch is given a directory before it is
# known to need one.
branch_scratch() {
    printf '%s/builds-%s\n' "$SCRATCH" "$(slug "$1")"
}

for branch in "${BRANCHES[@]}"; do
    started=$(date +%s)
    ref=''
    if ! ref=$(ensure_branch_ref "$branch") || [ -z "$ref" ]; then
        fetch_branch "$branch" && ref="refs/bh-verify/$branch"
    fi
    if [ -z "$ref" ]; then
        ref=$(ensure_branch_ref "$branch") || ref=''
    fi
    # A branch the source repository does not have has no ref, and so no
    # commit: `git rev-parse "$ref^{commit}"` would fail with "ambiguous
    # argument" and end the run before the record below is printed, and
    # git_merge() would be asked to merge an empty ref. This is the ONE gate
    # for that case -- everything after it (the commit resolution, the merge,
    # the rounds) runs only when $ref names a commit in the clone.
    if [ -z "$ref" ]; then
        log "$branch: MISSING from $REPO"
        # branch_record with empty round/regression inputs, so the record has
        # the documented shape even though nothing could be measured. The
        # evidence dir is made by this path too: nothing measured this branch,
        # so no round of an earlier branch may show up in it. It is named here
        # rather than before the ref lookup so a name the source repository
        # does have is not given a directory it never uses.
        BR_SCRATCH=$(branch_scratch "$branch")
        mkdir -p "$BR_SCRATCH"
        : > "$BR_SCRATCH/rounds.json"
        : > "$BR_SCRATCH/regressions.json"
        # The record carries an error field so the merged:false line means
        # "the branch was not found", not "the branch failed to merge":
        # everything after this gate (commit resolution, the merge, the
        # rounds) runs only for a ref that resolves, so the missing case is
        # the one that never gets as far as being merged.
        emit "$(branch_record "$branch" false '' '' '' '' '' \
            "$BR_SCRATCH/rounds.json" "$BR_SCRATCH/regressions.json" \
            0 "$SCRATCH" "missing branch $branch from $REPO")"
        OVERALL=1
        # Skip commit resolution, the merge and the rounds for this branch.
        continue
    fi

    # Past the gate above $ref is set and names a commit in the clone.
    head_sha=$(git -C "$CLONE" rev-parse "$ref^{commit}")

    # The only other place BR_SCRATCH is assigned is inside the missing-branch
    # block, which continues and so never reaches this line: each branch runs
    # exactly one of the two assignments, and neither overwrites the other.
    BR_SCRATCH=$(branch_scratch "$branch")
    mkdir -p "$BR_SCRATCH"

    # --- merge -------------------------------------------------------------
    if ! git_merge "$CLONE" "$BASE_SHA" "$ref"; then
        conflicted_paths "$CLONE" > "$BR_SCRATCH/conflicts.txt"
        git -C "$CLONE" merge --abort >/dev/null 2>&1 || true
        log "$branch: MERGE CONFLICT in $(paste -sd, - < "$BR_SCRATCH/conflicts.txt")"
        duration=$(( $(date +%s) - started ))
        emit "$(python3 -c '
import json, sys
branch, base, head, conflicts_path, scratch, duration = sys.argv[1:7]
try:
    with open(conflicts_path, encoding="utf-8") as fh:
        paths = [line.strip() for line in fh if line.strip()]
except OSError:
    paths = []
print(json.dumps({
    "branch": branch, "merged": False, "base": base, "head": head,
    "merged_sha": None, "runs": [], "compile_rc": [], "setup_rc": None,
    "regressions": [], "results": [], "summary": {},
    "skipped_no_display": [], "skipped_no_loader": [], "skipped_no_asset": [],
    "conflicts": [{"path": p,
                   "reason": "content conflict merging the branch onto the base"}
                  for p in paths],
    "verified": False, "scratch": scratch, "duration_s": int(duration),
}))
' "$branch" "$BASE" "$head_sha" "$BR_SCRATCH/conflicts.txt" "$SCRATCH" "$duration")"
        OVERALL=1
        continue
    fi
    merged_sha=$(git -C "$CLONE" rev-parse HEAD)
    log "$branch: merged as $merged_sha"

    # --- four rounds -------------------------------------------------------
    ROUNDS=()
    RUNS_RC=()
    COMPILE_RC=()
    # One setup_rc per round, packed the same way as runs_rc and compile_rc:
    # a scalar overwritten each round kept only the LAST round's setup status
    # and dropped an earlier failed configure, so branch_record got a single
    # integer where the per-round list belongs.
    SETUP_RC=()
    for i in $(seq 1 "$RUNS"); do
        # Inside the clone, for the same find_src() reason as the base rounds.
        bdir=$CLONE/.bh-verify-build$i
        logf=$BR_SCRATCH/run$i.log
        rm -rf "$bdir"
        read -r setup_rc compile_rc rc < <(meson_run "$bdir" "$CLONE" "$logf")
        round=$(analyze_round "$bdir" "$i")
        if [ -z "$round" ]; then
            log "error: $branch: round $i produced no record; see $logf"
            round='{"run":'"$i"',"summary":{},"tests":{}}'
        fi
        ROUNDS+=("$round")
        RUNS_RC+=("$rc")
        COMPILE_RC+=("$compile_rc")
        SETUP_RC+=("$setup_rc")
        log "$branch: run $i setup=$setup_rc compile=$compile_rc test=$rc"
    done

    write_rounds "${ROUNDS[@]}" > "$BR_SCRATCH/rounds.json"
    # The base rounds are measured once per run and kept in $STATE_DIR, so a
    # per-branch copy is only needed when the run has no base (--no-base).
    if [ -f "$STATE_DIR/base-rounds.json" ]; then
        cp "$STATE_DIR/base-rounds.json" "$BR_SCRATCH/base-rounds.json"
    else
        write_rounds "${BASE_ROUNDS[@]}" > "$BR_SCRATCH/base-rounds.json"
    fi
    # Both files hold one JSON object per line; the analyzer's `compare` mode
    # accepts JSON Lines and JSON arrays. A failed compare must not be read
    # as "no regressions": it marks COMPARE_ERROR, which branch_record turns
    # into "verified":false plus an error field (see its header comment), so
    # a truncated rounds.json never certifies the branch.
    COMPARE_ERROR=''
    compare_rc=0
    # stderr goes to regressions.err: the function prints its guard messages
    # on FD 2 and the analyzer inherits it, so one redirection captures both
    # (and a guard that exits early is recorded there too).
    compare_regressions "$BR_SCRATCH/rounds.json" \
        "$BR_SCRATCH/base-rounds.json" \
        >"$BR_SCRATCH/regressions.json" 2>"$BR_SCRATCH/regressions.err" \
        || compare_rc=$?
    if [ "$compare_rc" -ne 0 ]; then
        if [ -s "$BR_SCRATCH/regressions.err" ]; then
            COMPARE_ERROR="regression comparison failed: $(head -n1 "$BR_SCRATCH/regressions.err")"
        else
            COMPARE_ERROR="regression comparison exited $compare_rc"
        fi
        log "warning: $branch: $COMPARE_ERROR; see $BR_SCRATCH/regressions.err"
    fi
    if [ ! -s "$BR_SCRATCH/regressions.json" ]; then
        # The compare did not print anything (the rounds file was empty or
        # unreadable, or it exited before printing): the fallback [] is
        # evidence the comparison never ran, never a measurement. It is kept
        # for the table's shape only, and COMPARE_ERROR carries the meaning.
        log "warning: $branch: the regression comparison produced no output"
        printf '[]\n' > "$BR_SCRATCH/regressions.json"
        COMPARE_ERROR=${COMPARE_ERROR:-"regression comparison produced no output"}
    fi

    duration=$(( $(date +%s) - started ))
    record=$(branch_record "$branch" true "$head_sha" "$merged_sha" \
        "$(IFS=,; echo "${RUNS_RC[*]}")" \
        "$(IFS=,; echo "${COMPILE_RC[*]}")" \
        "$(IFS=,; echo "${SETUP_RC[*]}")" "$BR_SCRATCH/rounds.json" "$BR_SCRATCH/regressions.json" \
        "$duration" "$SCRATCH" '' "$COMPARE_ERROR")
    emit "$record"

    # Every run left its build dir (with meson-logs/) and run<i>.log in
    # $BR_SCRATCH: that is the evidence behind the record.

    if ! printf '%s' "$record" | python3 -c '
import json, sys
record = json.load(sys.stdin)
raise SystemExit(0 if record.get("verified") else 1)
'; then
        OVERALL=1
    fi
done

if [ "$KEEP" -eq 0 ]; then
    case $SCRATCH in
        "$HOME_REAL"|/) die "refusing to remove $SCRATCH" ;;
    esac
    log "scratch tree removed (rerun with --keep to inspect it)"
    rm -rf -- "$SCRATCH"
else
    log "scratch logs kept under $SCRATCH (base-runs/, builds-*/)"
fi
exit "$OVERALL"
