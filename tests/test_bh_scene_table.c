/* SPDX-License-Identifier: Apache-2.0 */
/* The scene registry of blackhole_scenes.h must be complete and in one order. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "bh_engine.h"
#include "blackhole_scenes.h"
#include "bh_check.h"

int main(void)
{
    char list[] = BH_SCENES;
    char *name = strtok(list, ",");
    int i;

    BH_CHECK(BH_SC_COUNT <= BHE_SCENES);
    for (i = 0; i < BH_SC_COUNT; i++) {
        BH_CHECK(name != NULL);
        if (!name) break;
        BH_CHECK(bh_scene_id(name) == i);
        BH_CHECK(i == BH_SC_SINGLE || bh_object_class(i)[0] != 0);
        BH_CHECK(BH_SC_ZOOM[i] > 0.f);
        BH_CHECK(BH_SC_FLY[i] == 0 ? i == BH_SC_SINGLE : 1);
        /* Every scene names the engines that can draw it. */
        BH_CHECK(bh_scene_engines(i) && !(bh_scene_engines(i) & ~BH_ENGINE_BOTH));
        BH_CHECK(bh_scene_engines(i) != BH_ENGINE_RAY || i == BH_SC_WORMHOLE);
        name = strtok(NULL, ",");
    }
    BH_CHECK(name != NULL && !strcmp(name, "random"));
    return 0;
}
