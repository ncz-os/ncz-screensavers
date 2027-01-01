#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Hive worker safety, preferences, palette, and live lock-feed transitions.
import importlib.machinery
import importlib.util
import io
import os
import signal
import subprocess
import sys
import tempfile
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
LAUNCHER = REPO / "launcher" / "ncz-screensaver"
FEED = REPO / "launcher" / "ncz-screensaver-feed"
IDLED = REPO / "launcher" / "ncz-screensaver-idled.c"

os.environ["NCZ_SCREENSAVER_LAUNCHER"] = str(LAUNCHER)

def _load(name, path):
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    spec = importlib.util.spec_from_loader(name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod

launcher = _load("ncz_launcher_hive", LAUNCHER)
feed = _load("ncz_feed_hive", FEED)

failed = 0
checks = 0

def check(name, cond):
    global failed, checks
    checks += 1
    print(("  PASS: " if cond else "  FAIL: ") + name)
    if not cond:
        failed += 1

HIVE = "hive_shm"
STATUS = "hive-status"
ORDINARY = "blackhole_gles3"

with tempfile.TemporaryDirectory() as td, mock.patch.dict(os.environ, {
    "NCZ_HIVE_RUNTIME_DIR": td, "NCZ_HIVE_NO_SYSTEMCTL": "1",
}):
    for name in ("hive-build-busy", "hive-claimed-job", "hive-worker-busy"):
        marker = Path(td) / name
        marker.touch()
        check(f"worker guard sees {name}", not launcher.hive_markers_clear())
        marker.unlink()
    check("worker guard reads a clear configured directory", launcher.hive_markers_clear())
    guard = launcher.HiveGuard()
    check("worker status unavailable forces software", guard.wait_initial())
    guard.close()

for label, impl in (("launcher", launcher), ("feed", feed)):
    for restricted, policy, expected in (
        (True, "auto", HIVE), (True, "always", HIVE), (True, "off", STATUS),
        (False, "auto", ORDINARY), (False, "always", HIVE), (False, "off", ORDINARY),
        (True, "invalid", HIVE),
    ):
        with mock.patch.dict(os.environ, {"NCZ_HIVE_SAVER_POLICY": policy}):
            got = impl.hive_prefer_saver(ORDINARY, {}, restricted)
            check(f"{label}: restricted={restricted} policy={policy} selects {expected}",
                  got == expected)

with mock.patch.dict(os.environ, {"NCZ_SAVER_PREF": "auto"}):
    os.environ.pop("NCZ_HIVE_SAVER_POLICY", None)
    check("dedicated Hive setting takes priority over the legacy preference",
          launcher.hive_policy({"hive-saver-policy": "always"}) == "always")
    check("legacy preference still applies without a dedicated setting",
          launcher.hive_policy() == "auto")

with tempfile.TemporaryDirectory() as td:
    shim = Path(td) / "systemctl"
    with mock.patch.dict(os.environ, {"PATH": f"{td}:{os.environ['PATH']}",
                                   "NCZ_HIVE_RUNTIME_DIR": td}):
        for status, expected in (
            ("LoadState=loaded\nActiveState=active", True),
            ("LoadState=loaded\nActiveState=activating", True),
            ("LoadState=not-found\nActiveState=inactive", False),
            ("LoadState=loaded\nActiveState=inactive", False),
            ("", True),
        ):
            shim.write_text(f"#!/bin/sh\nprintf '%b\\n' '{status}'\n")
            shim.chmod(0o755)
            guard = launcher.HiveGuard()
            check(f"systemd state {status!r}: restricted={expected}", guard.wait_initial() == expected)
            guard.close()

# ---- policy and palette inherited from the idle daemon ------------------
idled_src = IDLED.read_text()
blk_start = idled_src.index("static const char *hive_saver_policy")
blk_end = idled_src.index("static char **build_lock_argv", blk_start)
block = idled_src[blk_start:blk_end]
harness = """#include <glib.h>
#include <stdio.h>
#include <string.h>
struct idled_settings {
    char *hive_saver_policy;
    char *hive_saver_palette;
};
struct idled_state { struct idled_settings cur_settings; };
""" + block + r"""
int main(int argc, char **argv) {
    if (argc != 3) return 2;
    struct idled_state st = {.cur_settings = {argv[1], argv[2]}};
    char **env = hive_child_env(&st);
    printf("%s %s %s\n", g_environ_getenv(env, "NCZ_HIVE_SAVER_POLICY"),
           g_environ_getenv(env, "NCZ_HIVE_PALETTE"),
           g_environ_getenv(env, "NCZ_SAVER_PREF") ? "present" : "absent");
    g_strfreev(env);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as td:
    src = Path(td) / "harness.c"
    exe = Path(td) / "harness"
    src.write_text(harness)
    flags = subprocess.check_output(["pkg-config", "--cflags", "--libs", "glib-2.0"],
                                    text=True).split()
    subprocess.run(["gcc", "-std=gnu11", "-o", str(exe), str(src), *flags], check=True)

    # Detect a subprocess even if it exits quickly enough to hide the delay.
    stub = Path(td) / "systemctl"
    called = Path(td) / "systemctl-called"
    stub.write_text('#!/bin/sh\ntouch "$HIVE_TEST_CALLED"\n')
    stub.chmod(0o755)
    env = dict(os.environ, PATH=f"{td}:{os.environ['PATH']}", HIVE_TEST_CALLED=str(called),
               NCZ_HIVE_RUNTIME_DIR=td)
    for var in ("NCZ_HIVE_NO_SYSTEMCTL", "NCZ_HIVE_SAVER_POLICY",
                "NCZ_SAVER_PREF", "NCZ_HIVE_PALETTE"):
        env.pop(var, None)
    for palette in ("color", "", "unknown"):
        got = subprocess.check_output([str(exe), "auto", palette], env=env, text=True)
        check(f"idled: palette {palette!r} resolves to color", got.strip() == "auto color absent")
    for policy in ("auto", "off", "always"):
        got = subprocess.check_output([str(exe), policy, "amber"], env=env, text=True)
        check(f"idled: passes through {policy} and palette without setting a preference",
              got.strip() == f"{policy} amber absent")
    check("idled: child environment never invokes systemctl", not called.exists())
    got = subprocess.check_output([str(exe), "", "amber"],
                                  env=dict(env, NCZ_SAVER_PREF=" off ", NCZ_HIVE_PALETTE="mono"),
                                  text=True)
    check("idled: resolves inherited policy and palette overrides", got.strip() == "off mono absent")
    got = subprocess.check_output([str(exe), "always", "amber"],
                                  env=dict(env, NCZ_SAVER_PREF="auto"), text=True)
    check("idled: dedicated Hive setting takes priority over the legacy preference",
          got.strip() == "always amber absent")

# ---- the palette key ----------------------------------------------------
# hive-saver-palette: color (default), phosphor, amber or mono; an unknown value
# or a typo falls back to color rather than leaving the screen unreadable.
for pal in ("color", "phosphor", "amber", "mono"):
    os.environ["NCZ_HIVE_PALETTE"] = pal
    for label, impl in (("launcher", launcher), ("feed", feed)):
        check(f"{label}: NCZ_HIVE_PALETTE={pal} is honoured",
              impl.hive_palette({}) == pal)
    check(f"launcher: settings hive-saver-palette={pal}",
          (os.environ.pop("NCZ_HIVE_PALETTE", None) or True) and
          launcher.hive_palette({"hive-saver-palette": pal}) == pal)
os.environ.pop("NCZ_HIVE_PALETTE", None)
for label, impl in (("launcher", launcher), ("feed", feed)):
    check(f"{label}: no palette set -> color",
          impl.hive_palette({}) == "color")
    check(f"{label}: unknown palette -> color",
          impl.hive_palette({"hive-saver-palette": "neon"}) == "color")
os.environ["NCZ_HIVE_PALETTE"] = "neon"
for label, impl in (("launcher", launcher), ("feed", feed)):
    check(f"{label}: unknown NCZ_HIVE_PALETTE falls back to the settings key",
          impl.hive_palette({"hive-saver-palette": "amber"}) == "amber")
    check(f"{label}: unknown NCZ_HIVE_PALETTE with no settings -> color",
          impl.hive_palette({}) == "color")
os.environ.pop("NCZ_HIVE_PALETTE", None)
check("launcher: empty settings -> color", launcher.hive_palette(None) == "color")

# The schema ships the key with the four choices and color as default.
schema = (REPO / "config" / "dev.ncz.screensaver.gschema.xml").read_text()
check("schema: hive-saver-palette key present", 'name="hive-saver-palette"' in schema)
for v in ("color", "phosphor", "amber", "mono"):
    check(f"schema: choice {v} present", f'<choice value="{v}"/>' in schema)
check("schema: palette default is color",
      "<default>'color'</default>" in schema)

# The palette reaches the saver: build_child_env sets NCZ_HIVE_PALETTE for
# hive_shm only, from the settings key or the environment.
os.environ.pop("NCZ_HIVE_PALETTE", None)
env = launcher.build_child_env(HIVE, {"hive-saver-palette": "amber"}, base_env={})
check("launcher: hive_shm child gets NCZ_HIVE_PALETTE=amber",
      env.get("NCZ_HIVE_PALETTE") == "amber")
env = launcher.build_child_env("blackhole_gles3", {"hive-saver-palette": "amber"}, base_env={})
check("launcher: other hacks do not get NCZ_HIVE_PALETTE",
      "NCZ_HIVE_PALETTE" not in env)
os.environ["NCZ_HIVE_PALETTE"] = "mono"
env = launcher.build_child_env(HIVE, {"hive-saver-palette": "amber"}, base_env={})
check("launcher: NCZ_HIVE_PALETTE env wins over settings",
      env.get("NCZ_HIVE_PALETTE") == "mono")
os.environ.pop("NCZ_HIVE_PALETTE", None)


# ---- explicit selection and the worker guard ----------------------------
import argparse as _argparse


class _PickStub:
    pick = launcher.Supervisor.pick
    _pick_mode = launcher.Supervisor._pick_mode

    def __init__(self, hack, settings):
        self.args = _argparse.Namespace(hack=hack, option=None)
        self.settings = settings
        self.catalog = [{"id": ORDINARY}]
        self.mode = "one" if hack else "random"
        self.hive_guard = launcher.HiveGuard()
        self.failures = launcher.Failures()
        self.last_hack = None
        self.playlist_index = 0

    def installed(self, ids):
        return list(ids)


_SET = {"mode": "random", "random-hacks": [], "hack-id": "blackhole_gles3",
        "hive-saver-policy": "always"}
with tempfile.TemporaryDirectory() as td, mock.patch.dict(os.environ, {
    "NCZ_HIVE_RUNTIME_DIR": td, "NCZ_HIVE_SAVER_POLICY": "always", "NCZ_HIVE_NO_SYSTEMCTL": "1",
}):
    os.environ.pop("NCZ_SAVER_PREF", None)
    (Path(td) / "hive-build-busy").write_text("")
    check("launcher: worker guard replaces --hack under always policy",
          _PickStub("amber_gles3", _SET).pick() == HIVE)
    os.environ["NCZ_HIVE_SAVER_POLICY"] = "auto"
    check("launcher: worker guard replaces --hack under auto policy",
          _PickStub("amber_gles3", _SET).pick() == HIVE)
    check("launcher: legacy Hive id selects the software renderer",
          _PickStub("hive_gles3", _SET).pick() == HIVE)
    # Without --hack the rule still applies: the mode pick is overridden.
    check("launcher: without --hack the Hive rule still applies",
          _PickStub(None, _SET).pick() == HIVE)

# Every queried GL state value is restored verbatim; a zero-valued enum such
# as GL_ZERO must not be mistaken for an unset sentinel.
hud_src = (REPO / "src/hive_hud.c").read_text()
for call in ("glBlendFunc((GLenum)prev_src, (GLenum)prev_dst)",
             "glBlendEquation((GLenum)prev_eq)",
             "glActiveTexture((GLenum)prev_unit)"):
    check(f"hud: restores queried state verbatim: {call}", hud_src.count(call) == 1)

# The seat model join writes into seat-sized buffers; a null capacity must
# not dereference out before checking it.
bus_src = (REPO / "src/hive_bus.c").read_text()
check("bus: model_join guards a null capacity", "if (!cap) return;" in bus_src)

# ---- a running saver is replaced when the rule starts to apply ----------
# Feed.hive_recheck runs every few seconds: a saver already on screen when a
# worker becomes active must be switched to the Hive screen, and switched back
# once the worker is gone (only when the rule forced the switch).
class _R:
    def __init__(self, hack, index):
        self.index = index
        self.hack_id = hack
        self.restarts = 3
        self.started = 0

    def signal_group(self, sig):
        self.last_signal = sig

    def start(self):
        self.started += 1
        return True


class _FeedStub:
    hive_recheck = feed.Feed.hive_recheck
    hive_wanted = feed.Feed.hive_wanted
    arm_rotation = feed.Feed.arm_rotation
    _switch_renderer = feed.Feed._switch_renderer
    _switch_all = feed.Feed._switch_all
    _start_renderer = feed.Feed._start_renderer
    schedule_restart = feed.Feed.schedule_restart
    do_rotation = feed.Feed.do_rotation
    data_role = feed.Feed.data_role
    primary_index = 0
    bh_session = "test"

    def __init__(self, hacks):
        self.outputs = [_R(hack, i) for i, hack in enumerate(hacks)]
        self.restart_queue = []
        self.restart_at = {}
        self.awaiting = None
        self.settings = {"hive-saver-policy": "auto", "mode": "playlist",
                         "cycle-delay": 60, "playlist": [ORDINARY, "amber_gles3"]}
        self.hive_forced = None
        self.ordinary_hacks = None
        self.hive_guard = SimpleNamespace(probe=None, restricted=lambda: not launcher.hive_markers_clear())
        self.paused = False
        self.frozen = self.freeze = False
        self.running = True
        self.selector = feed._Selector(self.settings, [])
        self.selector.installed = list
        self.arm_rotation()


with tempfile.TemporaryDirectory() as td, mock.patch.dict(os.environ, {
    "NCZ_HIVE_RUNTIME_DIR": td, "NCZ_HIVE_NO_SYSTEMCTL": "1",
}):
    os.environ.pop("NCZ_HIVE_SAVER_POLICY", None)
    os.environ.pop("NCZ_SAVER_PREF", None)
    picks = [ORDINARY, "amber_gles3"]
    f = _FeedStub(picks)
    f.selector.playlist_index = len(picks)
    deadline = f.rotate_at
    f.hive_recheck()
    check("feed recheck: idle host leaves both savers alone",
          all(r.started == 0 for r in f.outputs))
    marker = Path(td) / "hive-build-busy"
    for _ in range(3):
        marker.touch()
        f.hive_recheck()
        check("feed recheck: worker starting switches every output to Hive",
              all(r.hack_id == HIVE and r.restarts == 0 for r in f.outputs))
        starts = [r.started for r in f.outputs]
        f.hive_recheck()
        check("feed recheck: steady worker does not restart renderers",
              [r.started for r in f.outputs] == starts)
        marker.unlink()
        f.hive_recheck()
        check("feed recheck: each output returns to its previous saver",
              [r.hack_id for r in f.outputs] == picks)
    check("feed recheck: worker flapping preserves playlist and rotation deadline",
          f.rotate_at == deadline and f.selector.playlist_index == len(picks))
    f.do_rotation()
    check("feed rotation: scheduled rotation consumes the next playlist entry",
          all(r.hack_id == ORDINARY for r in f.outputs) and f.selector.playlist_index == 3)

    g = _FeedStub([HIVE, ORDINARY])
    g.outputs[0].start = mock.Mock(return_value=False)
    g.do_rotation()
    check("feed rotation: a missing renderer retries without ending the feed",
          g.running and g.restart_queue == [g.outputs[0]]
          and g.outputs[0].restarts == 1 and g.outputs[1].started == 1)
    g.outputs[0].start.return_value = True
    g.do_rotation()
    check("feed rotation: the next pick replaces the failed renderer and cancels its retry",
          g.running and not g.restart_queue and not g.restart_at
          and all(r.hack_id == "amber_gles3" for r in g.outputs))

    g = _FeedStub([ORDINARY, ORDINARY])
    g.frozen = g.freeze = g.hold_ok = True
    g.freeze_at = g.frames_sent = 1
    g.connect_lock = g.read_welcome = mock.Mock()
    g.pump_lock = mock.Mock(side_effect=lambda: setattr(g, "running", False))

    def frozen_tick(timeout):
        marker.touch()
        # Let the loop stop even if a regression leaves the feed frozen.
        if g.sel.select.call_count > 1:
            g.running = False
        return []

    g.sel = SimpleNamespace(select=mock.Mock(side_effect=frozen_tick))
    feed.Feed.run(g)
    check("feed loop: a new worker wakes a feed that entered HOLD",
          not g.frozen and all(r.hack_id == HIVE for r in g.outputs)
          and g.pump_lock.call_count == 1)
    marker.unlink()

    g = _FeedStub([ORDINARY])
    g.frozen = True
    g.hive_guard.probe = object()
    g.connect_lock = g.read_welcome = mock.Mock()

    def pending_tick(timeout):
        g.running = False
        return []

    g.sel = SimpleNamespace(select=mock.Mock(side_effect=pending_tick))
    feed.Feed.run(g)
    check("feed loop checks a pending probe before its deadline during HOLD",
          g.sel.select.call_args.args[0] < launcher.HIVE_PROBE_TIMEOUT)

    marker.touch()
    f.hive_recheck()
    f.rotate_at = feed.time.monotonic() - 1
    starts = [r.started for r in f.outputs]
    marker.unlink()
    f.hive_recheck()
    check("feed recheck: an overdue rotation runs once when the worker clears",
          all(r.hack_id == "amber_gles3" for r in f.outputs)
          and [r.started for r in f.outputs] == [n + 1 for n in starts]
          and f.selector.playlist_index == 4 and f.rotate_at > deadline)

    g = _FeedStub([HIVE, ORDINARY])
    marker.touch()
    g.hive_recheck()
    marker.unlink()
    g.hive_recheck()
    check("feed recheck: an output already showing Hive retains its child",
          g.outputs[0].hack_id == HIVE and g.outputs[0].started == 0)

    g = _FeedStub([HIVE, HIVE])
    g.hive_forced, g.rotate_at = HIVE, 0.0
    g.hive_recheck()
    check("feed recheck: startup on Hive picks ordinary savers once",
          [r.hack_id for r in g.outputs] == picks and g.selector.playlist_index == 2
          and g.rotate_at > 0)

    # Slow unit queries keep the software fallback through reaping and retry.
    os.environ.pop("NCZ_HIVE_NO_SYSTEMCTL")
    inactive = b"LoadState=loaded\nActiveState=inactive\n"
    initial = mock.Mock(stdout=io.BytesIO(inactive))
    initial.poll.return_value = 0
    pending, late, fresh = [mock.Mock(stdout=io.BytesIO(inactive)) for _ in range(3)]
    for probe in (pending, late, fresh):
        probe.poll.return_value = None
    g = _FeedStub([ORDINARY])
    g.hive_guard = feed.LAUNCHER.HiveGuard()
    probes = [initial, pending, late, fresh, OSError("unexpected redundant probe")]
    with mock.patch.object(feed.subprocess, "Popen", side_effect=probes) as spawn, \
            mock.patch.object(feed.time, "monotonic") as clock:
        clock.return_value = 8.0
        check("feed probe: starts without waiting and selects software",
              g.hive_wanted() == HIVE and spawn.call_count == 1)
        clock.return_value = 8.25
        check("feed probe: a timely inactive result permits ordinary savers",
              g.hive_wanted() is None)
        spawn.reset_mock()
        clock.return_value = 10.0
        check("feed probe: an inactive result remains valid during the refresh",
              g.hive_wanted() is None and spawn.call_count == 1)
        clock.return_value = 10.5
        check("feed probe: pending probe does not block or overlap",
              g.hive_wanted() is None and spawn.call_count == 1 and not pending.kill.called)
        clock.return_value = 11.25
        check("feed probe: timeout keeps software", g.hive_wanted() == HIVE and pending.kill.called)
        clock.return_value = 11.375
        check("feed probe: an unreaped timeout stays restricted without a second kill",
              g.hive_wanted() == HIVE and pending.kill.call_count == 1 and spawn.call_count == 1)
        pending.poll.return_value = -signal.SIGKILL
        clock.return_value = 11.5
        check("feed probe: reaps without restarting during the retry delay",
              g.hive_wanted() == HIVE and pending.stdout.closed and spawn.call_count == 1)
        clock.return_value = 12.25
        check("feed probe: retries in software after the delay",
              g.hive_wanted() == HIVE and spawn.call_count == 2)
        late.poll.return_value = 0
        clock.return_value = 13.5
        check("feed probe: a late inactive result keeps software and delays the next retry",
              g.hive_wanted() == HIVE and late.stdout.closed and spawn.call_count == 2)
        clock.return_value = 14.5
        check("feed probe: software remains selected while the fresh probe is pending",
              g.hive_wanted() == HIVE and spawn.call_count == 3)
        fresh.poll.return_value = 0
        clock.return_value = 14.75
        check("feed probe: only a timely inactive result restores ordinary savers",
              g.hive_wanted() is None)
    for probe in (pending, late, fresh):
        probe.wait.assert_not_called()

    for probe_exited in (False, True):
        guard = launcher.HiveGuard()
        guard.service_clear = True
        guard.check_at = 100.0
        guard.deadline = 50.0
        old_probe = mock.Mock(stdout=io.BytesIO(inactive))
        old_probe.poll.return_value = 0 if probe_exited else None
        guard.probe = old_probe
        new_probe = mock.Mock(stdout=io.BytesIO(inactive))
        new_probe.poll.return_value = None
        with mock.patch.object(launcher.subprocess, "Popen", return_value=new_probe) as spawn:
            with mock.patch.object(launcher.time, "monotonic", return_value=10.0):
                marker.touch()
                check("marker invalidates the cached answer and any pending probe",
                      guard.restricted() and not guard.service_clear
                      and old_probe.kill.called == (not probe_exited))
                marker.unlink()
                old_probe.poll.return_value = 0
                check("removing the marker requires a new probe even within the refresh interval",
                      guard.restricted() and old_probe.stdout.closed and spawn.call_count == 1)
                new_probe.poll.return_value = 0
                check("only the new inactive result permits GL after a marker", not guard.restricted())

f = _FeedStub([ORDINARY])
f.hive_guard = mock.Mock()
f.hive_guard.close.side_effect = OSError
f.outputs = [mock.Mock()]
f.log_cadence = f.logfile = mock.Mock()
f.lock_fd = None
f.voxel_latch = Path("/nonexistent")
feed.Feed.shutdown(f)
check("feed shutdown stops renderers even when closing the guard fails",
      f.outputs[0].stop.call_args == mock.call(quiet=True))

r = feed.Renderer(f, 0, {}, ORDINARY, 10)
r.proc = mock.Mock()
r.proc.poll.return_value = None
r.proc.wait.side_effect = subprocess.TimeoutExpired([], 1)
with mock.patch.object(feed.os, "killpg", side_effect=PermissionError):
    check("renderer stop survives a signal error and retains the unreaped child",
          not r.stop(quiet=True) and r.proc is not None)
    check("renderer cannot start a replacement while the old child is still alive",
          not r.start() and r.proc is not None)

# Exercise the actual restart with a child that ignores SIGTERM. Mock the
# replacement spawn so it can verify the old subprocess has already exited.
with subprocess.Popen(
    [sys.executable, "-c",
     "import signal; signal.signal(signal.SIGTERM, signal.SIG_IGN); "
     "print('ready', flush=True); signal.pause()"],
    stdout=subprocess.PIPE, text=True, start_new_session=True,
) as old:
    try:
        check("renderer: old child is ready", old.stdout.readline().strip() == "ready")
        f = _FeedStub([ORDINARY])
        f.sel, f.rt, f.logfile, f.refresh = mock.Mock(), HERE, None, None
        r = feed.Renderer(f, 0, {"bw": 640, "bh": 480}, ORDINARY, 10)
        f.outputs, r.proc = [r], old
        f.awaiting, f.awaiting_child_seq = r, 42
        f.restart_queue, f.restart_at = [r], {0: 10.0}

        replacement = SimpleNamespace(pid=-1)

        def spawn_new(*args, **kwargs):
            check("renderer: old child reaped before replacement spawn",
                  old.returncode == -signal.SIGKILL)
            return replacement

        with mock.patch.object(feed.socket, "socket"), \
                mock.patch.object(feed.LAUNCHER, "find_binary", return_value="renderer"), \
                mock.patch.object(feed.LAUNCHER, "build_child_env", return_value={}), \
                mock.patch.object(feed, "hack_gpu_class", return_value="weak"), \
                mock.patch.object(feed.subprocess, "Popen", side_effect=spawn_new):
            f._switch_all(HIVE)
        check("renderer: replacement clears restart queue and obsolete frame ack",
              r.proc is replacement and r.hack_id == HIVE and f.awaiting_child_seq is None
              and not f.restart_queue and not f.restart_at)
    finally:
        if old.poll() is None:
            old.kill()

with tempfile.TemporaryDirectory() as tmp:
    conf = Path(tmp) / "hive-saver.conf"
    conf.write_text("# site\nNCZ_HIVE_URL=http://bus.example:5005\n")
    with mock.patch.dict(os.environ, {"NCZ_HIVE_CONF": str(conf)}):
        env = launcher.build_child_env(HIVE, {}, base_env={}, options={})
        check("the site file supplies the bus address",
              env.get("NCZ_HIVE_URL") == "http://bus.example:5005")
        env = launcher.build_child_env(HIVE, {}, options={},
                                       base_env={"NCZ_HIVE_URL": "http://own:1"})
        check("an explicit address wins over the site file",
              env.get("NCZ_HIVE_URL") == "http://own:1")
    with mock.patch.dict(os.environ, {"NCZ_HIVE_CONF": str(conf) + ".missing"}):
        env = launcher.build_child_env(HIVE, {}, base_env={}, options={})
        check("no address is invented without a site file", "NCZ_HIVE_URL" not in env)

print(f"\n{checks} checks, {failed} failed")
sys.exit(1 if failed else 0)
