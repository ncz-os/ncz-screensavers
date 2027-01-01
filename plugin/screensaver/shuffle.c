/* SPDX-License-Identifier: Apache-2.0 */
/* The Randomize button of the settings page: src/bh_shuffle.h for Vala. */
#include "../../src/bh_shuffle.h"

struct stored { const char *scene, *preset, *palette, *cycle, *inclination, *seed; };

static const char *value(void *ctx, const char *name)
{
    const struct stored *s = ctx;
    return !strcmp(name, "scene") ? s->scene : !strcmp(name, "preset") ? s->preset :
           !strcmp(name, "palette") ? s->palette : !strcmp(name, "cycle-palettes") ? s->cycle :
           !strcmp(name, "inclination") ? s->inclination : !strcmp(name, "seed") ? s->seed : NULL;
}

uint32_t ncz_bh_next_shuffle(uint32_t previous, const char *scene, const char *preset, const char *palette,
                             const char *cycle, const char *inclination, const char *seed, uint32_t entropy)
{
    struct stored s = {scene, preset, palette, cycle, inclination, seed};
    return ncz_bh_randomize(previous, ncz_bh_shuffle_pinned(value, &s), entropy);
}
