/* SPDX-License-Identifier: Apache-2.0 */
#define _POSIX_C_SOURCE 200809L
#include "ncz_linux_relaunch.h"
#include <assert.h>

int main(void) {
    char seed[] = "NCZ_BLACKHOLE_SEED=7";
    char *initial[] = {"NCZ_BLACKHOLE_SCENE_LAST=single", seed, "NCZ_BLACKHOLE_RELAUNCHED=1", NULL};
    size_t slot;
    char **env = ncz_linux_relaunch_env(initial, &slot);
    seed[sizeof seed - 2] = '8';
    assert(env && slot == 2 && !strcmp(env[0], "NCZ_BLACKHOLE_SEED=7"));
    assert(!strcmp(env[1], "NCZ_BLACKHOLE_RELAUNCHED=1"));
    env[slot] = "NCZ_BLACKHOLE_SCENE_LAST=binary";
    assert(!env[slot + 1]);
    free(env[0]); free(env);
    char *plain[] = {NULL};
    env = ncz_linux_relaunch_env(plain, &slot);
    assert(env && slot == 1 && !env[slot]);
    free(env);
    return 0;
}
