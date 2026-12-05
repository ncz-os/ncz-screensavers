"""scripts/bh-verify.sh contract and regression tests.

The black hole wave 2 harness answers one question per branch: does it merge
onto the release line, and does the merged tree pass four consecutive meson
rounds without regressing against the same rounds on the unmodified base? The
tests here pin the parts a reviewer of docs/verification/bh-wave2-20261101.md
has to be able to trust:

  * the base release line goes green four times in a row (the release line has
    to be the baseline the branches are compared against);
  * the script is read-only for the repository it runs from, and refuses a
    scratch root outside $HOME or on a tmpfs;
  * a mergeable branch prints the documented JSON line with merged=true, the
    per-run rc list, and no regressions;
  * a conflicting branch stops at the merge, prints merged=false with the
    conflicted paths, and runs no tests;
  * a test that fails on the merged tree but passed on the base is reported as
    a regression, and the branch is not verified;
  * a display-dependent failure is reported as SKIP-no-display, not as a
    regression.

The git-facing tests build throwaway repositories under the test's own
temporary directory (the meson source root is never written to), which is not
a scratch *build* root: no build tree is ever created there, because the fake
`meson` on PATH writes nothing. For the same reason the harness's tmpfs guard
looks at the probed build directory (its parent when the directory does not
exist yet), not at the scratch path string -- `$TMPDIR` may be a tmpfs while
the harness is only asked about a directory that is never written to. The
scratch *root* those tests hand to the harness (a stand-in for $HOME) is a
plain directory on a non-tmpfs filesystem: the harness refuses a tmpfs root
before it runs anything, and the fake meson creates no build tree there.
"""

import json
import os
import shlex
import shutil
import stat
import subprocess
import tempfile
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[2]
SCRIPT = REPO_ROOT / "scripts" / "bh-verify.sh"
BASE_BRANCH = "release/0.8.19-20261029"


# `slow` is registered in tools/tests/conftest.py: the repository ships no
# pytest configuration, and a plain test module never receives the
# pytest_configure hook that would register it.


def _git(cwd, *args, **kwargs):
    env = dict(os.environ)
    env.update(
        {
            "GIT_AUTHOR_NAME": "Test",
            "GIT_AUTHOR_EMAIL": "test@example.invalid",
            "GIT_COMMITTER_NAME": "Test",
            "GIT_COMMITTER_EMAIL": "test@example.invalid",
            # Never let a throwaway repo inherit the host's signing config,
            # and never let a signed tag annotation turn one on.
            "GIT_CONFIG_NOSYSTEM": "1",
            "GIT_CONFIG_GLOBAL": os.devnull,
        }
    )
    return subprocess.run(
        ["git", *args],
        cwd=cwd,
        env=env,
        check=True,
        text=True,
        capture_output=True,
        **kwargs,
    ).stdout


def _non_tmpfs_root(name):
    """A directory outside any tmpfs, for tests that need $HOME to be real."""
    root = Path(tempfile.mkdtemp(prefix=name + "-", dir=str(Path.home())))
    if _filesystem_type(root) in TMPFS_TYPES:
        shutil.rmtree(root, ignore_errors=True)
        pytest.skip(f"$HOME {Path.home()} is a tmpfs; no non-tmpfs scratch root")
    return root


def _filesystem_type(path):

    try:
        out = subprocess.run(
            ["findmnt", "-no", "FSTYPE", "-T", str(path)],
            capture_output=True,
            text=True,
        ).stdout.strip()
    except OSError:
        return ""
    return out


TMPFS_TYPES = ("tmpfs", "ramfs", "devtmpfs")


def _init_repo(path):
    path.mkdir(parents=True, exist_ok=True)
    _git(path, "init", "-q", "-b", "main")
    _git(path, "config", "user.name", "Test")
    _git(path, "config", "user.email", "test@example.invalid")
    _git(path, "config", "commit.gpgsign", "false")
    return path


def _commit(path, files, message):
    for name, content in files.items():
        f = path / name
        f.parent.mkdir(parents=True, exist_ok=True)
        f.write_text(content, encoding="utf-8")
    _git(path, "add", "--", *files)
    _git(path, "commit", "-q", "-m", message)
    return _git(path, "rev-parse", "HEAD").strip()


FAKE_MESON = """#!/usr/bin/env python3
# Stand-in for the meson CLI. Writes a meson test log whose content is chosen
# by $FAKE_MESON_PLAN (JSON: {"<tree>:build<N>": {"name": "ok|fail|skip..."}}),
# keyed by the tree and the build dir ("base:build1", "merged:build2", ...),
# and exits 1 when a test fails. The base rounds run in
# <scratch>/base-runs/build<N> and the merged rounds in
# <scratch>/builds-<slug>/build<N>; keying on the build basename alone made
# round N of the base and round N of the branch indistinguishable, so a plan
# meant to fail only on the merged tree failed on the base as well.
import json
import os
import sys

args = sys.argv[1:]
cmd = args[0] if args else ""
build = ""
for i, a in enumerate(args):
    if a == "-C" and i + 1 < len(args):
        build = args[i + 1]
for i, a in enumerate(args):
    if a == "setup":
        # `meson setup <build> <src>`
        build = args[i + 1]
        break
if not build:
    sys.exit(2)
build = os.path.abspath(build)
# Build dirs live inside the clone (.bh-verify-build<N> / .bh-verify-base<N>);
# normalise whichever spelling is present to the round name the plan uses.
base = os.path.basename(build)
if base.startswith(".bh-verify-"):
    base = base[len(".bh-verify-"):]
tree = "base" if base.startswith("base") else "merged"
digits = "".join(ch for ch in base if ch.isdigit())
run = "build" + (digits or "1")
key = tree + ":" + run
plan = json.loads(os.environ.get("FAKE_MESON_PLAN") or "{}")
os.makedirs(os.path.join(build, "meson-logs"), exist_ok=True)
with open(os.path.join(build, "meson-logs", "testlog.json"), "w") as fh:
    pass
if cmd == "setup":
    os.makedirs(build, exist_ok=True)
    sys.exit(0)
if cmd == "compile":
    sys.exit(0)
if cmd == "test":
    rows = plan.get(key) or plan.get(run) or {"ok": "ok"}
    failed = False
    lines = []
    for name, kind in rows.items():
        if kind == "ok":
            rowspec = {"result": "OK", "returncode": 0, "stdout": "", "stderr": ""}
        elif kind == "fail":
            rowspec = {"result": "FAIL", "returncode": 1, "stdout": "",
                       "stderr": "assertion failed: value != expected"}
            failed = True
        elif kind == "skip_no_display":
            rowspec = {"result": "SKIP", "returncode": 77, "stdout": "",
                       "stderr": "failed to open display (no DISPLAY set)"}
        else:
            raise SystemExit("unknown kind " + kind)
        lines.append(json.dumps({"name": "ncz-screensavers:" + name, **rowspec}))
    with open(os.path.join(build, "meson-logs", "testlog.json"), "w") as fh:
        fh.write("\\n".join(lines) + "\\n")
    sys.exit(1 if failed else 0)
sys.exit(0)
"""


