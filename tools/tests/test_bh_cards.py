# SPDX-License-Identifier: Apache-2.0
"""Every scene and featured card the apps offer has a picture in the master set."""

import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CARDS = ROOT / "apple/Resources/cards"

# The sightseeing journey is drawn by the mobile host alone, so the capture tool cannot make its card.
NOT_CAPTURABLE = {"traveler"}


def listed():
    return [
        item["id"]
        for item in json.loads((ROOT / "data/blackhole-cards.json").read_text())[
            "items"
        ]
    ]


def scenes():
    source = (ROOT / "ports/ios/engine/bh_mobile.c").read_text()
    table = re.search(r"SCENES\[\] = \{(.*?)NULL\}", source, re.S).group(1)
    return set(re.findall(r'"([a-z0-9-]+)"', table)) - NOT_CAPTURABLE


def featured():
    path = ROOT / "assets/screensaver-chooser/options/featured/blackhole.json"
    titles = [f["title"] for f in json.loads(path.read_text())["featured"]]
    return {
        "featured-" + re.sub(r"[^a-z0-9]+", "-", t.lower()).strip("-") for t in titles
    }


def test_every_card_has_a_recipe():
    assert set(listed()) == scenes() | featured()
    assert len(listed()) == len(set(listed()))


def test_every_recipe_has_its_picture():
    assert sorted(p.name for p in CARDS.glob("*.jpg")) == sorted(
        f"card-{i}.jpg" for i in listed()
    )
