# SPDX-License-Identifier: Apache-2.0
"""A sheet's title is a name: the catalog's name cell also holds notes and
must not reach the screen."""

import json
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]
SHEETS = json.loads(
    (ROOT / "apple/Resources/blackhole-screens.json").read_text(encoding="utf-8")
)["sheets"]
# A full stop or semicolon that ends a clause; the ones inside designations
# (J120136.02) are followed by a digit.
SENTENCE = re.compile(r"[.;!?](\s|$)")


def test_every_title_is_a_short_proper_name():
    bad = {
        sid: s["title"]
        for sid, s in SHEETS.items()
        if not s["title"]
        or len(s["title"]) > 40
        or s["title"].count("(") != s["title"].count(")")
        or SENTENCE.search(s["title"])
    }
    assert not bad
