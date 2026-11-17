#!/usr/bin/env python3
"""check the screensaver unit's memory bound.

The the test host 7.3.0 boot OOM-killed the desktop at 26 h uptime: the saver grew
shmem until the kernel killed 46 processes, including singularity-desktop. The
savers are children of ncz-screensaver-idled, so a cgroup MemoryMax on that unit
bounds them all and turns an unbounded leak into a contained kill.

This test fails if the bound disappears, is malformed, or is so large that it
cannot contain anything.
"""
import pathlib
import re
import shutil
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[2]
UNIT = ROOT / "launcher" / "ncz-screensaver-idled.service"

MIN_MB = 256          # below this the saver cannot even warm up (measured ~112 MB)
MAX_MB = 2048         # above this the bound stops protecting the session


def unit_text():
    assert UNIT.is_file(), f"missing unit file: {UNIT}"
    return UNIT.read_text()


def size_mb(value):
    m = re.fullmatch(r"(\d+)([KMG])", value.strip())
    assert m, f"MemoryMax='{value}' is not a <N>K/M/G size"
    n, unit = int(m.group(1)), m.group(2)
    return n / 1024 if unit == "K" else n if unit == "M" else n * 1024


def test_unit_bounds_saver_memory():
    text = unit_text()
    found = re.findall(r"^MemoryMax=(\S+)$", text, re.M)
    assert len(found) == 1, f"expected exactly one MemoryMax=, found {found}"
    mb = size_mb(found[0])
    assert MIN_MB <= mb <= MAX_MB, f"MemoryMax={found[0]} ({mb:.0f} MB) outside {MIN_MB}..{MAX_MB} MB"


def test_unit_still_runs_the_daemon():
    text = unit_text()
    assert re.search(r"^ExecStart=/usr/libexec/ncz-screensaver-idled$", text, re.M), \
        "ExecStart must remain the idled daemon (the savers are its children)"


def test_bound_is_documented():
    """A bare limit invites deletion; the reason must be in the file."""
    text = unit_text()
    assert "OOM" in text or "oom" in text, "the MemoryMax carries no explanation"


def test_systemd_accepts_the_bound(tmp_path):
    """systemd's own parser must accept it: the regex above can pass a value
    systemd rejects (e.g. a unit suffix it does not know)."""
    analyze = shutil.which("systemd-analyze")
    if not analyze:
        import pytest
        pytest.skip("systemd-analyze not available")
    copy = tmp_path / "ncz-screensaver-idled.service"
    copy.write_text(unit_text())
    res = subprocess.run([analyze, "verify", str(copy)],
                         capture_output=True, text=True)
    out = res.stdout + res.stderr
    bad = [l for l in out.splitlines()
           if "memory" in l.lower() and ("invalid" in l.lower() or "ignoring" in l.lower())]
    assert not bad, "systemd rejected the memory bound: " + " | ".join(bad)
