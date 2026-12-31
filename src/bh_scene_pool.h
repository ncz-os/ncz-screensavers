/* SPDX-License-Identifier: Apache-2.0 */
/* Which scenes scene=random may pick. */
#ifndef BH_SCENE_POOL_H
#define BH_SCENE_POOL_H
#include <string.h>

/* Fills ok[] with the scenes to pick from and returns how many. `*allowed` is
 * the number before the scene just left (`skip`) is taken out.
 *
 * Scenes this GPU could not draw smoothly are left out. When that would leave
 * nothing, the list says more about a busy moment than about the scenes, so it
 * is ignored: random stays random instead of always showing the same scene. */
static inline int bh_scene_pool(const char *const *all, int n, const int *heavy,
                                const char *skip, const char **ok, int *allowed)
{
    int usable = 0, k = 0;
    for (int i = 0; i < n; i++) usable += !heavy[i];
    *allowed = usable ? usable : n;
    for (int i = 0; i < n; i++) {
        if (usable && heavy[i]) continue;
        if (skip && !strcmp(skip, all[i])) continue;
        ok[k++] = all[i];
    }
    return k;
}
#endif
