/* SPDX-License-Identifier: Apache-2.0 */
#include <stdio.h>
#include "../src/bh_scene_pool.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    static const char *const all[] = { "single", "binary", "merger", "quasar" };
    const char *ok[4];
    int allowed, none[4] = { 0 }, some[4] = { 0, 1, 1, 0 }, one[4] = { 0, 1, 1, 1 }, every[4] = { 1, 1, 1, 1 };

    CHECK(bh_scene_pool(all, 4, none, NULL, ok, &allowed) == 4 && allowed == 4);
    CHECK(bh_scene_pool(all, 4, none, "binary", ok, &allowed) == 3 && allowed == 4);
    CHECK(!strcmp(ok[0], "single") && !strcmp(ok[1], "merger") && !strcmp(ok[2], "quasar"));
    CHECK(bh_scene_pool(all, 4, some, NULL, ok, &allowed) == 2 && allowed == 2 && !strcmp(ok[1], "quasar"));
    CHECK(bh_scene_pool(all, 4, one, NULL, ok, &allowed) == 1 && allowed == 1 && !strcmp(ok[0], "single"));
    /* Every scene marked: all are offered again, and the last one still is not repeated. */
    CHECK(bh_scene_pool(all, 4, every, NULL, ok, &allowed) == 4 && allowed == 4);
    CHECK(bh_scene_pool(all, 4, every, "single", ok, &allowed) == 3 && allowed == 4 && !strcmp(ok[0], "binary"));
    return fails ? 1 : 0;
}