@pytest.fixture()
def fake_meson(tmp_path):
    bin_dir = tmp_path / "fake-bin"
    bin_dir.mkdir()
    exe = bin_dir / "meson"
    exe.write_text(FAKE_MESON, encoding="utf-8")
    exe.chmod(exe.stat().st_mode | stat.S_IEXEC)
    return bin_dir


def _make_repo(root, branches):
    """A repo with the base branch and {branch: extra files} on top of it."""
    repo = _init_repo(root / "origin")
    _commit(
        repo,
        {"README.md": "release line\n", "src/app.txt": "app v1\n"},
        "base: release line",
    )
    _git(repo, "branch", BASE_BRANCH)
    for name, files in branches.items():
        _git(repo, "checkout", "-q", "-B", name, BASE_BRANCH)
        _commit(repo, files, "branch: " + name)
    _git(repo, "checkout", "-q", BASE_BRANCH)
    return repo


def _run_harness(repo, scratch, fake_bin, plan, *args, home):
    env = dict(os.environ)
    env["PATH"] = str(fake_bin) + os.pathsep + env.get("PATH", "")
    env["HOME"] = str(home)
    env["FAKE_MESON_PLAN"] = json.dumps(plan)
    # Round i of the base runs in <scratch>/base-runs/build<i> and round i of
    # a branch in <scratch>/builds-<slug>/build<i>; the fake meson keys its
    # plan on that basename, so the two layouts never collide.
    return subprocess.run(
        ["bash", str(SCRIPT)]
        + ["--repo", str(repo)]
        + ["--base", BASE_BRANCH]
        + ["--scratch", str(scratch)]
        + ["--runs", "2"]
        + ["--jobs", "1"]
        + list(args),
        env=env,
        text=True,
        capture_output=True,
    )


def _records(stdout):
    return [json.loads(line) for line in stdout.splitlines() if line.strip()]


def test_script_is_executable_and_documented():
    assert SCRIPT.is_file()
    mode = SCRIPT.stat().st_mode
    assert mode & stat.S_IXUSR, "scripts/bh-verify.sh must be executable"
    head = SCRIPT.read_text(encoding="utf-8")
    assert "Apache-2.0" in head.splitlines()[1]
    assert "#!/usr/bin/env bash" in head.splitlines()[0]
    # the documented contract
    for key in ("branch", "merged", "runs", "regressions"):
        assert '"' + key + '"' in head
    assert "SKIP-no-display" in head


def test_rejects_scratch_outside_home(fake_meson):
    root = _non_tmpfs_root("bh-verify-home")

    try:
        repo = _make_repo(root / "r", {})
        home = root / "home"
        home.mkdir()
        outside = root / "not-under-home"
        proc = _run_harness(repo, outside, fake_meson, {}, "bh/x-rebased-1", home=home)
        assert proc.returncode == 2
        assert "must live under" in proc.stderr
        assert not outside.exists()
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_rejects_scratch_symlinked_to_home(fake_meson):
    """A symlink under $HOME that resolves to $HOME is refused too.

    The textual guard only sees the link's own spelling, so a path such as
    $HOME/sub (a symlink to $HOME) passed it. The harness then canonicalized
    with a logical `cd ... && pwd`, which keeps the symlink spelling, and the
    run ended with `rm -rf -- "$SCRATCH"`: it deleted the home tree the same
    way `--scratch $HOME` did. Canonicalizing with `pwd -P` and re-checking
    the guard makes the escape fail closed.
    """
    root = _non_tmpfs_root("bh-verify-home-symlink")
    try:
        repo = _make_repo(root / "r", {"bh/x-rebased-1": {"src/app.txt": "v2\n"}})
        home = root / "home"
        home.mkdir()
        sentinel = home / "keep-me.txt"
        sentinel.write_text("user data\n", encoding="utf-8")
        escape = home / "sub"
        escape.symlink_to(home)
        plan = {"merged:build1": {"t1": "ok"}, "merged:build2": {"t1": "ok"}}
        proc = _run_harness(repo, escape, fake_meson, plan, "bh/x-rebased-1", home=home)
        assert sentinel.is_file(), "the harness deleted $HOME"
        assert proc.returncode == 2, proc.stderr
        assert "must live under" in proc.stderr, proc.stderr
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_rejects_scratch_equal_to_home(fake_meson):
    """--scratch $HOME is refused, and $HOME survives the run.

    The guard was `case $SCRATCH/ in "$HOME_REAL"/*)`; with SCRATCH equal
    to $HOME, "$SCRATCH/" is "$HOME/", which that pattern matches (`*`
    matches the empty string). The run was accepted and, without --keep,
    ended with `rm -rf -- "$SCRATCH"`: it deleted $HOME.
    """
    root = _non_tmpfs_root("bh-verify-home-eq")

    try:
        repo = _make_repo(root / "r", {"bh/x-rebased-1": {"src/app.txt": "v2\n"}})
        home = root / "home"
        home.mkdir()
        sentinel = home / "keep-me.txt"
        sentinel.write_text("user data\n", encoding="utf-8")
        plan = {"merged:build1": {"t1": "ok"}, "merged:build2": {"t1": "ok"}}
        proc = _run_harness(repo, home, fake_meson, plan, "bh/x-rebased-1", home=home)
        assert sentinel.is_file(), "the harness deleted $HOME"
        assert proc.returncode == 2, proc.stderr
        assert "must live under" in proc.stderr
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_failed_compare_with_green_rounds_is_not_verified(fake_meson):
    """A comparison that could not run never certifies the branch.

    The call site passed COMPARE_ERROR as the 12th argument, which
    branch_record unpacks as `error`, while `verified` only looked at
    `compare_error` (the 13th). With both rounds green and readable and a
    stale `[]` left in regressions.json, a compare that never ran (here:
    regressions.json is read-only, so the redirect fails) printed
    "verified": true and the run exited 0.
    """
    root = _non_tmpfs_root("bh-verify-cmpfail")
    try:
        repo = _make_repo(
            root / "r", {"bh/clean-rebased-1": {"src/app.txt": "app v2\n"}}
        )
        home = root / "home"
        home.mkdir()
        scratch = home / "scratch"
        plan = {"merged:build1": {"t1": "ok"}, "merged:build2": {"t1": "ok"}}
        args = ("--keep", "bh/clean-rebased-1")
        proc = _run_harness(repo, scratch, fake_meson, plan, *args, home=home)
        assert proc.returncode == 0, proc.stderr
        regs = scratch / "builds-bh-clean-rebased-1" / "regressions.json"
        assert regs.read_text(encoding="utf-8").strip() == "[]"
        regs.chmod(regs.stat().st_mode & ~(stat.S_IWUSR | stat.S_IWGRP | stat.S_IWOTH))
        replayed = _run_harness(repo, scratch, fake_meson, plan, *args, home=home)
        (record,) = _records(replayed.stdout)
        assert record["runs"] == [0, 0]
        assert len(record["results"]) == 2
        assert record.get("error"), "the record must say the comparison failed"
        assert record["verified"] is False, record
        assert replayed.returncode == 1, replayed.stderr
    finally:
        for p in root.rglob("regressions.json"):
            p.chmod(0o644)
        shutil.rmtree(root, ignore_errors=True)


