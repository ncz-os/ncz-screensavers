// SPDX-License-Identifier: Apache-2.0
#include <cstdio>
#include "../ports/settings/preset_rules.h"

static int fails;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main()
{
    std::map<std::string, Values> p{{"ton", {{"scene", "quasar"}, {"mass", "6e10"}}}, {"look", {{"mass", "7"}}}};
    Values v{{"preset", ""}, {"scene", "random"}, {"mass", "auto"}};
    CHECK(!preset_sets(p, v, "scene"));
    pick_scene(p, v, "binary");
    pick_preset(p, v, "ton", "random");
    CHECK(v["scene"] == "random" && *preset_sets(p, v, "scene") == "quasar" && *preset_sets(p, v, "mass") == "6e10");
    pick_scene(p, v, "quasar");
    CHECK(v["preset"] == "ton");
    pick_scene(p, v, "binary");
    CHECK(v["preset"].empty() && v["scene"] == "binary" && !preset_sets(p, v, "mass"));
    pick_preset(p, v, "look", "random");
    CHECK(v["scene"] == "binary" && *preset_sets(p, v, "mass") == "7");
    pick_scene(p, v, "merger");
    CHECK(v["preset"] == "look");
    pick_preset(p, v, "ton", "random");
    pick_scene(p, v, "random");
    CHECK(v["preset"].empty() && v["scene"] == "random");
    return fails ? 1 : 0;
}
