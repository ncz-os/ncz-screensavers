#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Unit tests for the lock-hosted saver POLICY in ncz-screensaver-feed: the
# Apple-T2 detection used by the opt-in auto freeze, and the three knobs
# NCZ_SAVER_LOCK_FPS / NCZ_SAVER_RENDER_DIV (and the Settings keys lock-fps /
# lock-render-divisor) / NCZ_SAVER_FREEZE[_AFTER_S].
#
# The feed script is loaded as a module with NCZ_SCREENSAVER_LAUNCHER pointed at
# the launcher next to it, exactly as the feed itself loads it at runtime. No
# GPU/no compositor: these are pure functions plus a fake sysroot.
#
# Run: python3 launcher/tests/test-feed-policy.py
import importlib.machinery
import importlib.util
import os
import sys
import tempfile
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
LAUNCHER = REPO / "launcher" / "ncz-screensaver"
FEED = REPO / "launcher" / "ncz-screensaver-feed"

os.environ["NCZ_SCREENSAVER_LAUNCHER"] = str(LAUNCHER)
loader = importlib.machinery.SourceFileLoader("ncz_feed", str(FEED))
spec = importlib.util.spec_from_loader("ncz_feed", loader)
feed = importlib.util.module_from_spec(spec)
loader.exec_module(feed)

failed = 0


def check(name, cond):
    global failed
    print(("  PASS: " if cond else "  FAIL: ") + name)
    if not cond:
        failed += 1


def with_env(**env):
    saved = {k: os.environ.get(k) for k in env}
    for k, v in env.items():
        if v is None:
            os.environ.pop(k, None)
        else:
            os.environ[k] = str(v)

    class ctx:
        def __enter__(self):
            return None

        def __exit__(self, *a):
            for k, v in saved.items():
                if v is None:
                    os.environ.pop(k, None)
                else:
                    os.environ[k] = v
    return ctx()


def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)


print("== Apple T2 detection (fake sysroots) ==")
with tempfile.TemporaryDirectory() as td:
    root = Path(td)
    # 1. DMI product name
    write(root / "sys/class/dmi/id/product_name", "MacBookPro16,1\n")
    check("MacBookPro16,1 DMI -> T2", feed.apple_t2(str(root)) is True)
    # 2. a non-Apple host with no T2 markers
    write(root / "sys/class/dmi/id/product_name", "ROG Zephyrus M15 GU502LV\n")
    check("ASUS ROG DMI -> not T2", feed.apple_t2(str(root)) is False)
    # 3. t2smc hwmon
    write(root / "sys/class/dmi/id/product_name", "Generic\n")
    write(root / "sys/class/hwmon/hwmon9/name", "t2smc\n")
    check("t2smc hwmon -> T2", feed.apple_t2(str(root)) is True)
    # 4. PCI 106b:1802
    with tempfile.TemporaryDirectory() as td2:
        root2 = Path(td2)
        write(root2 / "sys/class/dmi/id/product_name", "Generic\n")
        write(root2 / "sys/bus/pci/devices/0000:03:00.0/vendor", "0x106b\n")
        write(root2 / "sys/bus/pci/devices/0000:03:00.0/device", "0x1802\n")
        check("PCI 106b:1802 -> T2", feed.apple_t2(str(root2)) is True)

print("== lock frame rate ==")
CLEAR = dict(NCZ_SAVER_LOCK_FPS=None, NCZ_FEED_FPS=None)
with with_env(**CLEAR):
    check("default lock fps is 30 on AC", feed.choose_lock_fps({}, None, None, True) == 30)
    check("battery -> 15", feed.choose_lock_fps({}, None, None, False) == 15)
    check("weak GPU class -> 15", feed.choose_lock_fps({}, "weak", None, True) == 15)
    check("mid GPU class keeps 30", feed.choose_lock_fps({}, "mid", None, True) == 30)
    check("display refresh caps the rate (24 Hz -> 24)", feed.choose_lock_fps({}, None, 24.0, True) == 24)
    check("59.94 Hz does not cap 30", feed.choose_lock_fps({}, None, 59.94, True) == 30)
    check("Settings lock-fps=60 wins over Auto", feed.choose_lock_fps({"lock-fps": 60}, "weak", None, False) == 60)
    check("Settings lock-fps=60 still capped by a 50 Hz display", feed.choose_lock_fps({"lock-fps": 60}, None, 50.0, True) == 50)
    check("Settings lock-fps=0 is Auto", feed.choose_lock_fps({"lock-fps": 0}, None, None, True) == 30)
