# SPDX-License-Identifier: Apache-2.0
"""Second screen planning in the launcher (docs/BLACKHOLE-DATA-SCREEN.md): which
output renders the Black Hole scene, which show the data panel, and how the
helper processes are started and tended. No compositor is needed: the hack's
output listing is stubbed."""

import importlib.machinery
import importlib.util
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
LAUNCHER = ROOT / "launcher" / "ncz-screensaver"
_loader = importlib.machinery.SourceFileLoader("ncz_screensaver_ss", str(LAUNCHER))
_spec = importlib.util.spec_from_loader("ncz_screensaver_ss", _loader)
ns = importlib.util.module_from_spec(_spec)
_loader.exec_module(ns)

TWO = [
    {"name": "DP-2", "x": 1920, "y": 0, "w": 1920, "h": 1080},
    {"name": "DP-1", "x": 0, "y": 0, "w": 1920, "h": 1080},
]


class Plan(unittest.TestCase):
    def test_primary_is_the_origin_output(self):
        self.assertEqual(ns.choose_primary(TWO)["name"], "DP-1")

    def test_configured_primary_wins(self):
        self.assertEqual(ns.choose_primary(TWO, "DP-2")["name"], "DP-2")

    def test_unknown_configured_primary_falls_back(self):
        self.assertEqual(ns.choose_primary(TWO, "HDMI-9")["name"], "DP-1")

    def test_no_origin_takes_the_first(self):
        outs = [{"name": "A", "x": 10, "y": 0, "w": 1, "h": 1}, {"name": "B", "x": 20, "y": 0, "w": 1, "h": 1}]
        self.assertEqual(ns.choose_primary(outs)["name"], "A")

    def test_data_plan(self):
        plan = ns.second_screen_plan(TWO, {"second-screen": "data", "primary-output": ""})
        self.assertEqual(plan, [("DP-1", "scene"), ("DP-2", "data")])

    def test_modes(self):
        self.assertEqual(
            ns.second_screen_plan(TWO, {"second-screen": "mirror"}), [("DP-1", "scene"), ("DP-2", "mirror")]
        )
        self.assertEqual(
            ns.second_screen_plan(TWO, {"second-screen": "scene"}), [("DP-1", "scene"), ("DP-2", "scene")]
        )
        self.assertEqual(ns.second_screen_plan(TWO, {"second-screen": "off"}), [])

    def test_single_screen_gets_the_page_over_the_picture(self):
        self.assertEqual(ns.second_screen_plan(TWO[:1], {"second-screen": "data"}), [(TWO[0]["name"], "overlay")])
        self.assertEqual(ns.second_screen_plan([], {"second-screen": "data"}), [])
        for mode in ("mirror", "scene", "off"):
            self.assertEqual(ns.second_screen_plan(TWO[:1], {"second-screen": mode}), [])

    def test_data_screen_off_means_no_data_page(self):
        for outputs in (TWO, TWO[:1]):
            self.assertEqual(ns.second_screen_plan(outputs, {"second-screen": "data"}, data_page=False), [])
        # the other modes are about pictures, not the data page
        self.assertEqual(
            ns.second_screen_plan(TWO, {"second-screen": "mirror"}, data_page=False),
            [("DP-1", "scene"), ("DP-2", "mirror")],
        )
        self.assertTrue(ns.data_page_wanted({}))
        self.assertFalse(ns.data_page_wanted({"NCZ_BLACKHOLE_DATA_SCREEN": "false"}))

    def test_three_screens(self):
        outs = TWO + [{"name": "DP-3", "x": 3840, "y": 0, "w": 1920, "h": 1080}]
        plan = ns.second_screen_plan(outs, {"second-screen": "data"})
        self.assertEqual([r for _, r in plan], ["scene", "data", "data"])

    def test_defaults_and_validation(self):
        self.assertEqual(ns.DEFAULTS["second-screen"], "data")
        self.assertEqual(ns.DEFAULTS["primary-output"], "")
        for good in ("data", "mirror", "scene", "off"):
            ns.validate_setting("second-screen", good)
        with self.assertRaises(SystemExit):
            ns.validate_setting("second-screen", "bogus")
        ns.validate_setting("primary-output", "")
        ns.validate_setting("primary-output", "DP-1")
        with self.assertRaises(SystemExit):
            ns.validate_setting("primary-output", "DP-1; rm")

    def test_only_blackhole(self):
        self.assertTrue(ns.is_blackhole("blackhole_gles3"))
        self.assertFalse(ns.is_blackhole("megacity_gles3"))


