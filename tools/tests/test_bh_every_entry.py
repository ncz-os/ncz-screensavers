#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Every scene and catalog entry of the Apple apps shows what it names.

The app's scene list, the engine's, the catalog, the presets and the featured
views have to agree, and a scene with no Voxel view has to be named as such so
that a device without ray tracing does not list it.
"""

import json
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]
OPTIONS = ROOT / "assets" / "screensaver-chooser" / "options"


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def app_scenes():
    body = read("ports/ios/app/Scenes.swift").split("enum SceneKind", 1)[1]
    body = body.split("var id:", 1)[0]
    scenes = {}
    for line in re.findall(r"^\s*case (.+)$", body, re.M):
        for part in line.split(","):
            name, _, raw = part.strip().partition(" = ")
            scenes[name] = raw.strip('"') or name
    return scenes


def engine_scenes():
    body = read("ports/ios/engine/bh_mobile.c").split("SCENES[] = {", 1)[1]
    return set(re.findall(r'"([^"]+)"', body.split("NULL", 1)[0]))


def only_rays():
    scenes = app_scenes()
    text = read("ports/ios/app/Scenes.swift")
    listed = re.search(r"static let onlyRays: Set<SceneKind> = \[([^\]]*)\]", text)
    return {scenes[name.strip().lstrip(".")] for name in listed.group(1).split(",")}


def test_app_and_engine_list_the_same_scenes():
    # The Traveler is drawn by the app's own code.
    assert set(app_scenes().values()) - {"traveler"} == engine_scenes()


def test_scenes_with_no_voxel_view_are_named():
    engine = read("src/gles3_blackhole.c")
    assert "if(g_b.sc.scene==BH_SC_WORMHOLE)mode=BHE_RAYMARCH; /* traced only */" in engine
    assert only_rays() == {"wormhole"}
    assert "const int stand_in=g_b.sc.scene!=BH_SC_WORMHOLE;" in engine


def test_every_catalog_entry_names_a_listed_scene():
    data = json.loads((OPTIONS / "featured" / "blackhole-catalog.json").read_text())
    assert len(data["objects"]) > 150
    scenes = set(app_scenes().values())
    for entry in data["objects"]:
        assert entry["scene"] in scenes, entry["id"]
        # An entry of a scene a device may not list would have to be hidden too.
        assert entry["scene"] not in only_rays(), entry["id"]
        preset = (OPTIONS / "presets" / "blackhole" / f"{entry['id']}.conf").read_text()
        assert re.findall(r"^scene=(\S+)", preset, re.M) == [entry["scene"]], entry["id"]


def test_every_featured_view_names_a_listed_scene():
    data = json.loads((OPTIONS / "featured" / "blackhole.json").read_text())
    for view in data["featured"]:
        assert view["scene"] in set(app_scenes().values()), view["id"]


def test_the_ray_floor_is_the_engines():
    policy = read("ports/ios/engine/bh_mobile_policy.h")
    floor = re.search(r"#else\s+#define BHM_RAY_FLOOR_A (\d+)", policy).group(1)
    assert f"return chip >= {floor}\n" in read("ports/ios/app/Scenes.swift")


def test_siri_and_the_menus_list_only_what_can_be_shown():
    siri = read("ports/ios/app/SiriIntents.swift")
    assert "SceneKind.allCases.map" not in siri
    panels = read("ports/ios/app/Panels.swift")
    assert "SceneKind.allCases.filter { model.renderer.offers($0) }" in panels
    assert "rows(offeredViews, of: across)" in panels
