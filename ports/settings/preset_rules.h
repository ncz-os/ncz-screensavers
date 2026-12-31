// SPDX-License-Identifier: Apache-2.0
// How a preset and the saved settings share the settings file. A preset overrides
// what is saved, except the scene: whichever of the two was picked last wins, so
// the file never holds a preset together with a different scene. The engine applies
// the same rule to older files (preset_hides_scene in src/ncz_harness_cfg.c).
#ifndef NCZ_PRESET_RULES_H
#define NCZ_PRESET_RULES_H
#include <map>
#include <string>

using Values = std::map<std::string, std::string>;

// Value `key` has in the preset, or null when the preset leaves it alone.
inline const std::string *preset_sets(const std::map<std::string, Values> &presets, const Values &val, const std::string &key)
{
    auto id = val.find("preset");
    if (id == val.end()) return nullptr;
    auto p = presets.find(id->second);
    if (p == presets.end()) return nullptr;
    auto v = p->second.find(key);
    return v == p->second.end() ? nullptr : &v->second;
}

inline void pick_scene(const std::map<std::string, Values> &presets, Values &val, const std::string &scene)
{
    const std::string *theirs = preset_sets(presets, val, "scene");
    if (theirs && *theirs != scene) val["preset"].clear();
    val["scene"] = scene;
}

inline void pick_preset(const std::map<std::string, Values> &presets, Values &val, const std::string &id, const std::string &scene_default)
{
    val["preset"] = id;
    if (preset_sets(presets, val, "scene")) val["scene"] = scene_default;
}
#endif
