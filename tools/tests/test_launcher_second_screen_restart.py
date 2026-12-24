# SPDX-License-Identifier: Apache-2.0
"""A second-screen helper that cannot be restarted is dropped, not fatal.

Run: python3 -m pytest tools/tests/test_launcher_second_screen_restart.py
"""

import importlib.machinery
import importlib.util
import pathlib
import time
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[2]


def load_launcher():
    loader = importlib.machinery.SourceFileLoader(
        "ncz_launcher_ss", str(ROOT / "launcher/ncz-screensaver")
    )
    spec = importlib.util.spec_from_loader("ncz_launcher_ss", loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


class Dead:
    def poll(self):
        return 1


def supervisor(mod, spawn):
    sup = mod.Supervisor.__new__(mod.Supervisor)
    sup.spawn = spawn
    sup.hive_guard = mock.Mock()
    sup.hive_guard.restricted.return_value = False
    sup.extras = [
        {
            "name": "HDMI-1",
            "role": "scene",
            "env": {},
            "binary": "/nonexistent",
            "proc": Dead(),
            "began": time.monotonic() - 1.0,
            "restarts": 0,
        }
    ]
    return sup


def test_restart_oserror_drops_the_helper(monkeypatch):
    mod = load_launcher()
    monkeypatch.setattr(mod, "log", lambda *_a, **_k: None)

    def boom(_binary, _env):
        raise OSError(2, "No such file or directory")

    sup = supervisor(mod, boom)
    assert sup.tend_extras() is False
    assert sup.extras[0]["proc"] is None
    assert sup.extras[0]["restarts"] == 1
    # A dropped helper is skipped on the next pass, never retried in a loop.
    assert sup.tend_extras() is False


def test_restart_success_replaces_the_process(monkeypatch):
    mod = load_launcher()
    monkeypatch.setattr(mod, "log", lambda *_a, **_k: None)
    new = object()
    sup = supervisor(mod, lambda _b, _e: new)
    assert sup.tend_extras() is False
    assert sup.extras[0]["proc"] is new


def test_restriction_preserves_the_restart_budget():
    mod = load_launcher()
    spawn = mock.Mock()
    sup = supervisor(mod, spawn)
    sup.hive_guard.restricted.return_value = True
    for _ in range(4):
        assert sup.tend_extras() is False
    assert sup.extras[0]["restarts"] == 0
    spawn.assert_not_called()

    sup.hive_guard.restricted.return_value = False
    assert sup.tend_extras() is False
    assert sup.extras[0]["restarts"] == 1
    spawn.assert_called_once_with("/nonexistent", {})