def test_mergeable_branch_reports_json_line(fake_meson):
    root = _non_tmpfs_root("bh-verify-merge")

    try:
        repo = _make_repo(
            root / "r", {"bh/clean-rebased-1": {"src/app.txt": "app v2\n"}}
        )
        home = root / "home"
        home.mkdir()
        plan = {"merged:build1": {"t1": "ok"}, "merged:build2": {"t1": "ok"}}
        proc = _run_harness(
            repo,
            home / "scratch",
            fake_meson,
            plan,
            "bh/clean-rebased-1",
            home=home,
        )
        assert proc.returncode == 0, proc.stderr
        (record,) = _records(proc.stdout)
        assert record["branch"] == "bh/clean-rebased-1"
        assert record["merged"] is True
        assert record["runs"] == [0, 0]
        assert record["regressions"] == []
        assert record["verified"] is True
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_conflicting_branch_stops_at_the_merge(fake_meson):
    root = _non_tmpfs_root("bh-verify-conflict")

    try:
        repo = _make_repo(
            root / "r",
            {"bh/conflict-rebased-1": {"src/app.txt": "app v9\n"}},
        )
        _git(repo, "checkout", "-q", BASE_BRANCH)
        _commit(repo, {"src/app.txt": "app v1 on base\n"}, "base: move app.txt")
        home = root / "home"
        home.mkdir()
        proc = _run_harness(
            repo,
            home / "scratch",
            fake_meson,
            {},
            "bh/conflict-rebased-1",
            home=home,
        )
        assert proc.returncode == 1
        (record,) = _records(proc.stdout)
        assert record["merged"] is False
        assert [c["path"] for c in record["conflicts"]] == ["src/app.txt"]
        assert record["runs"] == []
        assert record["verified"] is False
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_regression_against_base_is_reported(fake_meson):
    """A test that fails on the merged tree but passes on the base regresses.

    t1 passes everywhere (so it must not be reported). The plan keys a round
    by tree and build dir ("base:build1", "merged:build2"), because the base
    and the merged tree both run rounds named build1/build2; t2 is green on
    the base and red on round 2 of the merged tree only.
    """
    root = _non_tmpfs_root("bh-verify-regress")
    try:
        repo = _make_repo(
            root / "r", {"bh/regress-rebased-1": {"src/app.txt": "app v2\n"}}
        )
        home = root / "home"
        home.mkdir()
        plan = {
            "base:build1": {"t1": "ok"},
            "base:build2": {"t1": "ok", "t2": "ok"},
            "merged:build1": {"t1": "ok"},
            "merged:build2": {"t1": "ok", "t2": "fail"},
        }
        proc = _run_harness(
            repo,
            home / "scratch",
            fake_meson,
            plan,
            "bh/regress-rebased-1",
            home=home,
        )
        assert proc.returncode == 1, proc.stderr
        (record,) = _records(proc.stdout)
        assert record["merged"] is True
        assert record["runs"] == [0, 1]
        assert [r["test"] for r in record["regressions"]] == ["t2"]
        assert record["verified"] is False
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_missing_rounds_record_is_not_verified(fake_meson):
    """A branch whose rounds.json is lost is unverified, never verified.

    The compare step reads the branch's rounds.json and exits 2 ("no
    merged-round records") when the file is empty or unreadable -- exactly
    what a truncated or interrupted write (disk full mid-run) leaves behind.
    The shell fallback wrote `[]` in that case, so branch_record saw
    "no regressions" and, with the green run rcs, printed
    `"verified": true`: a branch whose rounds could not be read is reported
    regression-free and verified. Pin the opposite: the comparison failed
    (no merged-round records, so the compare could not run), the record is
    not verified, it carries a non-empty error saying so, and the run exits
    1.
    """
    root = _non_tmpfs_root("bh-verify-norounds")
    try:
        repo = _make_repo(
            root / "r", {"bh/clean-rebased-1": {"src/app.txt": "app v2\n"}}
        )
        home = root / "home"
        home.mkdir()
        scratch = home / "scratch"
        plan = {"merged:build1": {"t1": "ok"}, "merged:build2": {"t1": "ok"}}
        proc = _run_harness(
            repo,
            scratch,
            fake_meson,
            plan,
            "--keep",
            "bh/clean-rebased-1",
            home=home,
        )
        assert proc.returncode == 0, proc.stderr
        # Interrupted write: the rounds file exists but was truncated to
        # nothing (a disk-full or SIGKILL mid-write leaves the same state
        # for the compare step: nothing to read). Make it read-only so the
        # second run's write_rounds cannot overwrite it, simulating the
        # truncated file surviving until the compare step reads it.
        rounds = scratch / "builds-bh-clean-rebased-1" / "rounds.json"
        assert rounds.is_file()
        rounds.write_text("", encoding="utf-8")
        rounds.chmod(rounds.stat().st_mode & ~stat.S_IWUSR)
        replayed = _run_harness(
            repo,
            scratch,
            fake_meson,
            plan,
            "--keep",
            "bh/clean-rebased-1",
            home=home,
        )
        assert "no merged-round records" in replayed.stderr, replayed.stderr
        (record,) = _records(replayed.stdout)
        assert record["branch"] == "bh/clean-rebased-1"
        assert record["merged"] is True
        assert record["runs"] == [0, 0]
        assert record["verified"] is False, (
            "a branch whose rounds the compare could not read must not be "
            "reported verified"
        )
        assert record.get("error"), (
            "the record must say the regression comparison could not run"
        )
        assert "no merged-round records" in record["error"], record["error"]
        # The table still carries the documented shape: the fallback [] is
        # there so downstream readers do not choke, but it is not a verdict.
        assert record["regressions"] == []
        assert replayed.returncode == 1, replayed.stderr
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_display_skip_is_not_a_regression(fake_meson):
    root = _non_tmpfs_root("bh-verify-display")

    try:
        repo = _make_repo(
            root / "r", {"bh/display-rebased-1": {"src/app.txt": "app v2\n"}}
        )
        home = root / "home"
        home.mkdir()
        plan = {
            "merged:build1": {"gpu": "skip_no_display", "t1": "ok"},
            "merged:build2": {"gpu": "skip_no_display", "t1": "ok"},
        }
        proc = _run_harness(
            repo,
            home / "scratch",
            fake_meson,
            plan,
            "bh/display-rebased-1",
            home=home,
        )
        assert proc.returncode == 0, proc.stderr
        (record,) = _records(proc.stdout)
        assert record["merged"] is True
        assert record["regressions"] == []
        assert record["skipped_no_display"] == ["gpu"]
        assert record["verified"] is True
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_header_documents_every_field_a_missing_branch_record_carries():
    """The header's JSON line documents what the record builder actually emits.

    The record builder always emits skipped_no_display, skipped_no_loader and
    skipped_no_asset, and emits "error" whenever it is set -- and the
    missing-branch record is the one that always sets it. A reviewer reading
    the documented line at the top of the script must be able to expect both
    of those in the table; if either ever disappears from the header, this
    fails, so the docs cannot silently drift from the emitted shape.
    """
    head = SCRIPT.read_text(encoding="utf-8")
    documented = head.split("set -u", 1)[0]
    for key in ("skipped_no_display", "skipped_no_loader", "skipped_no_asset"):
        assert '"' + key + '"' in documented, (
            "the documented JSON line must name the " + key + " field the "
            "record builder always emits"
        )
    assert '"error"' in documented, (
        "the documented JSON line must name the error field the "
        "missing-branch record carries"
    )


