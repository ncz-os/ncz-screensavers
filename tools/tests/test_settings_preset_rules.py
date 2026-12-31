"""The Settings app keeps the last choice between a scene and a preset with another scene."""
import pathlib
import shutil
import subprocess

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def test_settings_preset_rules(tmp_path):
    cxx = shutil.which("c++") or shutil.which("clang++") or shutil.which("g++")
    if not cxx:
        pytest.skip("no C++ compiler")
    exe = tmp_path / "rules"
    subprocess.run([cxx, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-o", exe,
                    ROOT / "tests/test_settings_preset_rules.cpp"], check=True)
    subprocess.run([exe], check=True)
