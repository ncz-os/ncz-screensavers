#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import bh_credits_gen as gen


class Credits(unittest.TestCase):
    def setUp(self):
        self.base, self.extra = gen.load()

    def test_header_is_current(self):
        self.assertEqual(
            gen.HEADER.read_text("utf-8"), gen.header(self.base, self.extra)
        )

    def test_code_is_a_version_2_symbol_with_its_quiet_zone(self):
        qr = self.extra["qr"]
        # 25 modules (version 2) inside one light module on every side.
        self.assertEqual([len(row) for row in qr], [27] * 27)
        self.assertEqual(qr[0] + qr[-1], "0" * 54)
        self.assertTrue(all(row[0] == row[-1] == "0" for row in qr))
        for x, y in ((1, 1), (19, 1), (1, 19)):
            finder = [row[x : x + 7] for row in qr[y : y + 7]]
            self.assertEqual(finder[0], "1111111")
            self.assertEqual(finder[1], "1000001")
            self.assertEqual(finder[2], "1011101")

    def test_dropped_lines_exist(self):
        lines = {x for s in self.base["sections"] for x in s["lines"]}
        for platform in ("ios", "windows"):
            self.assertLessEqual(set(self.extra[platform]["drop"]), lines)

    def test_license_texts_match_the_files(self):
        for platform in ("ios", "windows"):
            for section in self.extra[platform]["sections"]:
                if "file" not in section:
                    continue
                text = (gen.ROOT / section["file"]).read_text("utf-8")
                text = re.sub(r"(?m)^// ?", "", text)
                paragraphs = [
                    " ".join(x.split()) for x in re.split(r"\n\s*\n", text) if x.strip()
                ]
                self.assertEqual(section["lines"], paragraphs, section["file"])

    def test_about_and_credits_do_not_repeat_each_other(self):
        """About says what the app is; Credits holds attributions and licenses."""
        about = (gen.ROOT / "ports/ios/app/AboutView.swift").read_text("utf-8")
        sections = self.base["sections"] + [
            s for p in ("ios", "windows") for s in self.extra[p]["sections"]
        ]
        credits = " ".join(line for s in sections for line in s["lines"]).lower()
        said = [
            sentence.lower()
            for text in re.findall(r'"((?:[^"\\\n]|\\.)*)"', about)
            for sentence in re.split(r"(?<=[.!?])\s+", text)
            if len(sentence) >= 20
        ]
        self.assertGreater(len(said), 10)
        for sentence in said:
            self.assertNotIn(sentence, credits)
        # The same things said in other words.
        for topic in ("collects no data", "machine draft", "black hole, by "):
            self.assertNotIn(topic, credits)
        # License texts are shown in one place only.
        self.assertNotIn('subdirectory: "licenses"', about)


if __name__ == "__main__":
    unittest.main()