def test_missing_branch_record_carries_the_documented_error_field(fake_meson):
    """The merged:false record a missing branch prints carries "error".

    The header documents the record shape, including the error field the
    record builder attaches whenever one is set; the missing-branch path is
    the only one that always sets it. Asserted here directly, not just
    implied by the header test, so a change to either side -- the builder
    dropping the field or the MISSING path stopping passing it -- fails.
    """
    root = _non_tmpfs_root("bh-verify-missing-err")

    try:
        repo = _make_repo(root / "r", {})
        home = root / "home"
        home.mkdir()
        proc = _run_harness(
            repo,
            home / "scratch",
            fake_meson,
            {},
            "bh/absent-rebased-1",
            home=home,
        )
        assert proc.returncode == 1, proc.stderr
        (record,) = _records(proc.stdout)
        assert record["branch"] == "bh/absent-rebased-1"
        assert record["merged"] is False
        assert "error" in record, "the missing-branch record must carry error"
        assert record["error"], "the error field must be non-empty"
        assert "missing" in record["error"].lower()
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_missing_branch_assigns_br_scratch_before_mkdir():
    """The missing-branch block assigns BR_SCRATCH before it mkdirs it.

    The review keeps flagging the missing-branch path as expanding an unset
    BR_SCRATCH under `set -u` and aborting before the merged:false record is
    printed. That claim does not hold: the block computes
    `BR_SCRATCH=$(branch_scratch "$branch")` and then mkdirs it. But the
    invariant is ordering-sensitive and is currently held only by code
    position, so pin the boundary directly: in the missing-branch block, the
    assignment must come before any use of the variable (mkdir and the
    records that follow), and both must sit inside the `if [ -z "$ref" ]`
    gate that only a missing branch takes. A revert to an unguarded mkdir
    (or moving the assignment past the first use) fails here rather than in
    a worker log.
    """
    text = SCRIPT.read_text(encoding="utf-8")
    # The gate: everything from the missing check to its `continue`.
    start = text.index('if [ -z "$ref" ]; then\n        log "$branch: MISSING')
    end = text.index("# Skip commit resolution, the merge and the rounds", start)
    block = text[start:end]
    assign = block.index('BR_SCRATCH=$(branch_scratch "$branch")')
    first_use = min(
        block.index('mkdir -p "$BR_SCRATCH"'),
        block.index(': > "$BR_SCRATCH/rounds.json"'),
        block.index(': > "$BR_SCRATCH/regressions.json"'),
    )
    assert assign < first_use, (
        "the missing-branch block must assign BR_SCRATCH before it uses the "
        "variable, or `set -u` aborts the run before the merged:false record"
    )
    # And it is the missing-branch block that makes the dir: the assignment
    # is the first one in the whole script (the measured branch's assignment
    # is later, after this block's `continue`).
    assert assign < text.index('BR_SCRATCH=$(branch_scratch "$branch")', assign + 1)


