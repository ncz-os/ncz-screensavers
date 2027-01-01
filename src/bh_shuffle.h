/* SPDX-License-Identifier: Apache-2.0 */
/* bh_shuffle.h - the "Randomize" control, shared by every host.
 *
 * A host keeps one number, the option `shuffle`. 0 means nothing was chosen.
 * Any other value picks a scene, a palette and a camera height, and seeds the
 * run. The engine uses a pick only for what the user has not set, so an
 * explicit choice is never changed or overwritten.
 *
 * On a press:
 *   unsigned pinned = ncz_bh_shuffle_pinned(user_value, ctx);
 *   uint32_t next = ncz_bh_randomize(previous, pinned, entropy);
 *   if (next) store shuffle=next and restart the view;
 * Header only, so C, C++, Objective-C and Swift hosts need no extra object. */
#ifndef BH_SHUFFLE_H
#define BH_SHUFFLE_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define NCZ_BH_SHUFFLE_SCENE   1u
#define NCZ_BH_SHUFFLE_PALETTE 2u
#define NCZ_BH_SHUFFLE_VIEW    4u
#define NCZ_BH_SHUFFLE_SEED    8u
#define NCZ_BH_SHUFFLE_ALL     15u

#define NCZ_BH_SHUFFLE_SCENES 20
#define NCZ_BH_SHUFFLE_PALETTES 13
#define NCZ_BH_SHUFFLE_VIEWS 5

typedef struct {
    const char *scene;    /* a value of the `scene` option */
    const char *palette;  /* a value of the `palette` option */
    int inclination;      /* degrees above the disk */
} NczBhShuffle;

static inline const char *ncz_bh_shuffle_scene_name(unsigned i)
{
    static const char *const names[NCZ_BH_SHUFFLE_SCENES] = {
        "single", "binary", "merger", "tidal-disruption", "galaxy-zoom", "three-body", "quasar",
        "pulsar", "magnetar", "xray-binary", "precessing-jets", "colliding-winds",
        "supernova-remnant", "type-ia", "wormhole", "birth-collapse", "birth-neutron",
        "core-collapse", "grb", "grb-far"};
    return names[i % NCZ_BH_SHUFFLE_SCENES];
}

static inline uint32_t ncz_bh_shuffle_mix(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

/* What `shuffle` stands for. The same number gives the same pick everywhere. */
static inline NczBhShuffle ncz_bh_shuffle_pick(uint32_t shuffle)
{
    static const char *const palettes[NCZ_BH_SHUFFLE_PALETTES] = {
        "stylized", "kipthorne", "thermal", "singularity", "slingshot",
        "whitehole", "eht", "psychedelic", "synthwave", "cygnus", "ember", "frost", "lilac"};
    static const int views[NCZ_BH_SHUFFLE_VIEWS] = {8, 22, 38, 55, 72};
    NczBhShuffle p;
    p.scene = ncz_bh_shuffle_scene_name(ncz_bh_shuffle_mix(shuffle ^ 0x5CE7E001u) % NCZ_BH_SHUFFLE_SCENES);
    p.palette = palettes[ncz_bh_shuffle_mix(shuffle ^ 0x9A1E7702u) % NCZ_BH_SHUFFLE_PALETTES];
    p.inclination = views[ncz_bh_shuffle_mix(shuffle ^ 0x71E30003u) % NCZ_BH_SHUFFLE_VIEWS];
    return p;
}

/* Which picks the user's own settings rule out. `user_value` returns what the
 * user set for an option name, or NULL when they set nothing. */
static inline unsigned ncz_bh_shuffle_pinned(const char *(*user_value)(void *ctx, const char *name), void *ctx)
{
    unsigned pinned = 0;
    const char *v = user_value(ctx, "scene");
    if (v && *v && strcmp(v, "random")) pinned |= NCZ_BH_SHUFFLE_SCENE;
    v = user_value(ctx, "preset"); /* a preset decides what is shown and its colors */
    if (v && *v) pinned |= NCZ_BH_SHUFFLE_SCENE | NCZ_BH_SHUFFLE_PALETTE;
    v = user_value(ctx, "palette");
    if (v && *v) pinned |= NCZ_BH_SHUFFLE_PALETTE;
    v = user_value(ctx, "cycle-palettes");
    if (v && *v) pinned |= NCZ_BH_SHUFFLE_PALETTE;
    v = user_value(ctx, "inclination");
    if (v && *v && atof(v) >= 0) pinned |= NCZ_BH_SHUFFLE_VIEW;
    v = user_value(ctx, "seed");
    if (v && *v && strtoul(v, NULL, 0) != 0) pinned |= NCZ_BH_SHUFFLE_SEED;
    return pinned;
}

/* The next value of `shuffle`: every pick the user left free differs from the
 * one before (before the first press: from the default palette). `entropy` is
 * any changing number, for example the clock. Returns 0 when the user's
 * settings leave nothing to change. */
static inline uint32_t ncz_bh_randomize(uint32_t previous, unsigned pinned, uint32_t entropy)
{
    if ((pinned & NCZ_BH_SHUFFLE_ALL) == NCZ_BH_SHUFFLE_ALL) return 0;
    NczBhShuffle was = ncz_bh_shuffle_pick(previous);
    if (!previous) { was.scene = ""; was.palette = "kipthorne"; was.inclination = -1; }
    for (uint32_t i = 1;; ++i) {
        uint32_t next = ncz_bh_shuffle_mix(entropy + i * 0x9E3779B9u);
        if (!next || next == previous) continue;
        NczBhShuffle p = ncz_bh_shuffle_pick(next);
        if (!(pinned & NCZ_BH_SHUFFLE_SCENE) && !strcmp(p.scene, was.scene)) continue;
        if (!(pinned & NCZ_BH_SHUFFLE_PALETTE) && !strcmp(p.palette, was.palette)) continue;
        if (!(pinned & NCZ_BH_SHUFFLE_VIEW) && p.inclination == was.inclination) continue;
        return next;
    }
}

#endif
