# SPDX-License-Identifier: Apache-2.0
"""Black Hole starts at the surface resolution, not at a weak-GPU half scale.

Auto mode starts shader hacks at half resolution on a measured weak GPU,
because the heaviest shaders stay smooth that way. Black Hole is the exception:
its C source defines ``ncz_hack_native_scale()`` returning 1, so the harness
starts it at the native scale and the platform render-height cap is the only
ceiling. Auto mode must therefore leave its render scale alone (no
NCZ_RENDER_SCALE) on a weak or mid class, while every other shader hack keeps
the old behaviour.

The launcher keeps that exception in NATIVE_SCALE_HACKS; the C side keeps it in
each hack's own hook. The drift test reads the sources and fails when the two
lists disagree, so a new hack cannot opt in on one side only.

Run: python3 -m unittest discover -s launcher/tests -v
"""

import importlib.machinery
import importlib.util
import re
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
LAUNCHER = ROOT / "launcher" / "ncz-screensaver"
SRC = ROOT / "src"

_loader = importlib.machinery.SourceFileLoader("ncz_screensaver", str(LAUNCHER))
_spec = importlib.util.spec_from_loader("ncz_screensaver", _loader)
ns = importlib.util.module_from_spec(_spec)
_loader.exec_module(ns)

# A hack binary is built from src/gles3_<stem>.c and runs as "<stem>_gles3".
_HOOK_DEF = re.compile(r"int\s+ncz_hack_native_scale\s*\(\s*void\s*\)\s*\{([^}]*)\}")
_TRUE_RETURN = re.compile(r"return\s+1\s*;")


def native_scale_hacks_in_c():
    """Launcher ids of the hacks that define ncz_hack_native_scale() -> 1."""
    ids = set()
    for path in sorted(SRC.glob("gles3_*.c")):
        text = path.read_text(encoding="utf-8", errors="replace")
        for body in _HOOK_DEF.findall(text):
            # Only a hook that unconditionally answers 1 counts as native: a
            # hook that switches on an option (neonspacewar) does not.
            if re.fullmatch(r"\s*return\s+1\s*;\s*", body):
                ids.add(f"{path.stem.split('_', 1)[1]}_gles3")
    return ids


class NativeScaleOptInTests(unittest.TestCase):
    # Any shader hack that has not opted into the native scale.
    OTHER_HACK = "xshadertoy_voronoi_gles3"
    WEAK_MEASURED = {
        "gpu": None,
        "offload": False,
        "class": "weak",
        "source": "calibration",
        "copy_ms": 0.0,
    }
    MID_MEASURED = dict(WEAK_MEASURED, **{"class": "mid"})

    def test_blackhole_weak_class_has_no_render_scale(self):
        with mock.patch.object(ns, "default_render_cap", return_value=0):
            env = ns.render_env(
                "blackhole_gles3", {"render-scale-mode": "auto"}, plan=self.WEAK_MEASURED
            )
        self.assertNotIn("NCZ_RENDER_SCALE", env)
        self.assertNotIn("NCZ_MAX_RENDER_HEIGHT", env)

    def test_blackhole_mid_class_ignores_render_hint(self):
        hints = {"blackhole_gles3": 0.5}
        with (
            mock.patch.object(ns, "default_render_cap", return_value=0),
            mock.patch.object(ns, "load_render_hints", return_value=hints),
        ):
            env = ns.render_env(
                "blackhole_gles3", {"render-scale-mode": "auto"}, plan=self.MID_MEASURED
            )
        self.assertNotIn("NCZ_RENDER_SCALE", env)

    def test_blackhole_keeps_platform_cap(self):
        with mock.patch.object(ns, "default_render_cap", return_value=1080):
            env = ns.render_env(
                "blackhole_gles3", {"render-scale-mode": "auto"}, plan=self.WEAK_MEASURED
            )
        self.assertEqual(env, {"NCZ_MAX_RENDER_HEIGHT": "1080"})

    def test_other_shader_hack_keeps_weak_half_scale(self):
        with mock.patch.object(ns, "default_render_cap", return_value=0):
            env = ns.render_env(
                self.OTHER_HACK, {"render-scale-mode": "auto"}, plan=self.WEAK_MEASURED
            )
        self.assertEqual(env.get("NCZ_RENDER_SCALE"), "0.50")

    def test_other_shader_hack_keeps_mid_hint(self):
        hints = {self.OTHER_HACK: 0.75}
        with (
            mock.patch.object(ns, "default_render_cap", return_value=0),
            mock.patch.object(ns, "load_render_hints", return_value=hints),
        ):
            env = ns.render_env(
                self.OTHER_HACK, {"render-scale-mode": "auto"}, plan=self.MID_MEASURED
            )
        self.assertEqual(env.get("NCZ_RENDER_SCALE"), "0.75")

    def test_blackhole_user_scale_still_honoured(self):
        settings = {
            "render-scale-mode": "fixed",
            "render-scale": 0.75,
            "max-render-height": 0,
        }
        env = ns.render_env("blackhole_gles3", settings, plan=self.WEAK_MEASURED)
        self.assertEqual(env.get("NCZ_RENDER_SCALE"), "0.75")


class NativeScaleSetAgreementTests(unittest.TestCase):
    def test_set_matches_c_hooks(self):
        self.assertEqual(set(ns.NATIVE_SCALE_HACKS), native_scale_hacks_in_c())

    def test_blackhole_defines_the_hook(self):
        text = (SRC / "gles3_blackhole.c").read_text(encoding="utf-8")
        self.assertIn("int ncz_hack_native_scale(void)", text)

    def test_neonspacewar_is_not_unconditional(self):
        # Its hook answers 1 for melee and 0 for the classic mode, so the
        # launcher set must not list it.
        self.assertNotIn("neonspacewar_gles3", ns.NATIVE_SCALE_HACKS)


if __name__ == "__main__":
    unittest.main()