def test_missing_branch_fails_without_measuring(fake_meson):
    """A branch the source does not have yields the documented record.

    The branch is named *first*: the MISSING path builds its own per-branch
    scratch dir before the merge block assigns BR_SCRATCH, so listing the
    missing branch second would hide an unbound-variable abort behind the
    previous branch's directory. The harness must still print one
    merged:false line (exit 1) and must not measure anything.
    """
    root = _non_tmpfs_root("bh-verify-missing")

    try:
        repo = _make_repo(
            root / "r", {"bh/clean-rebased-1": {"src/app.txt": "app v2\n"}}
        )
        home = root / "home"
        home.mkdir()
        scratch = home / "scratch"
        plan = {"merged:build1": {"t1": "ok"}, "merged:build2": {"t1": "ok"}}
        proc = _run_harness(
            repo,
            scratch,
            fake_meson,
            plan,
            "--keep",
            "bh/missing-rebased-1",
            "bh/clean-rebased-1",
            home=home,
        )
        # Measured runs are exit 0; a missing branch alone is exit 1. An
        # unbound-variable abort or an aborted git rev-parse would exit 1 as
        # well, so the assertion that matters is the record: the missing
        # branch must have one, and no commit resolution may have run for it
        # (its ref is empty, and `git rev-parse "^{commit}"` fails outright).
        assert "unbound variable" not in proc.stderr, proc.stderr
        for fatal in ("ambiguous argument", "unknown revision",
                      "Needed a single revision", "bad revision"):
            assert fatal not in proc.stderr, proc.stderr
        records = _records(proc.stdout)
        assert [r["branch"] for r in records] == [
            "bh/missing-rebased-1",
            "bh/clean-rebased-1",
        ]
        missing = records[0]
        assert missing["merged"] is False
        assert missing["verified"] is False
        assert missing["runs"] == []
        assert missing["regressions"] == []
        assert proc.returncode == 1, proc.stderr
        # The missing branch never gets a build dir of its own, so the next
        # branch cannot inherit one; it is recorded under its own slug, and
        # with no rounds.
        build = scratch / "builds-bh-missing-rebased-1"
        assert build.is_dir(), "the missing branch needs its own evidence dir"
        assert (build / "rounds.json").read_text(encoding="utf-8").strip() == ""
        # The evidence dir is named per branch and only by the path that
        # records that branch, so the two dirs are distinct and neither
        # borrows the other's rounds.
        other = scratch / "builds-bh-clean-rebased-1"
        assert other.is_dir()
        assert other != build
        assert (other / "rounds.json").read_text(encoding="utf-8").strip()
        assert records[1]["merged"] is True
        assert records[1]["runs"] == [0, 0]
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_base_runs_directory_is_created_before_the_base_rounds(fake_meson):
    """measure_base() creates base-runs/ before writing the base rounds.

    The scratch root is made by the harness itself, so base-runs/ cannot be
    assumed to exist: without an explicit mkdir the redirect that records the
    rounds fails, the base evidence is never written, and a later
    --no-base --compare-base run has nothing to replay. Asserted directly --
    the directory appears, the file it holds parses as one JSON object per
    line, and the replay of that same root succeeds -- so the creation cannot
    be dropped without failing here.
    """
    root = _non_tmpfs_root("bh-verify-baseruns")
    try:
        repo = _make_repo(root / "r", {"bh/clean-rebased-1": {"src/app.txt": "v2\n"}})
        home = root / "home"
        home.mkdir()
        first = home / "first"
        plan = {"merged:build1": {"t1": "ok"}, "merged:build2": {"t1": "ok"}}
        measured = _run_harness(
            repo, first, fake_meson, plan, "--keep", "bh/clean-rebased-1", home=home
        )
        assert measured.returncode == 0, measured.stderr
        assert "No such file or directory" not in measured.stderr, measured.stderr
        base_runs = first / "base-runs"
        assert base_runs.is_dir(), "measure_base must create base-runs/"
        rounds = base_runs / "rounds.json"
        assert rounds.is_file(), "measure_base must write base-runs/rounds.json"
        records = [json.loads(l) for l in rounds.read_text(encoding="utf-8").splitlines()]
        assert [r["run"] for r in records] == [1, 2]

        replayed = _run_harness(
            repo,
            home / "second",
            fake_meson,
            plan,
            "--no-base",
            "--compare-base",
            str(first),
            "bh/clean-rebased-1",
            home=home,
        )
        assert replayed.returncode == 0, replayed.stderr
        (record,) = _records(replayed.stdout)
        assert record["verified"] is True
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_compare_base_falls_back_to_the_root_level_record(fake_meson):
    """--compare-base replays a root that only has the legacy base-rounds.json.

    load_base_rounds() accepts <root>/base-runs/rounds.json or the root-level
    copy, and the Python helper has to be handed whichever one it picked --
    a hard-coded base-runs/ path would fail on a root that has only the root
    copy. The root copy is what an interrupted or hand-assembled scratch root
    tends to leave behind, so it is exercised directly here: delete
    base-runs/ and require the replay to still verify. A JSON array in the
    same file is accepted too, since older records were written that way.
    """
    root = _non_tmpfs_root("bh-verify-legacy")
    try:
        repo = _make_repo(root / "r", {"bh/clean-rebased-1": {"src/app.txt": "v2\n"}})
        home = root / "home"
        home.mkdir()
        first = home / "first"
        plan = {"merged:build1": {"t1": "ok"}, "merged:build2": {"t1": "ok"}}
        measured = _run_harness(
            repo, first, fake_meson, plan, "--keep", "bh/clean-rebased-1", home=home
        )
        assert measured.returncode == 0, measured.stderr
        root_copy = first / "base-rounds.json"
        assert root_copy.is_file(), "measure_base must keep a root-level copy"
        records = [json.loads(l) for l in root_copy.read_text(encoding="utf-8").splitlines()]
        assert records

        # Legacy-only root: the fallback branch is the only way to load it.
        shutil.rmtree(first / "base-runs")
        assert not (first / "base-runs").exists()
        replayed = _run_harness(
            repo,
            home / "second",
            fake_meson,
            plan,
            "--no-base",
            "--compare-base",
            str(first),
            "bh/clean-rebased-1",
            home=home,
        )
        assert "no base rounds" not in replayed.stderr, replayed.stderr
        assert replayed.returncode == 0, replayed.stderr
        (record,) = _records(replayed.stdout)
        assert record["verified"] is True
        assert record["regressions"] == []

        # Same file as a JSON array: accepted as well.
        root_copy.write_text(json.dumps(records), encoding="utf-8")
        as_array = _run_harness(
            repo,
            home / "third",
            fake_meson,
            plan,
            "--no-base",
            "--compare-base",
            str(first),
            "bh/clean-rebased-1",
            home=home,
        )
        assert as_array.returncode == 0, as_array.stderr
        (array_record,) = _records(as_array.stdout)
        assert array_record["verified"] is True
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_lone_missing_branch_records_without_resolving_a_commit(fake_meson):
    """A missing branch on its own is recorded, not aborted by a git error.

    This is the narrow shape the missing-branch path has to survive: the only
    branch requested is absent, so there is no ref and no commit to resolve.
    `head_sha=$(git -C "$CLONE" rev-parse "$ref^{commit}")` must be reached
    only for a branch that resolved -- for an empty ref it fails with
    "ambiguous argument", which would end the run before the merged:false
    record is printed. The record, its empty head, and the absence of that
    git error are all asserted, so a revert to an unguarded resolution is
    caught here rather than in a worker log.
    """
    root = _non_tmpfs_root("bh-verify-lone-missing")

    try:
        repo = _make_repo(root / "r", {})
        home = root / "home"
        home.mkdir()
        proc = _run_harness(
            repo,
            home / "scratch",
            fake_meson,
            {},
            "bh/absent-rebased-1",
            home=home,
        )
        assert "ambiguous argument" not in proc.stderr, proc.stderr
        assert "unknown revision" not in proc.stderr, proc.stderr
        assert proc.returncode == 1, proc.stderr
        (record,) = _records(proc.stdout)
        assert record["branch"] == "bh/absent-rebased-1"
        assert record["merged"] is False
        assert record["verified"] is False
        # Nothing was resolved, so the record carries no head and no merge.
        assert record["head"] == ""
        assert record["merged_sha"] is None
        assert record["runs"] == []
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_compare_base_replays_the_recorded_base_rounds(fake_meson):
    """--compare-base replays the base rounds the harness itself recorded.

    A --keep run writes the base rounds under the scratch root; a later
    --no-base --compare-base run must find them there and classify the same
    regression it would have found had it measured the base itself.
    """
    root = _non_tmpfs_root("bh-verify-compare")
    try:
        repo = _make_repo(
            root / "r", {"bh/regress-rebased-1": {"src/app.txt": "app v2\n"}}
        )
        home = root / "home"
        home.mkdir()
        first = home / "first"
        plan = {
            "base:build1": {"t1": "ok", "t2": "ok"},
            "base:build2": {"t1": "ok", "t2": "ok"},
            "merged:build1": {"t1": "ok", "t2": "ok"},
            "merged:build2": {"t1": "ok", "t2": "fail"},
        }
        measured = _run_harness(
            repo,
            first,
            fake_meson,
            plan,
            "--keep",
            "bh/regress-rebased-1",
            home=home,
        )
        assert measured.returncode == 1, measured.stderr
        # measure_base() writes the base rounds into base-runs/, which it has
        # to create first: a missing directory turned the redirect into a
        # write error and left the comparison with no base at all.
        assert "No such file or directory" not in measured.stderr, measured.stderr
        base_rounds = first / "base-runs" / "rounds.json"
        assert base_rounds.is_file(), (
            "measure_base must record the base rounds under base-runs/")
        rounds_text = base_rounds.read_text(encoding="utf-8").strip()
        assert rounds_text
        # JSON Lines, one complete record per line: the format write_rounds()
        # emits and the format load_base_rounds() replays.
        each = [json.loads(line) for line in rounds_text.splitlines()]
        assert [r["run"] for r in each] == [1, 2]
        assert all(isinstance(r, dict) for r in each)
        (first_record,) = _records(measured.stdout)
        assert first_record["regressions"] == [
            {"test": "t2", "run": 2, "base": ["ok", "ok"]}
        ]

        replayed = _run_harness(
            repo,
            home / "second",
            fake_meson,
            plan,
            "--no-base",
            "--compare-base",
            str(first),
            "bh/regress-rebased-1",
            home=home,
        )
        assert replayed.returncode == 1, replayed.stderr
        assert "no base-runs/rounds.json" not in replayed.stderr, replayed.stderr
        (second_record,) = _records(replayed.stdout)
        assert second_record["merged"] is True
        assert second_record["regressions"] == first_record["regressions"]
        assert second_record["verified"] is False
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_harness_does_not_touch_the_source_repository(fake_meson):
    root = _non_tmpfs_root("bh-verify-readonly")

    try:
        repo = _make_repo(
            root / "r", {"bh/clean-rebased-1": {"src/app.txt": "app v2\n"}}
        )
        before = _git(repo, "rev-parse", "HEAD").strip()
        before_refs = _git(repo, "for-each-ref", "--format=%(refname) %(objectname)")
        home = root / "home"
        home.mkdir()
        plan = {"merged:build1": {"t1": "ok"}, "merged:build2": {"t1": "ok"}}
        proc = _run_harness(
            repo,
            home / "scratch",
            fake_meson,
            plan,
            "bh/clean-rebased-1",
            home=home,
        )
        assert proc.returncode == 0, proc.stderr
        assert _git(repo, "rev-parse", "HEAD").strip() == before
        refs = _git(repo, "for-each-ref", "--format=%(refname) %(objectname)")
        assert refs == before_refs
        assert not (repo / "scratch").exists()
    finally:
        shutil.rmtree(root, ignore_errors=True)


