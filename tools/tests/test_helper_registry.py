"""NCZ Helper's pure rules, compiled and run on the Mac."""

import pathlib
import subprocess
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HELPER = ROOT / "ports/ios/helper"

pytestmark = pytest.mark.skipif(sys.platform != "darwin", reason="needs the macOS SDK")


def build(tmp_path, name, *sources, frameworks):
    exe = tmp_path / name
    flags = [a for f in frameworks for a in ("-framework", f)]
    subprocess.run(
        ["clang", "-fobjc-arc", *map(str, sources), *flags, "-o", str(exe)], check=True
    )
    return exe


def test_registry(tmp_path):
    exe = build(
        tmp_path,
        "registry",
        ROOT / "ports/ios/tests/helper_registry_test.m",
        HELPER / "NCZRegistry.m",
        frameworks=["Foundation"],
    )
    app = tmp_path / "A.app"
    app.mkdir()
    out = subprocess.run([str(exe), str(app)], check=True, capture_output=True)
    assert out.stdout.strip() == b"ok"


def test_awake(tmp_path):
    exe = build(
        tmp_path,
        "awake",
        ROOT / "ports/ios/tests/helper_awake_test.m",
        frameworks=["Cocoa", "IOKit"],
    )
    subprocess.run([str(exe)], check=True)
