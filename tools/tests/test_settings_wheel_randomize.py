"""The Screensaver settings page and the launcher's reduce-motion answer."""

import importlib.machinery
import importlib.util
import pathlib
import re
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[2]
PAGE = (ROOT / "plugin/screensaver/screensaver.vala").read_text()


def launcher():
    loader = importlib.machinery.SourceFileLoader(
        "ncz_launcher", str(ROOT / "launcher/ncz-screensaver")
    )
    module = importlib.util.module_from_spec(importlib.util.spec_from_loader(loader.name, loader))
    loader.exec_module(module)
    return module


def test_every_slider_and_number_box_ignores_the_wheel():
    boxes = re.findall(r"(\w+) = new SpinRow \(", PAGE)
    assert boxes
    for name in boxes:
        assert f"ncz_ignore_wheel ({name}.spin_btn);" in PAGE
    assert PAGE.count("new Scale.with_range") == PAGE.count("ncz_ignore_wheel (scale);")


def test_randomize_offers_every_value_of_the_engine():
    values = re.search(r"RANDOMIZE_IDS = \{([^}]*)\}", PAGE).group(1)
    opts = (ROOT / "src/blackhole_opts.h").read_text()
    engine = re.search(r'\{"randomize", NCZ_OPT_ENUM,[^\n]*?"(off,[a-z,]+)"', opts).group(1)
    assert re.findall(r'"([a-z]+)"', values) == engine.split(",")


def test_launcher_reports_switched_off_animations(monkeypatch):
    module = launcher()
    answer = {"out": "false\n", "rc": 0}

    def run(cmd, **_kwargs):
        return subprocess.CompletedProcess(cmd, answer["rc"], answer["out"], "")

    monkeypatch.setattr(module.shutil, "which", lambda _name: "/usr/bin/gsettings")
    monkeypatch.setattr(module.subprocess, "run", run)
    assert module.desktop_animations_off() is True
    answer["out"] = "true\n"
    assert module.desktop_animations_off() is False
    answer.update(out="false\n", rc=1)
    assert module.desktop_animations_off() is False