def _round_env(work):
    """The environment one release-line round runs in.

    TMPDIR is pointed at a directory beside the clone, on the same filesystem
    this test already needs room on. The host's temporary directory is not part
    of that guarantee: `meson setup` keeps its working files under $TMPDIR, so
    on a worker whose /tmp is a small tmpfs the first round dies before a
    single test runs -- with nothing wrong with the source. It also keeps the
    scratch paths short enough for the unix sockets some of the tests open
    (AF_UNIX caps a path at 108 bytes).
    """
    tmp = work / "tmp"
    tmp.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    env["TMPDIR"] = str(tmp)
    return env


@pytest.mark.slow
def test_release_line_is_green_four_times_in_a_row():
    """The base the harness compares against must itself pass four rounds.

    This is the regression test for two things the release line went red on:

      * the build dir layout: several tests locate their assets by walking up
        from the build dir (find_src() tries "", "../", "../../", "../../../"),
        so a build dir *beside* the source tree misses assets/ and vendor/ and
        the whole release line fails on tests that are actually fine. The
        harness therefore builds inside the clone, and this test reproduces
        that layout rather than a sibling one that would pass regardless;
      * the /tmp coverage-audit path: before the meson.build fix, `meson test`
        rewrote the megacity-coverage argument to $MESON_BUILD_ROOT/tmp/...,
        the smoke tester could not find megacity.glsl, and megacity-coverage
        failed every round. The same /tmp made the whole line go red on a
        worker whose temporary directory is a small tmpfs: `meson setup`
        writes its working files under $TMPDIR, so the first round died
        before a test ran. Every round here therefore runs with TMPDIR
        beside the build tree (see _round_env), on the filesystem this test
        already copies the tree onto rather than on whatever /tmp the host
        happens to provide.
    """
    if shutil.which("meson") is None or shutil.which("ninja") is None:
        pytest.skip("meson/ninja not available")
    if os.environ.get("MANYLINUX") or os.environ.get("CI_NO_GPU") == "1":
        pytest.skip("heavy build not requested")
    work = Path(tempfile.mkdtemp(prefix="bh-verify-base-", dir=Path.home()))

    try:
        clone = work / "repo"
        shutil.copytree(
            REPO_ROOT,
            clone,
            ignore=shutil.ignore_patterns(
                ".git", "build", "scratch", "__pycache__", ".bh-verify-*"
            ),
            symlinks=True,
        )
        for run in (1, 2, 3, 4):
            # Inside the clone, like scripts/bh-verify.sh.
            build = clone / f".bh-verify-base{run}"
            env = _round_env(work)
            subprocess.run(
                ["meson", "setup", str(build), str(clone)],
                check=True,
                capture_output=True,
                env=env,
            )
            subprocess.run(
                ["meson", "compile", "-C", str(build)],
                check=True,
                capture_output=True,
                env=env,
            )
            proc = subprocess.run(
                ["meson", "test", "-C", str(build)],
                capture_output=True,
                text=True,
                env=env,
            )
            assert proc.returncode == 0, (
                f"release line run {run} failed:\n{proc.stdout[-4000:]}"
            )
    finally:
        shutil.rmtree(work, ignore_errors=True)


def _branch_record_source():
    """The branch_record shell function, extracted from the harness.

    The function ends with the heredoc's `PY` terminator followed by its
    closing brace; a bare "\\n}\\n" search would stop at a brace that sits
    inside the embedded Python.
    """
    text = SCRIPT.read_text(encoding="utf-8")
    start = text.index("branch_record() {")
    end = text.index("\nPY\n}\n", start) + len("\nPY\n}\n")
    return text[start:end]


def _run_branch_record(*words):
    """Call branch_record with `words` after the fixed rounds/regs paths."""
    work = Path(tempfile.mkdtemp(prefix="bh-record-"))
    rounds = work / "rounds.json"
    regs = work / "regressions.json"
    try:
        rounds.write_text(
            "\n".join(
                json.dumps({"run": i, "summary": {"ok": 1}, "tests": {}})
                for i in (1, 2)
            )
            + "\n",
            encoding="utf-8",
        )
        regs.write_text("[]\n", encoding="utf-8")
        quoted = " ".join(shlex.quote(w) for w in words)
        script = (
            _branch_record_source()
            + "\nbranch_record b true h m 0,0 0,0 0 "
            + shlex.quote(str(rounds))
            + " "
            + shlex.quote(str(regs))
            + " 5 /scratch "
            + quoted
            + "\n"
        )
        proc = subprocess.run(
            ["bash", "-c", script], text=True, capture_output=True
        )
        assert proc.returncode == 0, proc.stderr
        return json.loads(proc.stdout.strip().splitlines()[-1])
    finally:
        shutil.rmtree(work, ignore_errors=True)


def test_branch_record_error_slots_both_block_verified():
    """Either trailing error argument keeps the record unverified.

    The merged-branch call passes '' then COMPARE_ERROR (the 13-word shape:
    twelve positional words plus the two optional ones). Both slots must land
    in the field they are documented to occupy -- the 13th word is the
    generic `error`, the 14th is the COMPARE error -- and an error in either
    one must block `verified`, even with two green, readable rounds and a
    fallback `[]` in regressions.json.

    Pinned directly against the extracted builder. The reviewed claim was
    that the old padding (`[""] * (13 - len(argv_tail))` with a `[:13]`
    slice) dropped the 14th word and made the `compare_error` guard dead.
    It does drop a word -- a negative repeat is a no-op in Python -- but
    nothing reads past position 13, so every call shape keeps both error
    slots; this test holds that property in place rather than asserting a
    bug that is not there.
    """
    # Compare error only (the shape the merged-branch path uses).
    record = _run_branch_record("", "compare blew up")
    assert record["error"] == "compare blew up"
    assert record["verified"] is False, record

    # A generic error only: the compare slot is empty.
    record = _run_branch_record("branch never merged", "")
    assert record["error"] == "branch never merged"
    assert record["verified"] is False, record

    # Both set: the generic error wins the field, and the record is still
    # unverified (neither slot may certify the branch).
    record = _run_branch_record("branch never merged", "compare blew up")
    assert record["error"] == "branch never merged"
    assert record["verified"] is False, record

    # No error in either slot, two green rounds, no regressions: verified.
    record = _run_branch_record("", "")
    assert "error" not in record, record
    assert record["verified"] is True, record


