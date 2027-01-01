# SPDX-License-Identifier: Apache-2.0
"""The explanatory pictures: in step with their sources and fit to be drawn."""

import itertools
import json
import pathlib
import sys
import xml.dom.minidom

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import bh_learn_gen as learn

OUT = learn.build()
SCREENS = json.loads(learn.SCREENS.read_text(encoding="utf-8"))
RENDERS = [i for i in OUT["items"] if i["kind"] == "render"]


def test_committed_file_is_current():
    assert learn.main(["--check"]) == 0


def test_every_scene_has_a_picture():
    # The Traveler is a film, and the comparison shows two scenes that have their
    # own pictures: neither is a scene the renders can be made from.
    assert set(SCREENS["scenes"]) - {"traveler", "birth-and-burst"} == {i["scene"] for i in RENDERS}


def test_every_phase_of_a_shown_scene_has_a_picture():
    for scene, sheet in SCREENS["scenes"].items():
        shown = {p for i in RENDERS if i["scene"] == scene for p in i["match"]}
        for phase in SCREENS["sheets"][sheet].get("phases", []):
            assert set(phase["match"]) & shown, (scene, phase["title"])


def test_merger_stills_follow_the_engine_stages():
    pictures = [i for i in RENDERS if i["scene"] == "merger"]
    assert {phase: i["id"] for i in pictures for phase in i["match"]} == {
        "inspiral": "merger-pair", "coalescence": "merger-pair", "ringdown": "merger-after"
    }
    assert len({i["title"] for i in pictures}) == 2


def test_callouts_and_labels_stay_inside_and_apart():
    for item in RENDERS:
        assert item["alt"] and item["caption"] and item["title"], item["id"]
        for side in ("left", "right"):
            ys = sorted(c["label"][1] for c in item["callouts"] if c["side"] == side)
            assert all(b - a >= 0.13 for a, b in itertools.pairwise(ys)), item["id"]
        for c in item["callouts"]:
            assert all(0 <= v <= 1 for v in c["at"] + c["label"]), item["id"]


def test_diagrams_stay_in_their_box_and_make_valid_svg():
    for item in OUT["items"]:
        if item["kind"] != "diagram":
            continue
        for shape in item["shapes"]:
            points = [shape[k] for k in ("a", "b", "c", "at") if k in shape]
            for x, y in points:
                assert 0 <= x <= 1600 and 0 <= y <= 1000, (item["id"], shape)
        xml.dom.minidom.parseString(learn.svg(OUT, item["id"]))


def test_a_callout_the_sheet_does_not_support_is_refused():
    sheet = SCREENS["sheets"]["scene-single"]
    with pytest.raises(SystemExit):
        learn.check_basis("the disk is made of cheese", sheet, {}, "test")
    with pytest.raises(SystemExit):
        learn.check_basis("fact:no-such-fact", sheet, {}, "test")