with with_env(NCZ_SAVER_AUTO_FPS="12", **CLEAR):
    check("NCZ_SAVER_AUTO_FPS=12 changes Auto", feed.choose_lock_fps({}, None, None, True) == 12)
    check("Settings lock-fps=30 wins over NCZ_SAVER_AUTO_FPS", feed.choose_lock_fps({"lock-fps": 30}, None, None, True) == 30)
    check("battery still caps the lowered Auto (12 stays 12)", feed.choose_lock_fps({}, None, None, False) == 12)
with with_env(NCZ_SAVER_LOCK_FPS="12", NCZ_FEED_FPS=None):
    check("NCZ_SAVER_LOCK_FPS=12 wins over Settings", feed.choose_lock_fps({"lock-fps": 60}, None, None, True) == 12)
with with_env(NCZ_SAVER_LOCK_FPS=None, NCZ_FEED_FPS="20"):
    check("legacy NCZ_FEED_FPS=20 -> 20", feed.choose_lock_fps({}, None, None, True) == 20)
with with_env(NCZ_SAVER_LOCK_FPS="999", NCZ_FEED_FPS=None):
    check("lock fps is clamped to <=240", feed.choose_lock_fps({}, None, None, True) == 240)
with with_env(NCZ_SAVER_LOCK_FPS="0", NCZ_FEED_FPS=None):
    check("lock fps is clamped to >=1", feed.choose_lock_fps({}, None, None, True) == 1)

print("== render divisor ==")
with with_env(NCZ_SAVER_RENDER_DIV=None):
    check("weak GPU class -> 2", feed.choose_render_div({}, "weak") == 2)
    check("strong GPU class -> 1", feed.choose_render_div({}, "strong") == 1)
    check("render_div None defaults to 1", feed.choose_render_div_with_reason({}, None)[0] == 1)
    check("Settings lock-render-divisor=2 -> 2", feed.choose_render_div({"lock-render-divisor": 2}, "strong") == 2)
    check("Settings lock-render-divisor=1 overrides weak", feed.choose_render_div({"lock-render-divisor": 1}, "weak") == 1)
with with_env(NCZ_SAVER_RENDER_DIV="4"):
    check("NCZ_SAVER_RENDER_DIV=4 -> 4 (wins over Settings)", feed.choose_render_div({"lock-render-divisor": 1}) == 4)
with with_env(NCZ_SAVER_RENDER_DIV="99"):
    check("render divisor clamped to 8", feed.choose_render_div({}) == 8)
with with_env(NCZ_SAVER_RENDER_DIV="0"):
    check("render divisor clamped to 1", feed.choose_render_div({}) == 1)

print("== render budget (auto divisor) ==")
with with_env(NCZ_SAVER_RENDER_DIV="3"):
    check("choose_render_div_with_reason: env wins with a reason",
          feed.choose_render_div_with_reason({}) == (3, "explicit NCZ_SAVER_RENDER_DIV"))
with with_env(NCZ_SAVER_RENDER_DIV=None):
    check("choose_render_div_with_reason: explicit setting",
          feed.choose_render_div_with_reason({"lock-render-divisor": 2}) ==
          (2, "explicit lock-render-divisor setting"))
    with with_env(NCZ_FEED_PANEL_WIDTH="1920", NCZ_FEED_PANEL_HEIGHT="1080",
                  NCZ_FEED_GPU_SCORE="0.62"):
        d, why = feed.choose_render_div_with_reason(
            {"hack-options": {"blackhole_gles3": {"scene": "tidal-disruption"}}}, "mid")
        check("choose_render_div_with_reason: auto budget mentions scene and budget",
              d >= 1 and "tidal-disruption" in why and "budget" in why)
with with_env(NCZ_FEED_PANEL_WIDTH=None, NCZ_FEED_PANEL_HEIGHT=None):
    check("unknown panel -> weak 2, others 1",
          feed.choose_render_div({}, "weak") == 2
          and feed.choose_render_div({}, None) == 1)
with with_env(NCZ_FEED_PANEL_WIDTH="3840", NCZ_FEED_PANEL_HEIGHT="2160",
              NCZ_FEED_GPU_SCORE=None):
    # No scene pinned means the Black Hole scene rotation is active: the budget
    # follows the heaviest scene the rotation can show, not the plain default.
    d, why = feed.choose_render_div_with_reason({}, "mid")
    check("known panel, no scene -> div 3 on mid and unknown",
          d == 3 and feed.choose_render_div({}, None) == 3
          and feed.choose_render_div({}, "weak") == 3)
    check("unpinned rotation no longer returns the plain default",
          not why.startswith("auto default")
          and "rotation worst scene" in why
          and isinstance(why, str))