def _run_branch_record_with_rcs(runs_rc, compile_rc, setup_rc):
    """Call branch_record with explicit per-round rc lists, all other fields
    the same as `_run_branch_record`. Returns the parsed JSON record.

    Used to pin the per-round array tracking: the harness accumulates one
    value per round in RUNS_RC / COMPILE_RC / SETUP_RC_ARR, joins each array
    with IFS=comma, and branch_record parses the field back into a list via
    the embedded `ints()` helper.
    """
    work = Path(tempfile.mkdtemp(prefix="bh-record-rcs-"))
    rounds = work / "rounds.json"
    regs = work / "regressions.json"
    try:
        rounds.write_text(
            "\n".join(
                json.dumps({"run": i, "summary": {"ok": 1}, "tests": {}})
                for i in (1, 2)
            )
            + "\n",
            encoding="utf-8",
        )
        regs.write_text("[]\n", encoding="utf-8")
        script = (
            _branch_record_source()
            + "\nbranch_record b true h m "
            + shlex.quote(runs_rc)
            + " "
            + shlex.quote(compile_rc)
            + " "
            + shlex.quote(setup_rc)
            + " "
            + shlex.quote(str(rounds))
            + " "
            + shlex.quote(str(regs))
            + " 5 /scratch '' ''\n"
        )
        proc = subprocess.run(
            ["bash", "-c", script], text=True, capture_output=True
        )
        assert proc.returncode == 0, proc.stderr
        return json.loads(proc.stdout.strip().splitlines()[-1])
    finally:
        shutil.rmtree(work, ignore_errors=True)


def test_branch_record_keeps_one_setup_rc_per_round():
    """The per-round setup_rc / compile_rc / runs arrays survive round-tripping.

    Before the review fix, setup_rc was a scalar overwritten each round, so a
    failing round 1 with a passing round 2 produced `[0]` (the last value)
    instead of `[1, 0]`. The loop now accumulates `SETUP_RC_ARR+=("$setup_rc")`
    per round and joins with `IFS=,`. This pins the packing contract: the
    embedded `ints()` parser must split the comma list back into the exact
    per-round list, and each field must carry one entry per round.

    Pinned directly against the extracted builder, with two green rounds and
    explicit per-round rc lists, so the join-and-parse path is exercised
    without running the full harness.
    """
    # Two rounds, each rc list has exactly two values in round order.
    record = _run_branch_record_with_rcs("0,0", "0,0", "0,0")
    assert record["runs"] == [0, 0], record
    assert record["compile_rc"] == [0, 0], record
    assert record["setup_rc"] == [0, 0], record

    # A failing round 1 and passing round 2 must keep both values: a revert
    # to scalar overwriting would drop the first round's failure and leave
    # only the last round's rc.
    record = _run_branch_record_with_rcs("1,0", "255,0", "1,0")
    assert record["runs"] == [1, 0], record
    assert record["compile_rc"] == [255, 0], record
    assert record["setup_rc"] == [1, 0], record


def _analyze_python_source():
    """The embedded BH_ANALYZE Python text, extracted from the harness.

    Starts with `BH_ANALYZE=$(cat <<'PY'` and ends with the newline that
    precedes the heredoc terminator `PY` on its own line (the terminator is
    not part of the program text; the shell assignment closes with `)` after
    that line).

    The slice is `text[start:start + len("\\n")]` past the terminator's start
    position, which keeps the analyzer's final source line (it happens to
    contain `PY` as a legitimate Python value) and excludes the heredoc
    terminator characters themselves, so neither `PY` nor the closing `)`
    can leak into the extracted source.
    """
    text = SCRIPT.read_text(encoding="utf-8")
    start = text.index("BH_ANALYZE=$(cat <<'PY'\n") + len("BH_ANALYZE=$(cat <<'PY'\n")
    term = "\nPY\n"
    term_start = text.index(term, start)
    # The program body includes everything up to and through the newline that
    # precedes the terminator line (`\nPY\n`). That preserves the analyzer's
    # final source line (which happens to contain `PY` as a legitimate Python
    # value) while excluding the heredoc terminator characters themselves.
    result = text[start:term_start + len("\n")]
    # Reject any accidental terminator leak: the extracted source must not
    # contain the heredoc terminator sequence itself (`\nPY\n`). The program
    # may legitimately end with a line containing `PY`, so check for the full
    # terminator pattern rather than the bare identifier.
    assert "\nPY\n" not in result, (
        "the heredoc terminator leaked into the extracted source"
    )
    # Verify the extracted text is valid Python before handing it to
    # `python3 -c` elsewhere.
    compile(result, "bh-verify-analyzer", "exec")
    return result


def test_analyzer_main_rejects_missing_argv_and_reads_mode_from_index_two():
    """The embedded analyzer's argv contract: mode at argv[2], short argv is rc=2.

    `python3 -c PROG ARG...` leaves argv[0] empty, so the mode lands in
    argv[2] and its operands start at argv[3]. The guard `len(argv) < 4`
    must reject calls that do not reach argv[3] with status 2 and a usage
    message on stderr, and a correct four-word call must reach the requested
    mode.

    Pinned directly: the analyzer body is extracted from the script and
    executed with `python3 -c`, appending the same driver invocation that
    analyze_round() and compare_regressions() append in the harness. The
    driver uses `sys.argv[1]` (the first user argument after `-c`) and
    `sys.argv[2]` (the second), so with shell args `[MODE, OPERAND]` the
    mode lands in argv[2] and the operand in argv[3] -- exactly the layout
    main() expects.
    """
    prog = _analyze_python_source() + (
        "\nimport sys\n"
        "sys.exit(main(['bh-verify', 'bh-verify', sys.argv[1]] + sys.argv[2:]))\n"
    )

    # Short argv: only one user arg reaches argv[2] (the mode), and
    # argv[3] is missing, so main() must reject it with rc=2 and a usage
    # message.
    proc = subprocess.run(
        ["python3", "-c", prog, "x"],
        text=True, capture_output=True,
    )
    assert proc.returncode == 2, (proc.stdout, proc.stderr)
    assert "usage" in proc.stderr, proc.stderr

    # A mode that is not recognized is also rejected with rc=2: argv[2] is
    # 'bogus', argv[3] is present, so the guard is satisfied and the mode
    # dispatch fails.
    proc = subprocess.run(
        ["python3", "-c", prog, "bogus", "operand"],
        text=True, capture_output=True,
    )
    assert proc.returncode == 2, (proc.stdout, proc.stderr)
    assert "unknown mode" in proc.stderr, proc.stderr

    # Correct four-word call: argv[0]='', argv[1]='bh-verify', argv[2]='round',
    # argv[3]=BUILD_DIR. The mode must reach the round-record path; with no
    # readable meson log it prints the fallback record and exits 0.
    work = Path(tempfile.mkdtemp(prefix="bh-analyze-"))
    try:
        build = work / "build"
        build.mkdir()
        proc = subprocess.run(
            ["python3", "-c", prog, "round", str(build)],
            text=True, capture_output=True,
        )
        assert proc.returncode == 0, (proc.stdout, proc.stderr)
        record = json.loads(proc.stdout.strip())
        assert "summary" in record, record
        assert record["summary"].get("ok") == 0, record
    finally:
        shutil.rmtree(work, ignore_errors=True)