class ListOutputs(unittest.TestCase):
    def fake(self, text):
        return subprocess.CompletedProcess([], 0, stdout=text, stderr="")

    def test_parses_lines_and_skips_junk(self):
        text = "noise\noutput DP-1 0 0 2560 1440\noutput HDMI-A-1 2560 0 1920 1080\noutput bad name 1 2 3 4\noutput X;rm 0 0 1 1\n"
        with mock.patch.object(ns.subprocess, "run", return_value=self.fake(text)):
            outs = ns.list_outputs("/x", {})
        self.assertEqual([o["name"] for o in outs], ["DP-1", "HDMI-A-1"])
        self.assertEqual(outs[1]["x"], 2560)

    def test_duplicate_names_collapse(self):
        text = "output DP-1 0 0 1 1\noutput DP-1 5 5 1 1\n"
        with mock.patch.object(ns.subprocess, "run", return_value=self.fake(text)):
            self.assertEqual(len(ns.list_outputs("/x", {})), 1)

    def test_failure_is_empty(self):
        with mock.patch.object(ns.subprocess, "run", side_effect=OSError("no")):
            self.assertEqual(ns.list_outputs("/x", {}), [])
        with mock.patch.object(ns.subprocess, "run", side_effect=subprocess.TimeoutExpired("x", 1)):
            self.assertEqual(ns.list_outputs("/x", {}), [])

    def test_asks_for_the_listing_without_an_output(self):
        seen = {}

        def run(cmd, env=None, **kw):
            seen.update(env)
            return self.fake("")

        with mock.patch.object(ns.subprocess, "run", side_effect=run):
            ns.list_outputs("/x", {"NCZ_OUTPUT": "DP-1"})
        self.assertEqual(seen.get("NCZ_LIST_OUTPUTS"), "1")
        self.assertNotIn("NCZ_OUTPUT", seen)