CASES = [
    # (scene, gpu class, score, panel, expected divisor)
    # RTX 2060 laptop (score 0.62, class mid) at 4K: the GPU scene cap holds
    # heavy scenes near the budget while clearing the 960x540 floor; single
    # stays at divisor 2.
    ("single", "mid", 0.62, (3840, 2160), 2),
    ("galaxy-zoom", "mid", 0.62, (3840, 2160), 3),
    ("merger", "mid", 0.62, (3840, 2160), 4),
    ("tidal-disruption", "mid", 0.62, (3840, 2160), 4),
    ("three-body", "mid", 0.62, (3840, 2160), 4),
    # weak class: the budget floors at WEAK_RENDER_DIV=2.
    ("single", "weak", 0.35, (3840, 2160), 3),
    ("tidal-disruption", "weak", 0.35, (3840, 2160), 4),
    # strong class ignores the heavy-scene budget cap; the scene cap still applies.
    ("tidal-disruption", "strong", 3.8, (3840, 2160), 2),
    ("single", "strong", 3.8, (3840, 2160), 2),
    ("tidal-disruption", "strong", 0.62, (3840, 2160), 4),
    # small panels stay at full resolution where the budget allows it.
    ("single", "mid", 0.62, (1920, 1080), 1),
    ("tidal-disruption", "mid", 0.62, (1920, 1080), 2),
    ("tidal-disruption", "weak", 0.62, (1920, 1080), 2),
    ("galaxy-zoom", "mid", 0.62, (2560, 1440), 2),
    # 960x540 floor: for 3072x1920 the largest divisor that still renders
    # at 960x540 or above is 3 (3072//3=1024, 1920//3=640), so heavy scenes
    # take div 3 even when the budget is below what div 3 renders.
    ("tidal-disruption", "mid", 0.62, (3072, 1920), 3),
    ("tidal-disruption", "mid", 0.1, (3072, 1920), 3),
]
with with_env(NCZ_SAVER_RENDER_DIV=None):
    for scene, cls, score, (pw, ph), want in CASES:
        settings = {"hack-options": {"blackhole_gles3": {"scene": scene}}}
        with with_env(NCZ_FEED_GPU_SCORE=str(score),
                      NCZ_FEED_PANEL_WIDTH=str(pw), NCZ_FEED_PANEL_HEIGHT=str(ph)):
            got = feed.choose_render_div(settings, cls)
            check(f"{scene} {cls} score {score} {pw}x{ph} -> div {want}", got == want)
    # explicit settings still win over the budget
    with with_env(NCZ_FEED_GPU_SCORE="0.62", NCZ_FEED_PANEL_WIDTH="3840",
                  NCZ_FEED_PANEL_HEIGHT="2160"):
        s = {"hack-options": {"blackhole_gles3": {"scene": "tidal-disruption"}},
             "lock-render-divisor": 1}
        check("explicit lock-render-divisor=1 wins over the budget",
              feed.choose_render_div(s, "mid") == 1)
        with with_env(NCZ_SAVER_RENDER_DIV="2"):
            check("explicit NCZ_SAVER_RENDER_DIV=2 wins over the budget",
                  feed.choose_render_div(s, "mid") == 2)
    # the 960x540 floor: never exceed MAX_RENDER_DIV
    check("divisor cap is 8", feed.MAX_RENDER_DIV == 8)
    # render_size handles render_div None gracefully (defaults to 1)
    with with_env(NCZ_FEED_PANEL_WIDTH="1920", NCZ_FEED_PANEL_HEIGHT="1080"):
        f = feed.Feed.__new__(feed.Feed)
        f.render_div = None
        check("Feed.render_size with render_div=None returns (1920,1080)",
              f.render_size() == (1920, 1080))
        f.render_div = 3
        check("Feed.render_size with render_div=3 returns (640,360)",
              f.render_size() == (640, 360))
        f.render_div = 0
        check("Feed.render_size with render_div=0 returns (1920,1080)",
              f.render_size() == (1920, 1080))

