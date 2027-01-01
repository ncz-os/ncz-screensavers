"""Scenes this computer cannot show are not offered; saved choices stay valid."""

import importlib.machinery
import importlib.util
import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
loader = importlib.machinery.SourceFileLoader(
    "ns_unlisted", str(ROOT / "launcher/ncz-screensaver")
)
ns = importlib.util.module_from_spec(
    importlib.util.spec_from_loader(loader.name, loader)
)
loader.exec_module(ns)


class Unlisted(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        env = mock.patch.dict(
            os.environ,
            {
                "XDG_CACHE_HOME": self.tmp.name,
                "NCZ_SCREENSAVER_OPTIONS": str(
                    ROOT / "assets/screensaver-chooser/options"
                ),
                "NCZ_SCREENSAVER_PRESETS": str(
                    ROOT / "assets/screensaver-chooser/presets.tsv"
                ),
            },
        )
        env.start()
        self.addCleanup(env.stop)

    def offered(self):
        doc = ns.options_document("blackhole_gles3", {})
        choices = {r["name"]: r["choices"] for r in doc["options"]}
        return choices["scene"], [p["id"] for p in doc["presets"]]

    def test_wormhole_listed_only_once_built(self):
        scenes, presets = self.offered()
        self.assertNotIn("wormhole", scenes)
        self.assertNotIn("wormhole", presets)
        self.assertIn("pulsar", scenes)
        mark = Path(self.tmp.name, "ncz-os/blackhole/wormhole.ready")
        mark.parent.mkdir(parents=True)
        mark.write_text("1")
        scenes, presets = self.offered()
        self.assertIn("wormhole", scenes)
        self.assertIn("wormhole", presets)

    def test_saved_choice_is_still_accepted(self):
        row = next(
            r for r in ns.load_option_schema("blackhole_gles3") if r["name"] == "scene"
        )
        self.assertEqual(ns.normalize_option(row, "wormhole"), "wormhole")


if __name__ == "__main__":
    unittest.main()
