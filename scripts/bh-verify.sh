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
#    "setup_rc":[0,0,0,0],"setup_rcs":[0,0,0,0],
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
# Detection order: findmnt (a name), stat -f %T (a name on most systems), a
# numeric magic from stat (mapped here, because "0x1021994" is tmpfs on a
# system whose stat prints the magic rather than the name), then /proc/mounts.
# A numeric id the table does not know is returned as-is so the tmpfs guard
# can still see it is not a known disk-backed type.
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
        if [ -n "$probe" ]; then
            case $probe in
                # Linux magic numbers stat may print instead of a name.
                0x01021994|01021994) probe=tmpfs ;;
                0x858458f6|858458f6) probe=ramfs ;;
                0x1021994) probe=tmpfs ;;
                0x1373|1373) probe=devtmpfs ;;
                0xef53) probe=ext2/ext3/ext4 ;;
                0x58465342) probe=xfs ;;
                0x9123683e) probe=btrfs ;;
                0x2fc12fc1) probe=zfs ;;
                0x794c7630) probe=overlay ;;
            esac
            printf '%s\n' "$probe"
            return 0
        fi
    fi
    # Last resort: the mount table. Match the longest mount point that is the
    # path itself or a prefix of it ("/" is a prefix of everything, so it is
    # handled explicitly rather than as `"//"`).
    if [ -r /proc/mounts ]; then
        awk -v p="$path" '
            BEGIN { best = -1; fstype = "" }
            { mp = $2 }
            mp == p && length(mp) > best { fstype = $3; best = length(mp) }
            mp == "/" && best < 1 { fstype = $3; best = 0 }
            mp != "/" && mp != p && index(p, mp "/") == 1 && length(mp) > best {
                fstype = $3; best = length(mp)
            }
            END { print fstype }
        ' /proc/mounts 2>/dev/null | tail -n1
    else
        printf '\n'
    fi
}