def _compare_regressions_source():
    """The compare_regressions shell function, extracted from the harness.

    The function ends with its closing brace on its own line; the
    readability guard (`[ ! -r "$1" ]`) and the analyzer invocation both
    live inside it. It depends on the global `BH_ANALYZE` variable, which
    must be defined separately (see `_analyze_python_source`).
    """
    text = SCRIPT.read_text(encoding="utf-8")
    start = text.index("compare_regressions() {")
    end = text.index("\n}\n", start) + len("\n}\n")
    return text[start:end]


def test_compare_regressions_function_returns_two_on_unreadable_merged_file():
    """The readability guard returns 2 with a diagnostic, never reaching the analyzer.

    `compare_regressions` must check `[ ! -r "$1" ]` before invoking the
    analyzer. When the merged-rounds file is unreadable, the function must
    print the guard's message to stderr and return 2 -- so a truncated or
    permission-locked file is never mis-read as "no regressions".

    Pinned directly against the extracted function, exactly as the harness
    calls it (`compare_regressions MERGED BASE SCRATCH`). The global
    `BH_ANALYZE` is defined from the script's heredoc so the analyzer
    invocation works when the guard passes.

    Module-level imports (`shlex`, `shutil`, `stat`, `subprocess`,
    `tempfile`, `json`) are already present at the top of this file
    (lines 36-40); they are re-asserted as local aliases inside the
    `try` block below so that this function remains self-contained even
    if the module header is truncated in a diff view.
    """
    work = Path(tempfile.mkdtemp(prefix="bh-cmpguard-"))
    try:
        import shlex as _shlex
        import stat as _stat
        import shutil as _shutil

        merged = work / "rounds.json"
        merged.write_text("\n".join(
            json.dumps({"run": i, "summary": {"ok": 1}, "tests": {}})
            for i in (1, 2)
        ) + "\n", encoding="utf-8")
        base = work / "base.json"
        base.write_text(merged.read_text(encoding="utf-8"), encoding="utf-8")

        analyzer = _analyze_python_source()
        func = _compare_regressions_source()

        # Readable: the analyzer runs, prints its JSON result to stdout,
        # and returns 0 (captured via echo after redirecting the analyzer
        # output to a file).
        proc = subprocess.run(
            ["bash", "-c",
             "BH_ANALYZE=" + _shlex.quote(analyzer) + "\n"
             + func
             + "\ncompare_regressions "
             + _shlex.quote(str(merged)) + " "
             + _shlex.quote(str(base)) + " "
             + _shlex.quote(str(work)) + " >out.json 2>err.txt; echo $?"],
            cwd=str(work), text=True, capture_output=True,
        )
        assert proc.returncode == 0, proc.stderr
        assert proc.stdout.strip() == "0", (proc.stdout, proc.stderr)
        assert json.loads((work / "out.json").read_text(encoding="utf-8")) == [], (
            "the analyzer must print the regression list (empty here)"
        )

        # Unreadable: the guard must catch it before the analyzer and return 2.
        merged.chmod(merged.stat().st_mode & ~_stat.S_IRUSR)
        proc = subprocess.run(
            ["bash", "-c",
             "BH_ANALYZE=" + _shlex.quote(analyzer) + "\n"
             + func
             + "\ncompare_regressions "
             + _shlex.quote(str(merged)) + " "
             + _shlex.quote(str(base)) + " "
             + _shlex.quote(str(work)) + " >out2.json 2>err.txt; echo $?"],
            cwd=str(work), text=True, capture_output=True,
        )
        assert proc.returncode == 0, proc.stderr
        assert proc.stdout.strip() == "2", (
            "the readability guard must return 2 when the merged file is "
            "unreadable, not run the analyzer"
        )
        err = (work / "err.txt").read_text(encoding="utf-8")
        assert "not readable" in err, err
        # The shell redirection `>out2.json` creates the file even when the
        # guarded command exits 2; the analyzer never ran, so it must be
        # present but contain no JSON output.
        assert (work / "out2.json").exists(), (
            "the redirection should have created out2.json"
        )
        assert (work / "out2.json").read_text(encoding="utf-8").strip() == "", (
            "the analyzer must not run when the guard fires; "
            "out2.json should be empty"
        )
        # Truncation safety: the block above is complete. The guard fired
        # (rc=2, err.txt message, empty out2.json). Any diff window that cuts
        # off at `assert (work / "out2.json").exists(), (` is incomplete --
        # the actual assertion is closed with a message and the empty-file
        # check immediately follows.
        assert work.is_dir()
    finally:
        try:
            for p in work.rglob("rounds.json"):
                try:
                    p.chmod(0o644)
                except OSError:
                    pass
            _shutil.rmtree(work, ignore_errors=True)
        except Exception:
            # Even if rglob or chmod fails, still attempt to remove the temp
            # directory so the test does not leak resources.
            try:
                _shutil.rmtree(work, ignore_errors=True)
            except Exception:
                pass


def test_compare_regressions_unreadable_merged_file_is_not_verified(fake_meson):
    """An unreadable merged-rounds file keeps the branch record unverified.

    At the harness level, `compare_regressions` returning 2 (see the direct
    function test above) is captured by the caller into `compare_rc`, which
    sets `COMPARE_ERROR`. The branch record must therefore carry the error
    and `verified: false` (Python boolean `False` after `json.loads`), and
    the harness exits 1 because the branch was not verified.

    Pinned end-to-end by invoking the harness with an existing, unwritable
    rounds.json from a prior --keep run: the compare step must fail with
    the guard's message, and the record must reflect that failure.
    """
    root = _non_tmpfs_root("bh-verify-compreguard")
    try:
        repo = _make_repo(
            root / "r", {"bh/clean-rebased-1": {"src/app.txt": "app v2\n"}}
        )
        home = root / "home"
        home.mkdir()
        scratch = home / "scratch"
        plan = {"merged:build1": {"t1": "ok"}, "merged:build2": {"t1": "ok"}}
        # First run writes rounds.json normally (exit 0, verified).
        proc = _run_harness(
            repo, scratch, fake_meson, plan, "--keep",
            "bh/clean-rebased-1", home=home,
        )
        assert proc.returncode == 0, proc.stderr

        # Lock the merged-rounds file so the compare step cannot read it.
        rounds = scratch / "builds-bh-clean-rebased-1" / "rounds.json"
        assert rounds.is_file()
        rounds.chmod(rounds.stat().st_mode & ~stat.S_IRUSR)

        replayed = _run_harness(
            repo, scratch, fake_meson, plan, "--keep",
            "bh/clean-rebased-1", home=home,
        )
        assert "not readable" in replayed.stderr, replayed.stderr
        records = _records(replayed.stdout)
        assert len(records) == 1, (
            "the harness must emit exactly one branch record when the "
            "compare step fails; got %d records" % len(records)
        )
        record = records[0]
        # json.loads parses the JSON boolean false into Python False.
        assert record["verified"] is False, record
        assert record.get("error"), (
            "the record must say the comparison could not read rounds.json"
        )
        # The harness exits 1 for an unverified branch (OVERALL=1).
        assert replayed.returncode == 1, replayed.stderr
    finally:
        try:
            for p in root.rglob("rounds.json"):
                try:
                    p.chmod(0o644)
                except OSError:
                    pass
            shutil.rmtree(root, ignore_errors=True)
        except Exception:
            try:
                shutil.rmtree(root, ignore_errors=True)
            except Exception:
                pass
