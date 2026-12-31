# SPDX-License-Identifier: Apache-2.0
"""Tests for the per-hack platform render-height cap in the launcher.

A render-defaults row "<hack>@<platform>" caps that specific hack below the
generic platform default. This suite pins the behaviour:

  * default_render_cap("blackhole_gles3") == 720 on sky1-arm64 (per-hack wins
    over the 1080 platform default);
  * default_render_cap("magmasimplex_gles3") == 1080 (platform default);
  * default_render_cap() == 1080 (backward-compatible no-arg call);
  * render_env applies the per-hack cap in auto mode when the user has not set
    an explicit max-render-height;
  * an explicit settings max-render-height still wins over the per-hack cap.

Run: python3 -m unittest discover -s launcher/tests -v
"""

import importlib.machinery
import importlib.util
import os
import shutil
import subprocess
import tempfile
import textwrap
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
LAUNCHER = ROOT / "launcher" / "ncz-screensaver"
SCHEMA_XML = ROOT / "config" / "dev.ncz.screensaver.gschema.xml"

_glib_compile_schemas = (
    Path("/usr/lib/x86_64-linux-gnu/glib-2.0") / "glib-compile-schemas"
)
if _glib_compile_schemas.exists():
    os.environ["PATH"] = (
        f"{_glib_compile_schemas.parent}{os.pathsep}{os.environ.get('PATH', '')}"
    )

_loader = importlib.machinery.SourceFileLoader("ncz_screensaver", str(LAUNCHER))
_spec = importlib.util.spec_from_loader("ncz_screensaver", _loader)
ns = importlib.util.module_from_spec(_spec)
_loader.exec_module(ns)


def _setup_tmp():
    """Common setUp helper: build a temp dir with a compiled schema."""
    tmp = tempfile.mkdtemp(prefix="ncz-ss-hackcap-")
    t = Path(tmp)
    (t / "bin").mkdir()
    (t / "schemas").mkdir()
    shutil.copy(SCHEMA_XML, t / "schemas")
    subprocess.run(["glib-compile-schemas", str(t / "schemas")], check=True)
    os.environ["XDG_CONFIG_HOME"] = str(t / "cfg")
    os.environ["XDG_STATE_HOME"] = str(t / "st")
    os.environ["XDG_RUNTIME_DIR"] = str(t / "rt")
    os.environ["NCZ_SCREENSAVER_DIRS"] = str(t / "bin")
    os.makedirs(os.environ["XDG_RUNTIME_DIR"], mode=0o700)
    return tmp


PLAN = {
    "class": "weak",
    "source": "calibration",
    "copy_ms": 0.0,
    "offload": False,
    "gpu": None,
}


class PerHackRenderCapTests(unittest.TestCase):
    def setUp(self):
        self.tmp = _setup_tmp()
        self.defaults = Path(self.tmp) / "render-defaults.tsv"
        self.defaults.write_text(
            textwrap.dedent(
                "sky1-arm64\t1080\tsky1 platform default\n"
                "blackhole_gles3@sky1-arm64\t720\tblackhole on sky1\n"
            )
        )
        os.environ["NCZ_SCREENSAVER_RENDER_DEFAULTS"] = str(self.defaults)
        # platform_id() is functools.lru_cache'd: clear it, then pin the
        # platform so the composite lookup key is deterministic.
        ns.platform_id.cache_clear()
        self._pid = mock.patch.object(
            ns, "platform_id", return_value="sky1-arm64"
        )
        self._pid.start()

    def tearDown(self):
        self._pid.stop()
        ns.platform_id.cache_clear()
        for k in (
            "XDG_CONFIG_HOME",
            "XDG_STATE_HOME",
            "XDG_RUNTIME_DIR",
            "NCZ_SCREENSAVER_DIRS",
            "NCZ_SCREENSAVER_SYSFS",
            "NCZ_SCREENSAVER_RENDER_DEFAULTS",
        ):
            os.environ.pop(k, None)
        shutil.rmtree(self.tmp, ignore_errors=True)

    def test_per_hack_wins_over_platform_default(self):
        """blackhole on sky1-arm64 is capped below the 1080 default."""
        self.assertEqual(ns.default_render_cap("blackhole_gles3"), 720)

    def test_platform_default_for_other_hack(self):
        """A hack without a per-hack row gets the platform default."""
        self.assertEqual(ns.default_render_cap("magmasimplex_gles3"), 1080)

    def test_no_arg_is_backward_compatible(self):
        """The no-arg call still returns the generic platform default."""
        self.assertEqual(ns.default_render_cap(), 1080)

    def test_render_env_applies_per_hack_cap_in_auto_mode(self):
        """Auto mode with no user cap takes the per-hack 720 cap."""
        env = ns.render_env(
            "blackhole_gles3",
            {"render-scale-mode": "auto", "max-render-height": 0},
            plan=PLAN,
        )
        self.assertEqual(env.get("NCZ_MAX_RENDER_HEIGHT"), "720")

    def test_explicit_user_cap_wins_over_per_hack_cap(self):
        """A user max-render-height is never overridden by the per-hack cap."""
        env = ns.render_env(
            "blackhole_gles3",
            {"render-scale-mode": "auto", "max-render-height": 1080},
            plan=PLAN,
        )
        self.assertEqual(env.get("NCZ_MAX_RENDER_HEIGHT"), "1080")


if __name__ == "__main__":
    unittest.main()