# Normalise the path textually: the scratch root is validated before anything
# is created, so a rejected root leaves no directory behind.
# normalize_path <path>: collapse `.` and `..` components textually (the path
# may not exist yet, so readlink -f cannot be used). Pure shell: same result
# as os.path.normpath for absolute paths (the scratch root is made absolute
# before this is called), with no python3 dependency on this hot, pre-flight
# path. `..` at the root stays at the root; empty and "." become ".".
normalize_path() {
    local p=$1 absolute=0 part out=""
    case $p in
        /*) absolute=1 ;;
    esac
    # Disable globbing locally within a subshell to prevent pathname expansion
    # if $p contains * or ? characters. Using a subshell avoids modifying
    # global shell state and eliminates the need to restore options.
    local -a parts
    IFS=/ read -r -a parts <<< "$(set -f; echo "$p")" || true
    local -a stack=()
    local stack_len=0
    for part in "${parts[@]}"; do
        case $part in
            ''|.) continue ;;
            ..)
                # For absolute paths: ".." at root stays at root.
                # For relative paths: always append ".." if stack is empty
                # or top is "..", otherwise pop the last component.
                if [ "$absolute" -eq 1 ]; then
                    # Absolute path: pop if stack non-empty and top is not ".."
                    if [ "$stack_len" -gt 0 ]; then
                        local last_idx=$((stack_len - 1))
                        if [ "${stack[$last_idx]}" != ".." ]; then
                            unset "stack[$last_idx]"
                            stack_len=$last_idx
                        fi
                    fi
                    # At root (stack empty): ".." stays at root, do nothing
                else
                    # Relative path: append ".." if stack empty or top is "..",
                    # otherwise pop the last component
                    if [ "$stack_len" -eq 0 ] || [ "${stack[$((stack_len - 1))]}" = ".." ]; then
                        stack+=("..")
                        stack_len=$((stack_len + 1))
                    else
                        local last_idx=$((stack_len - 1))
                        unset "stack[$last_idx]"
                        stack_len=$last_idx
                    fi
                fi
                ;;
            *) stack+=("$part")
               stack_len=$((stack_len + 1)) ;;
        esac
    done
    if [ "$absolute" -eq 1 ]; then
        printf '/%s\n' "$(IFS=/; echo "${stack[*]}")"
    elif [ "$stack_len" -eq 0 ]; then
        printf '.\n'
    else
        printf '%s\n' "$(IFS=/; echo "${stack[*]}")"
    fi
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
    GIT_AUTHOR_NAME=${GIT_AUTHOR_NAME:-$SRC_AUTHOR_NAME} \
    GIT_AUTHOR_EMAIL=${GIT_AUTHOR_EMAIL:-$SRC_AUTHOR_EMAIL} \
    GIT_COMMITTER_NAME=${GIT_COMMITTER_NAME:-$SRC_AUTHOR_NAME} \
    GIT_COMMITTER_EMAIL=${GIT_COMMITTER_EMAIL:-$SRC_AUTHOR_EMAIL} \
        git -C "$clone" merge -q --no-ff --no-edit "$branch_ref" >/dev/null 2>&1
    rc=$?
    if [ "$rc" -eq 128 ]; then
        # The identity the merge commit is authored with comes from the
        # command environment (GIT_AUTHOR_NAME/EMAIL), falling back to the
        # source repository's configured identity (SRC_AUTHOR_*). Git exits
        # 128 when it cannot derive one, which in practice means both the
        # environment and the fallback are empty -- so name both chains in
        # the hint instead of blaming only the environment variables.
        # Packed into one variable first: log() joins its arguments with
        # spaces, so a two-word call would print the halves with a stray
        # space between them.
        hint="git cannot derive an identity for the merge commit; set GIT_AUTHOR_NAME/GIT_AUTHOR_EMAIL or user.name/user.email in $REPO"
        log "$hint"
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
    """argv[2] is the mode ("round" | "compare"), argv[3:] its operands.

    `python3 -c PROG ARG...` leaves argv[0] empty and puts ARG[0] in argv[1],
    so analyze_round() and the compare step pass a placeholder ("bh-verify")
    before the mode; one word of plain prose after `python3 -c` in that
    position must not look like Python, hence the short docstring.

    Returns the exit status; every mode prints its result on stdout. Called
    both as a program (below) and inlined by analyze_round(), which tags the
    returned record with the round index.
    """
    if len(argv) < 4:
        print("usage: bh-verify analyze round BUILD_DIR | compare MERGED BASE",
              file=sys.stderr)
        return 2
    mode = argv[2]
    if mode == "round":
        record = round_record(argv[3])
        if record is None:
            record = {"error": "no readable meson test log",
                      "summary": {k: 0 for k in KINDS}, "tests": {}}
        print(json.dumps(record))
        return 0
    if mode == "compare":
        rounds = load_rounds(argv[3] if len(argv) > 3 else "")
        base = load_rounds(argv[4] if len(argv) > 4 else "")
        if not rounds:
            print("no merged-round records in " + (argv[3] if len(argv) > 3 else ""),
                  file=sys.stderr)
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
# The analyzer body (BH_ANALYZE) defines main(); it is handed to `python3 -c`
# with the mode and the build dir as ordinary arguments. `python3 - round DIR`
# was wrong twice over: with `-` Python reads the program from stdin, so
# `round` was taken as a script file name ("can't open file 'round'") and
# neither the mode nor the build dir ever reached main().
analyze_round() {
    local bdir=$1 run=$2
    # Only the definition is appended here: `BH_ANALYZE` ends with a blank
    # line, and an import after it would start a new top-level block.
    #
    # Invocation shape (checked against the running interpreter): pass the
    # operands as plain words, with NO '--' and no trailing placeholder.
    #   python3 -c PROG DIR RUN  ->  sys.argv == ['-c', DIR, RUN]
    # argv[0] is the literal '-c' and the operands start at argv[1], so the
    # build dir is sys.argv[1] and the run index sys.argv[2].
    #
    # A '--' is NOT harmless here: `python3 -c PROG -- DIR RUN` keeps it in
    # argv[1] (shifting DIR to argv[2]), and a bare trailing `--` with no
    # operand right after it collapses sys.argv to just ['-c', '--'] -- no
    # operands at all, which made the round record fail to read the build dir
    # (the round-2 finding "3/round.json": DIR resolved to the run number).
    # main() takes the mode at argv[2] and the operand at argv[3], so its
    # argument list is padded with one placeholder before 'round'.
    BH_ROUND_RUN=$run python3 -c "$BH_ANALYZE
import json

# main() returns the exit status and prints the record on stdout; the record
# is rebuilt from what it printed so the round index can be attached.
# sys is re-imported here on purpose: this driver code is appended to
# BH_ANALYZE's text and must not depend on what that text happens to import.
import io
import os
import sys
_buf = io.StringIO()
_stdout = sys.stdout
sys.stdout = _buf
_status = main(['bh-verify', 'bh-verify', 'round', sys.argv[1]])
sys.stdout = _stdout
# The record is cached next to the meson logs: a record that reaches this
# driver intact proves the round parsed, so nothing downstream has to parse
# the build dir again.
with open(sys.argv[1] + '/round.json', 'w', encoding='utf-8') as _fh:
    _fh.write(_buf.getvalue())
record = json.loads(_buf.getvalue())
record['run'] = int(os.environ['BH_ROUND_RUN'])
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
# The optional 13th argument is an error (see the header), and the 14th is a
# COMPARE error: set when the regression comparison could not run at all (its
# exit status or a missing output file), in which case the regressions file
# holds a fallback `[]` that must NOT be read as "no regressions": the record
# carries the error and is never verified. Thirteen fields are unpacked
# below; the call may pass eleven, twelve, or thirteen arguments and the
# padding inside the heredoc makes every shape land in the same positions.
# <setup_rc> is a comma-separated per-round list (like <runs_rc> and
# <compile_rc>): the record carries it as the per-round "setup_rc" array, and
# "setup_rcs" is kept as a compatibility alias for the same array, so a round
# that set up fine and a later one that did not are both recorded rather than
# only the last.
branch_record() {
    python3 - -- "$@" <<'PY'
import json
import os
import sys

# error is optional and always last, compare_error after it: 11, 12 or 13
# arguments arrive. `error` is set only when the branch never got as far as
# being merged (its ref is missing); `compare_error` is set when the merged
# branch's regression comparison could not run (see the call site).
#
# The call is `python3 - -- "$@" <<heredoc`. The `--` is required:
#   - it stops the interpreter scanning the branch name as an option, so a
#     branch that happens to start with '-' is still one positional word;
#   - under `python3 -`/`-c` the `--` is KEPT in argv (unlike the trailing
#     `--` form analyze_round() must avoid), so sys.argv is exactly
#     ['-', '--'] + $@ and the operands are sys.argv[2:].
# With an explicit slice and pad to 13 every call shape (11, 12 or 13 words)
# lands in the same positions; the last field (compare_error) is never
# dropped, which is the round-2 "off by one" finding. A call LONGER than
# thirteen words is not truncated either: the words beyond the thirteenth are
# collected in `extra` and reported in the record's "extra_args" field, so a
# caller that grows the argument list gets its words back instead of a silent
# drop the way the old `+= [""] * (13 - len)` + `[:13]` combination vanished
# them mid-slice. A change to the call pattern must update this slice -- the
# field positions below are the contract the caller relies on.
argv_tail = list(sys.argv[2:]) if sys.argv[1:2] == ["--"] else list(sys.argv[1:])
# Pad to 13 ONLY when short. The old `+= [""] * (13 - len(argv_tail))` was a
# no-op for longer calls (a negative repeat is empty) and the `[:13]` slice
# below then silently DROPPED the trailing words -- a caller that grew past
# thirteen would lose its last argument with no error. Pad to 13 when short.
# Words beyond the thirteenth are NOT truncated: they are collected in
# `extra` and reported in the record, so a caller that grew the argument list
# gets its extra words back instead of a silent drop (the old `+= [""] *
# (13 - len)` + `[:13]` combination vanished them mid-slice).
extra = argv_tail[13:] if len(argv_tail) > 13 else []
if len(argv_tail) < 13:
    argv_tail += [""] * (13 - len(argv_tail))
(branch, merged, head, merged_sha, runs_rc, compile_rc, setup_rc,
 rounds_path, reg_path, duration, scratch, error, compare_error) = (
    argv_tail[:13])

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
    # setup_rc mirrors runs/compile_rc: one entry per round, in round order.
    # It used to be the last round's scalar (a later green round hid an
    # earlier failed setup); setup_rcs is kept as a compatibility alias for
    # readers that learned that name. Both are the explicit ints(setup_rc)
    # conversion -- the same value the `setups`/verified block above uses --
    # so the per-round mapping is stated right here in the record.
    "setup_rc": ints(setup_rc),
    "setup_rcs": ints(setup_rc),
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
if extra:
    # Words the caller passed beyond the thirteenth positional field. Kept
    # here so nothing the caller sent is silently dropped; the record's
    # thirteen documented fields are unaffected.
    record["extra_args"] = extra
if error:
    record["error"] = error
if compare_error:
    record["error"] = record.get("error") or compare_error
print(json.dumps(record))
PY
}

OVERALL=0
export BH_BASE=$BASE

# compare_regressions <merged-rounds-file> <base-rounds-file> <out-dir>
# Runs the analyzer's `compare` mode and writes the result to stdout (the
# caller redirects it to <out-dir>/regressions.json). Exits 2 when the merged
# rounds file is missing, unreadable or empty (checked here, before the
# analyzer runs, so the caller gets a specific message instead of an empty
# result), when there are no readable merged-round records at all (a
# truncated or interrupted write), any other non-zero status when the
# comparison itself failed. The caller must NOT treat such a failure as
# "no regressions": a comparison that did not run cannot certify the branch,
# so the branch record is marked with an error and never verified.
compare_regressions() {
    local merged=$1 base=$2 out=$3
    local err="$out/regressions.err"
    # Validate the inputs BEFORE invoking the analyzer: load_rounds() returns
    # [] for a missing or unreadable file, so without this check the analyzer
    # runs, exits 2 with "no merged-round records" and writes nothing to
    # <out>/regressions.json. The caller then has to guess from an empty file
    # (the round-2 "doesn't validate merged rounds file existence" finding).
    # Each message is written TWICE: to the inherited stderr (so a direct
    # caller sees the reason) and into regressions.err (where the analyzer's
    # own stderr is redirected, and where the harness caller reads it -- see
    # the `[ -s "$BR_SCRATCH/regressions.err" ]` check). Writing only to one
    # of them left either the direct caller or the branch record without the
    # message. The analyzer's phrase "no merged-round records" is kept so the
    # documented message contract holds.
    if [ ! -e "$merged" ]; then
        printf 'no merged-round records: merged-rounds file is missing: %s\n' \
            "$merged" | tee "$err" >&2
        return 2
    fi
    if [ ! -r "$merged" ]; then
        printf 'no merged-round records: merged-rounds file is unreadable: %s\n' \
            "$merged" | tee "$err" >&2
        return 2
    fi
    if [ ! -s "$merged" ]; then
        printf 'no merged-round records: merged-rounds file is empty: %s\n' \
            "$merged" | tee "$err" >&2
        return 2
    fi
    # `python3 -c PROG ARG1 ARG2` yields sys.argv == ['-c', ARG1, ARG2]; the
    # analyzer reads the merged and base file names from argv[1] and argv[2].
    # No '--' here: a trailing `--` before the operands with nothing after it
    # collapses sys.argv (see analyze_round), so the plain form is used and a
    # leading-dash file name is not a case this harness produces.
    python3 -c "$BH_ANALYZE
import sys
sys.exit(main(['bh-verify', 'bh-verify', 'compare', sys.argv[1], sys.argv[2]]))" \
        "$merged" "$base" 2>"$err"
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
    "setup_rcs": [],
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
    compare_regressions "$BR_SCRATCH/rounds.json" \
        "$BR_SCRATCH/base-rounds.json" "$BR_SCRATCH" \
        >"$BR_SCRATCH/regressions.json" || compare_rc=$?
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
        "$(IFS=,; echo "${SETUP_RC[*]}")" \
        "$BR_SCRATCH/rounds.json" "$BR_SCRATCH/regressions.json" \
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
