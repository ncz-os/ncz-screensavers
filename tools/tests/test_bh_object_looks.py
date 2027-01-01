# SPDX-License-Identifier: Apache-2.0
"""Every catalog object has its own default look, and no two look alike."""

import itertools
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import bh_looks_gen as looks  # noqa: E402

PUBLIC_PALETTES = set(looks.ALL) | {"eht"}


def signature(look, dark):
    """What the look changes on screen. A dormant hole draws no disk; the
    temperature is left out, it is too slight to tell two objects apart."""
    seen = [
        "incl",
        "companion",
        "companion_scale",
        "stars",
        "nebula",
        "hue",
        "separation",
        "ripples",
        "phase",
    ]
    if not dark:
        seen += ["palette", "disk_outer", "thickness", "jet_len"]
    return tuple(look[k] for k in seen)


def catalog_ids():
    ids = []
    for name in ("blackhole_objects.h", "blackhole_objects_gen.h"):
        ids += re.findall(
            r'\.catalog_id = "([^"]+)"', (ROOT / "src" / name).read_text()
        )
    return ids


def test_header_is_current():
    subprocess.run(
        [sys.executable, ROOT / "tools/bh_looks_gen.py", "--check"], check=True
    )


def test_every_object_has_a_look():
    rows = [rid for rid, _, _ in looks.build()]
    assert len(rows) == len(set(rows))
    assert set(catalog_ids()) == set(rows)


def test_no_two_objects_look_alike():
    for (a, la, da), (b, lb, db) in itertools.combinations(looks.build(), 2):
        assert signature(la, da or db) != signature(lb, da or db), f"{a} and {b}"


def test_only_public_palettes():
    assert {look["palette"] for _, look, _ in looks.build()} <= PUBLIC_PALETTES


def test_the_record_drives_the_look():
    table = {rid: look for rid, look, _ in looks.build()}
    for row in looks.gen.read_catalog():
        obj = looks.gen.build_object(row, looks.gen.read_sources(), [])
        if obj is None:
            continue
        look = table[row["id"]]
        if obj["elevation"] is not None:
            assert abs(look["incl"] - obj["elevation"]) < 0.1, row["id"]
        if obj["companion"] in looks.COMPANIONS and obj["group"] == "stellar":
            assert look["companion"] == obj["companion"], row["id"]
        if not obj["jet"]:
            assert look["jet_len"] == 22.2, row["id"]
