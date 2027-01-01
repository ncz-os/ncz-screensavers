/* SPDX-License-Identifier: Apache-2.0 */
/* The Randomize control: free choices always change, the user's never do. */
#include "../src/bh_shuffle.h"
#include <assert.h>
#include <stdio.h>

static const char *none(void *ctx, const char *name) { (void)ctx; (void)name; return NULL; }
static const char *one(void *ctx, const char *name)
{
    const char *const *pair = ctx;
    return strcmp(name, pair[0]) ? NULL : pair[1];
}
static unsigned pins(const char *name, const char *value)
{
    const char *pair[2] = {name, value};
    return ncz_bh_shuffle_pinned(one, pair);
}

int main(void)
{
    assert(ncz_bh_shuffle_pinned(none, NULL) == 0);
    assert(pins("scene", "random") == 0 && pins("inclination", "-1") == 0 && pins("seed", "0") == 0);
    assert(pins("scene", "pulsar") == NCZ_BH_SHUFFLE_SCENE);
    assert(pins("preset", "m87") == (NCZ_BH_SHUFFLE_SCENE | NCZ_BH_SHUFFLE_PALETTE));
    assert(pins("palette", "eht") == NCZ_BH_SHUFFLE_PALETTE);
    assert(pins("cycle-palettes", "eht,thermal") == NCZ_BH_SHUFFLE_PALETTE);
    assert(pins("inclination", "30") == NCZ_BH_SHUFFLE_VIEW);
    assert(pins("seed", "7") == NCZ_BH_SHUFFLE_SEED);
    for (unsigned pinned = 0; pinned < NCZ_BH_SHUFFLE_ALL; ++pinned) {
        uint32_t shuffle = 0;
        NczBhShuffle was = {"", "kipthorne", -1};
        for (int press = 0; press < 5000; ++press) {
            /* a clock that does not move still gives a new pick */
            uint32_t next = ncz_bh_randomize(shuffle, pinned, 1234u);
            assert(next && next != shuffle);
            NczBhShuffle now = ncz_bh_shuffle_pick(next);
            if (!(pinned & NCZ_BH_SHUFFLE_SCENE)) assert(strcmp(now.scene, was.scene));
            if (!(pinned & NCZ_BH_SHUFFLE_PALETTE)) assert(strcmp(now.palette, was.palette));
            if (!(pinned & NCZ_BH_SHUFFLE_VIEW)) assert(now.inclination != was.inclination);
            shuffle = next;
            was = now;
        }
    }
    assert(ncz_bh_randomize(99, NCZ_BH_SHUFFLE_ALL, 1) == 0);
    int seen[NCZ_BH_SHUFFLE_SCENES] = {0};
    for (uint32_t s = 1; s < 4000; ++s)
        for (unsigned i = 0; i < NCZ_BH_SHUFFLE_SCENES; ++i)
            if (!strcmp(ncz_bh_shuffle_pick(s).scene, ncz_bh_shuffle_scene_name(i))) seen[i] = 1;
    for (unsigned i = 0; i < NCZ_BH_SHUFFLE_SCENES; ++i) assert(seen[i]);
    puts("ok");
    return 0;
}