print("== render budget: unpinned scene rotation ==")
# No scene in hack-options means the Black Hole rotation is active; the budget
# follows the heaviest scene the rotation can show on this GPU class
# (three-body on a strong class, a heavy scene otherwise), never the plain
# default. Each row is (panel, class, score) -> (divisor, render size).
ROTATION_CASES = [
    # 1920x1080: the 960x540 floor caps every class at div 2.
    ((1920, 1080), "weak", "0.35", 2, (960, 540)),
    ((1920, 1080), "mid", "0.62", 2, (960, 540)),
    ((1920, 1080), "strong", "3.8", 2, (960, 540)),
    # 2560x1440: still the floor, div 2 renders 1280x720.
    ((2560, 1440), "weak", "0.35", 2, (1280, 720)),
    ((2560, 1440), "mid", "0.62", 2, (1280, 720)),
    ((2560, 1440), "strong", "3.8", 2, (1280, 720)),
    # 3072x1920: div 3 (1024x640) clears the floor; a strong class fits 2.
    ((3072, 1920), "weak", "0.35", 3, (1024, 640)),
    ((3072, 1920), "mid", "0.62", 3, (1024, 640)),
    ((3072, 1920), "strong", "3.8", 2, (1536, 960)),
    # 3840x2160: the chassis that choked; heavy scenes drop to the floor div 4
    # (960x540) on weak/mid, and to div 3 (1280x720) on a strong class.
    ((3840, 2160), "weak", "0.35", 4, (960, 540)),
    ((3840, 2160), "mid", "0.62", 4, (960, 540)),
    ((3840, 2160), "strong", "3.8", 3, (1280, 720)),
]
with with_env(NCZ_SAVER_RENDER_DIV=None):
    for (pw, ph), cls, score, want_div, want_size in ROTATION_CASES:
        with with_env(NCZ_FEED_GPU_SCORE=score, NCZ_FEED_PANEL_WIDTH=str(pw),
                      NCZ_FEED_PANEL_HEIGHT=str(ph)):
            d, why = feed.choose_render_div_with_reason({}, cls)
            check(f"rotation {pw}x{ph} {cls} score {score} -> div {want_div} "
                  f"({want_size[0]}x{want_size[1]})",
                  d == want_div and (pw // d, ph // d) == want_size)
            check(f"rotation {pw}x{ph} {cls} reason is a str naming the scene",
                  isinstance(why, str) and why.startswith("rotation worst scene")
                  and "budget" in why)
    # the 960x540 floor holds on every rotation row
    for (pw, ph), cls, score, want_div, want_size in ROTATION_CASES:
        with with_env(NCZ_FEED_GPU_SCORE=score, NCZ_FEED_PANEL_WIDTH=str(pw),
                      NCZ_FEED_PANEL_HEIGHT=str(ph)):
            d = feed.choose_render_div({}, cls)
            check(f"rotation {pw}x{ph} {cls} stays at or above 960x540",
                  pw // d >= 960 and ph // d >= 540)
    # an explicit scene still beats the rotation worst-case rule
    with with_env(NCZ_FEED_GPU_SCORE="3.8", NCZ_FEED_PANEL_WIDTH="3840",
                  NCZ_FEED_PANEL_HEIGHT="2160"):
        pinned = feed.choose_render_div_with_reason(
            {"hack-options": {"blackhole_gles3": {"scene": "single"}}}, "strong")
        check("pinned scene uses that scene, not the rotation worst case",
              "rotation worst scene" not in pinned[1]
              and "scene single" in pinned[1] and pinned[0] < 3)

print("== render reason is always a string ==")
with with_env(NCZ_SAVER_RENDER_DIV=None, NCZ_FEED_GPU_SCORE="0.62",
              NCZ_FEED_PANEL_WIDTH="3840", NCZ_FEED_PANEL_HEIGHT="2160"):
    for settings in ({},
                     {"hack-options": {"blackhole_gles3": {"scene": "merger"}}},
                     {"lock-render-divisor": 2}):
        for cls in ("weak", "mid", "strong", None):
            _, why = feed.choose_render_div_with_reason(settings, cls)
            check(f"reason is a str for {settings} on {cls}",
                  isinstance(why, str) and why != "")
    # the tuple bug: Renderer.render_div_reason and Feed.render_div_reason must
    # come from an unpacked (div, reason) pair, never the whole tuple
    src = Path(feed.__file__).read_text(encoding="utf-8")
    assigns = [line.strip() for line in src.splitlines()
               if "= choose_render_div_with_reason(" in line]
    check("both reason assignments unpack the (div, reason) tuple",
          len(assigns) == 2
          and all(line.startswith("self.render_div, self.render_div_reason =")
                  for line in assigns))
    check("the startup log line prints the reason string",
          "reason={self.render_div_reason}" in src
          and "reason={self.render_div_reason}" in src)
    check("the per-output log line prints the reason string",
          src.count("reason={self.render_div_reason}") >= 2)

print("== NCZ_SAVER_FREEZE / _AFTER_S ==")
check("auto + T2 -> freeze", feed.choose_freeze(mode="auto", is_t2=True) is True)
check("auto + non-T2 -> no freeze", feed.choose_freeze(mode="auto", is_t2=False) is False)
check("always -> freeze on a PC", feed.choose_freeze(mode="always", is_t2=False) is True)
check("never -> no freeze on a T2", feed.choose_freeze(mode="never", is_t2=True) is False)
check("prompt -> no timer freeze on a T2", feed.choose_freeze(mode="prompt", is_t2=True) is False)
check("prompt -> no timer freeze on a PC", feed.choose_freeze(mode="prompt", is_t2=False) is False)
with with_env(NCZ_SAVER_FREEZE=None):
    check("default freeze mode is prompt", feed.freeze_mode() == "prompt")
    check("default: the idle saver never freezes on a timer (PC)",
          feed.choose_freeze(is_t2=False) is False)
    check("default: the idle saver never freezes on a timer (T2)",
          feed.choose_freeze(is_t2=True) is False)
with with_env(NCZ_SAVER_FREEZE="bogus"):
    check("unknown freeze mode falls back to prompt (no timer)",
          feed.freeze_mode() == "prompt" and feed.choose_freeze(is_t2=True) is False)
with with_env(NCZ_SAVER_FREEZE=" Always "):
    check("NCZ_SAVER_FREEZE is case/space-insensitive", feed.choose_freeze(is_t2=False) is True)
with with_env(NCZ_SAVER_FREEZE_AFTER_S=None):
    check("default freeze-after is 15 s", feed.freeze_after_s() == 15.0)
with with_env(NCZ_SAVER_FREEZE_AFTER_S="3.5"):
    check("NCZ_SAVER_FREEZE_AFTER_S=3.5 -> 3.5", feed.freeze_after_s() == 3.5)

print("== pending output selection ==")

r0, r1 = [SimpleNamespace(pending=(3, {"w": 2, "h": 2, "stride": 8, "offset": 0,
                                       "fmt": feed.LFS_FMT_XRGB8888}, os.open(os.devnull, os.O_RDONLY)),
                          last_sent_ms=last, last_fd=None, output={"name_hash": i})
          for i, last in enumerate((10, 0))]
f = SimpleNamespace(frozen=False, paused=False, awaiting=None, lock_fd=object(),
                    outputs=[r0, r1], lock_seq=1, frames_sent=3, note_frame=lambda now: None)
try:
    with patch.object(feed, "send_packet"):
        feed.Feed.pump_lock(f)
    check("older pending output goes first even if listed second", f.awaiting is r1)
finally:
    for r in (r0, r1):
        os.close(r.last_fd if r.pending is None else r.pending[2])

print("== compiled-in policy defaults (verifier marker) ==")
d = feed.policy_defaults()
check("lock_fps default 30", d["lock_fps"] == 30)
check("render_div default 1", d["render_div"] == 1)
check("battery 15 / weak 15 fps, weak div 2", d["battery_lock_fps"] == 15 and d["weak_lock_fps"] == 15 and d["weak_render_div"] == 2)
check("freeze default prompt", d["freeze"] == "prompt")
check("freeze_after_s default 15.0", d["freeze_after_s"] == 15.0)
import io
buf = io.StringIO()
feed.print_policy(stream=buf)
line = buf.getvalue().strip()
check("print_policy emits the marker line",
      line.startswith("ncz-feed-policy ") and "freeze=prompt" in line
      and "lock_fps=30" in line and "render_div=1" in line and "freeze_after_s=15" in line)

print("== mode off means no lock saver ==")


def _no_feed(*_args):
    raise AssertionError("a Feed was built")


with patch.object(feed.LAUNCHER, "load_settings", return_value=({"mode": "off"}, "test")), \
        patch.object(feed, "Feed", _no_feed):
    try:
        check("mode off: main() exits 0 without a Feed or a renderer", feed.main([]) == 0)
    except AssertionError:
        check("mode off: main() exits 0 without a Feed or a renderer", False)

print("")
print("== RESULT: %s ==" % ("FAIL" if failed else "PASS"))
sys.exit(1 if failed else 0)