class Supervisor(unittest.TestCase):
    def make(self, mode):
        sup = ns.Supervisor.__new__(ns.Supervisor)
        sup.settings = {"second-screen": mode, "primary-output": ""}
        sup.overrides = {}
        sup.hive_guard = mock.Mock()
        sup.hive_guard.restricted.return_value = False
        sup.extras = []
        sup.rt = Path(tempfile.mkdtemp())
        return sup

    def run_launch(self, mode):
        sup = self.make(mode)
        spawned = []

        class P:
            def __init__(self, env):
                self.env, self.pid = env, 4242

            def poll(self):
                return None

        def spawn(binary, env):
            spawned.append(env)
            return P(env)

        with mock.patch.object(ns, "find_binary", return_value="/bin/true"), mock.patch.object(
            ns, "build_child_env", side_effect=lambda *a, **k: {"BASE": "1"}
        ), mock.patch.object(ns, "list_outputs", return_value=TWO), mock.patch.object(
            ns, "terminate_group"
        ), mock.patch.object(sup, "spawn", side_effect=spawn):
            sup.launch("blackhole_gles3")
        return sup, spawned

    def test_data_mode_environment(self):
        sup, spawned = self.run_launch("data")
        self.assertEqual(len(spawned), 2)
        scene, data = spawned
        self.assertEqual(scene["NCZ_OUTPUT"], "DP-1")
        self.assertNotIn("NCZ_BLACKHOLE_SCREEN_ROLE", scene)
        self.assertEqual(data["NCZ_OUTPUT"], "DP-2")
        self.assertEqual(data["NCZ_BLACKHOLE_SCREEN_ROLE"], "data")
        self.assertEqual(scene["NCZ_BLACKHOLE_SESSION"], data["NCZ_BLACKHOLE_SESSION"])
        self.assertRegex(scene["NCZ_BLACKHOLE_SESSION"], r"^[0-9a-f]{2,40}$")
        self.assertEqual(len(sup.extras), 1)
        # the scene screen drops to captions only because the data screen carries the facts
        self.assertEqual(scene["NCZ_BLACKHOLE_FACT_LAYOUT"], "dual")
        self.assertNotIn("NCZ_BLACKHOLE_FACT_LAYOUT", data)

    def test_mirror_shares_the_seed(self):
        _, spawned = self.run_launch("mirror")
        self.assertEqual(spawned[0]["NCZ_BLACKHOLE_FIXED_SEED"], spawned[1]["NCZ_BLACKHOLE_FIXED_SEED"])
        self.assertNotIn("NCZ_BLACKHOLE_SCREEN_ROLE", spawned[1])
        self.assertNotIn("NCZ_BLACKHOLE_FACT_LAYOUT", spawned[0])   # every screen shows scene facts

    def test_off_and_single_screen_leave_the_launch_alone(self):
        _, spawned = self.run_launch("off")
        self.assertEqual(spawned, [{"BASE": "1"}])

    def test_other_hacks_never_get_a_second_screen(self):
        sup = self.make("data")
        spawned = []
        with mock.patch.object(ns, "find_binary", return_value="/bin/true"), mock.patch.object(
            ns, "build_child_env", return_value={"BASE": "1"}
        ), mock.patch.object(ns, "list_outputs", return_value=TWO) as lo, mock.patch.object(
            sup, "spawn", side_effect=lambda b, e: spawned.append(e) or mock.Mock(pid=1)
        ):
            sup.launch("megacity_gles3")
        lo.assert_not_called()
        self.assertEqual(spawned, [{"BASE": "1"}])

    def test_helper_that_cannot_start_keeps_the_scene(self):
        sup = self.make("data")
        calls = []

        def spawn(binary, env):
            calls.append(env)
            if len(calls) > 1:
                raise OSError("no")
            return mock.Mock(pid=1)

        with mock.patch.object(ns, "find_binary", return_value="/bin/true"), mock.patch.object(
            ns, "build_child_env", return_value={"BASE": "1"}
        ), mock.patch.object(ns, "list_outputs", return_value=TWO), mock.patch.object(sup, "spawn", side_effect=spawn):
            child = sup.launch("blackhole_gles3")
        self.assertIsNotNone(child)
        self.assertEqual(sup.extras, [])

    def test_tend_restarts_a_crashed_helper_then_gives_up(self):
        sup = self.make("data")
        proc = mock.Mock()
        proc.poll.return_value = 1
        x = {"name": "DP-2", "role": "data", "env": {}, "binary": "/b", "proc": proc, "began": 0.0, "restarts": 0}
        sup.extras = [x]
        with mock.patch.object(sup, "spawn", return_value=proc) as sp:
            for _ in range(3):
                self.assertFalse(sup.tend_extras())
            self.assertEqual(sp.call_count, 3)
            self.assertFalse(sup.tend_extras())
            self.assertIsNone(x["proc"])

    def test_clean_exit_after_a_while_is_a_dismissal(self):
        sup = self.make("data")
        proc = mock.Mock()
        proc.poll.return_value = 0
        sup.extras = [{"name": "DP-2", "role": "data", "env": {}, "binary": "/b", "proc": proc, "began": 0.0, "restarts": 0}]
        self.assertTrue(sup.tend_extras())


if __name__ == "__main__":
    unittest.main()
