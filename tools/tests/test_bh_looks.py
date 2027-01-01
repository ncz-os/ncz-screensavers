#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""The look table (apple/Resources/blackhole-looks.json) covers every scene,
setting and catalog object, and agrees with the pictures.

The last test needs renders: `bh_looks_matrix.py run <build> <dir>`, then
BH_LOOKS_RENDERS=<dir> (and BH_LOOKS_TV_RENDERS for the Apple TV build).
"""

import json
import os
import pathlib
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import bh_looks_matrix as matrix
import bh_looks_table as made

TABLE = json.loads(matrix.TABLE.read_text(encoding="utf-8"))
OBJECTS = json.loads(made.CATALOG.read_text(encoding="utf-8"))["objects"]
SEEN = {
    scene: {key for keys in by_mode.values() for key in keys}
    for scene, by_mode in TABLE["looks"].items()
}


def test_every_scene_has_an_entry_for_each_mode():
    for scene in matrix.scenes():
        assert scene in TABLE["scenes"], (
            f"{scene}: not measured; see bh_looks_matrix.py"
        )
        assert {"voxel", "ray"} <= set(TABLE["looks"][scene]), scene


def test_every_setting_has_an_entry():
    offered = {key for name, _, _ in matrix.cases() if (key := matrix.key_of(name))}
    missing = offered - set(TABLE["settings"])
    assert not missing, f"not measured; see bh_looks_matrix.py: {sorted(missing)}"


def test_entries_name_only_listed_settings():
    for scene, keys in SEEN.items():
        assert keys <= set(TABLE["settings"]), scene


def test_every_object_has_a_valid_look():
    palettes = set(next(o for o in matrix.options() if o[0] == "palette")[5].split(","))
    assert set(TABLE["objects"]) == {item["id"] for item in OBJECTS}
    for item in OBJECTS:
        look, seen = TABLE["objects"][item["id"]], SEEN[item["scene"]]
        theme, style = look["theme"], look["style"]
        themed = "theme" in seen and item["id"] not in TABLE["unthemed"]
        assert theme in palettes if themed else theme == "", item["id"]
        assert not style or (style in made.STYLES and "style." + style in seen), item[
            "id"
        ]


@pytest.mark.parametrize(
    "variable,tv", [("BH_LOOKS_RENDERS", False), ("BH_LOOKS_TV_RENDERS", True)]
)
def test_table_agrees_with_the_renders(variable, tv):
    renders = os.environ.get(variable)
    if not renders:
        pytest.skip(f"set {variable} to a bh_looks_matrix.py run")
    assert matrix.check(pathlib.Path(renders), matrix.TABLE, tv) == []
