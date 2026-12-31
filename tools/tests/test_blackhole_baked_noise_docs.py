#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Contract for docs/blackhole/baked-noise-20261029/.

The task asked for BEFORE/AFTER stills with a mean-abs-diff number per pair,
frame time before/after on a weak-class GPU, and an explanation of the
direction-space noise decision. This test pins that the evidence directory
ships all of it, so the documentation cannot drift away from the feature:

  1. One JPEG contact sheet per preset (enhanced, schwarzschild, cygnus),
     each small enough for the repository.
  2. The README carries the mean-abs-diff for every (preset, t) pair and the
     frame-time table.
  3. The README states the honest frame-time result (the baked path is not
     claimed to be faster on the measured host) and the direction-space
     reason for keeping skyNoise procedural.
"""

import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
DOCS = ROOT / "docs" / "blackhole" / "baked-noise-20261029"
PRESETS = ("enhanced", "schwarzschild", "cygnus")
TIMES = (6, 12, 24)


class BakedNoiseEvidence(unittest.TestCase):
    def test_contact_sheets_present_and_small(self):
        for preset in PRESETS:
            sheet = DOCS / f"{preset}-before-after.jpg"
            self.assertTrue(sheet.is_file(), f"missing {sheet.name}")
            # The repo keeps contact sheets, not full-res PNGs.
            self.assertLess(
                sheet.stat().st_size,
                400 * 1024,
                f"{sheet.name} is {sheet.stat().st_size} bytes; keep it under 400 KiB",
            )

    def test_readme_has_a_diff_for_every_pair(self):
        text = (DOCS / "README.md").read_text()
        for preset in PRESETS:
            for t in TIMES:
                self.assertRegex(
                    text,
                    rf"(?m)^\|\s*{re.escape(preset)}\b.*\|\s*{t}\s*\|",
                    f"no mean-abs-diff row for {preset}",
                )

    def test_readme_reports_frame_time_and_the_honest_verdict(self):
        text = (DOCS / "README.md").read_text()
        self.assertIn("ms / frame", text)
        self.assertRegex(text, r"BEFORE \(procedural\)\s*\|\s*\d")
        self.assertRegex(text, r"AFTER, baked\s*\|\s*\d")
        # The measurement did NOT show a speed-up on the weak-class GPU, and
        # the docs must say so rather than claim one.
        self.assertIn("not** faster", text)

    def test_readme_explains_the_direction_space_decision(self):
        text = (DOCS / "README.md").read_text()
        self.assertIn("skyNoise", text)
        self.assertIn("procedural", text)
        self.assertRegex(text, r"seam", )

    def test_option_help_does_not_claim_a_speedup(self):
        """The help text is user-facing; it must not promise a cheaper frame
        that the weak-class measurement did not show."""
        for rel in (
            "src/blackhole_opts.h",
            "assets/screensaver-chooser/options/blackhole.tsv",
        ):
            text = (ROOT / rel).read_text()
            self.assertNotIn(
                "the frame is cheaper",
                text,
                f"{rel} still promises a cheaper frame",
            )


if __name__ == "__main__":
    unittest.main()
