# SPDX-License-Identifier: Apache-2.0
"""A star with a black hole is a "binary" in the catalog; it must not get the
picture of two black holes."""

import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import bh_objects_gen as gen

SHEETS = json.loads(
    (ROOT / "apple/Resources/blackhole-screens.json").read_text(encoding="utf-8")
)["sheets"]
BINARY = {
    sid: s for sid, s in SHEETS.items() if s["scene"] in ("binary", "binary-candidate")
}


def shown(sid):
    return SHEETS[sid].get("picture", SHEETS[sid]["scene"])


def test_every_binary_entry_says_what_it_may_show():
    assert BINARY
    assert not [sid for sid, s in BINARY.items() if "picture" not in s]


def test_only_black_hole_pairs_get_the_two_hole_picture():
    pairs = {
        gen.preset_id(r["id"])
        for r in gen.read_catalog()
        if gen.SMBH_BINARY.search(r["class"])
    } | {"scene-binary"}
    assert {sid for sid in SHEETS if shown(sid) == "binary"} == pairs & set(BINARY)


def test_cygnus_x1_shows_its_own_scene():
    assert shown("cygnus-x-1") == "xray-binary"


def test_star_and_hole_systems_show_no_other_binary():
    for sid in ("v404-cyg", "gaia-bh1", "a0620-00", "lmc-x1", "gw230529"):
        assert shown(sid) == "", sid
