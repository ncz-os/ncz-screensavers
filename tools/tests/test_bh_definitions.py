# SPDX-License-Identifier: Apache-2.0
"""The terms the data screens cycle through: each with its words and source."""

import json
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
DATA = json.loads(
    (ROOT / "apple/Resources/blackhole-screens.json").read_text(encoding="utf-8")
)


def test_every_definition_is_complete_and_sourced():
    ids = [d["id"] for d in DATA["definitions"]]
    assert ids and len(ids) == len(set(ids))
    for d in DATA["definitions"]:
        assert d["group"] in ("black-holes", "astronomy", "distances"), d["id"]
        assert d["term"] and all(d["text"]), d["id"]
        assert d["sources"] and set(d["sources"]) <= set(DATA["sources"]), d["id"]
        assert set(d.get("match", [])) <= set(DATA["scenes"]), d["id"]


def test_the_look_back_line_names_the_object_and_the_years():
    text = DATA["lookBack"]["text"]
    assert "{object}" in text and "{years}" in text
