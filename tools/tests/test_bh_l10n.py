# SPDX-License-Identifier: Apache-2.0
"""The app's translations: nothing missing, and the numbers are the English ones."""

import json
import os
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
import bh_l10n


class Translations(unittest.TestCase):
    def test_nothing_missing_and_numbers_match(self):
        # Keys with interpolations are only known to the compiler. Point
        # BH_STRINGSDATA at a build's intermediates to check those too.
        found = bh_l10n.problems(os.environ.get("BH_STRINGSDATA"))
        self.assertEqual(
            found, [], f"{len(found)} problems; run tools/bh_l10n.py translate"
        )

    def test_controls_are_collected_without_a_build(self):
        keys = bh_l10n.control_keys()
        self.assertIn("Sleep timer", keys)
        self.assertIn("Past the pair", keys)
        self.assertIn("Now: %@", keys)
        catalog = bh_l10n.catalog()["strings"]
        self.assertFalse(keys - catalog.keys())
        if (bh_l10n.APP / "TVScreen.swift").exists():
            self.assertIn("Coming up", keys)
            self.assertIn("Quiet scenes: %@ minutes", keys)
            self.assertIn("Auto-advance scenes: On", keys)
        for key in bh_l10n.audio_keys() | bh_l10n.tour_keys() | bh_l10n.tv_keys():
            for language in bh_l10n.LANGUAGES:
                self.assertIsNone(bh_l10n.wrong(key, bh_l10n.unit(catalog[key], language),
                                                language),
                                  (key, language))

    def test_engine_names_in_badges_and_actions(self):
        catalog = bh_l10n.catalog()["strings"]
        for language in bh_l10n.LANGUAGES:
            for name, action in [("Ray", "Switches to Ray."), ("Voxel", "Selects Voxel.")]:
                label = bh_l10n.unit(catalog[name], language)
                for key in ("Ray + Voxel", f"{name} now ⇄", f"switches to {name}", action,
                            "Voxel is active while Ray prepares."):
                    self.assertIn(label, bh_l10n.unit(catalog[key], language), (key, language))

    def test_every_translation_is_marked_as_a_draft(self):
        for key, entry in bh_l10n.catalog()["strings"].items():
            for language, value in entry.get("localizations", {}).items():
                self.assertEqual(
                    value["stringUnit"]["state"], "needs_review", (language, key)
                )

    def test_siri_phrases_are_complete(self):
        path = bh_l10n.APP / "AppShortcuts.xcstrings"
        strings = json.loads(path.read_text())["strings"]
        for key, entry in strings.items():
            said = entry["localizations"]
            self.assertEqual(sorted(said), sorted([*bh_l10n.LANGUAGES, "en"]), key)
            english = said["en"]["stringSet"]["values"]
            for language, value in said.items():
                phrases = value["stringSet"]["values"]
                self.assertEqual(len(phrases), len(english), (language, key))
                for phrase, source in zip(phrases, english, strict=True):
                    self.assertEqual(
                        sorted(bh_l10n.re.findall(r"\$\{\w+\}", phrase)),
                        sorted(bh_l10n.re.findall(r"\$\{\w+\}", source)),
                        (language, phrase),
                    )
                    self.assertIn("${applicationName}", phrase)

    def test_visible_siri_example_is_registered(self):
        path = bh_l10n.APP / "AppShortcuts.xcstrings"
        phrases = json.loads(path.read_text())["strings"]["What am I seeing in ${applicationName}"]["localizations"]
        key = next(k for k in bh_l10n.catalog()["strings"] if k.startswith("Or say to Siri: “What am I looking"))
        entry = bh_l10n.catalog()["strings"][key]
        for language, values in phrases.items():
            example = key if language == "en" else bh_l10n.unit(entry, language)
            self.assertTrue(any(text.replace("${applicationName}", "NCZ Black Hole") in example
                                for text in values["stringSet"]["values"]), language)

    def test_mass_endpoints(self):
        key = next(k for k in bh_l10n.option_keys() if k.startswith("auto: a random mass"))
        entry = bh_l10n.catalog()["strings"][key]
        for language, suffix in [("ja", "億"), ("zh-Hans", "亿")]:
            value = bh_l10n.unit(entry, language)
            self.assertIsNone(bh_l10n.wrong(key, value))
            self.assertIn("100" + suffix, value.replace(" ", ""))
            self.assertIn("1000" + suffix, value.replace(" ", ""))
            self.assertIn("numbers", bh_l10n.wrong(key, value.replace("1000", "100")))

    def test_the_refusals(self):
        self.assertIsNone(bh_l10n.wrong("M87* is 6.5 billion", "M87* 是 6.5 十亿"))
        self.assertIn("numbers", bh_l10n.wrong("6.5 billion", "65亿"))
        self.assertIn("numbers", bh_l10n.wrong("1,200 pc", "1.200 pc"))
        self.assertIn("designations", bh_l10n.wrong("near M87", "nahe 87"))
        self.assertIn("specifiers", bh_l10n.wrong("%lld min", "min"))
        self.assertEqual(bh_l10n.wrong("Mass", ""), "empty")
        self.assertIsNone(bh_l10n.wrong("on December 27, 2004", "2004年12月27日"))
        self.assertIn("numbers", bh_l10n.wrong("on December 27", "1月27日"))

    def test_the_option_table_is_read_whole(self):
        rows = bh_l10n.options()
        names = bh_l10n.re.findall(
            r'\{\s*"([\w-]+)",\s*NCZ_OPT_', bh_l10n.OPTIONS.read_text()
        )
        self.assertEqual(len(rows), len(names))
        self.assertTrue(
            all(label and group for label, _, group, _ in rows), "a row was misread"
        )


if __name__ == "__main__":
    unittest.main()
