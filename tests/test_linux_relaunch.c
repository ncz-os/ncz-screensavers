/* SPDX-License-Identifier: Apache-2.0 */
#define _POSIX_C_SOURCE 200809L
#include "ncz_linux_relaunch.h"
#include <assert.h>

int main(void) {
    char seed[] = "NCZ_BLACKHOLE_SEED=7";
    char *initial[] = {"NCZ_BLACKHOLE_SCENE_LAST=single", seed, "NCZ_BLACKHOLE_RELAUNCHED=1",
                       "NCZ_BH_ENGINE=stale", "NCZ_BH_ENGINE_AT=1", NULL};
    size_t slot;
    char **env = ncz_linux_relaunch_env(initial, &slot);
    seed[sizeof seed - 2] = '8';
    assert(env && slot == 2 && !strcmp(env[0], "NCZ_BLACKHOLE_SEED=7"));
    assert(!strcmp(env[1], "NCZ_BLACKHOLE_RELAUNCHED=1"));
    char values[3][128];
    setenv("NCZ_BLACKHOLE_SCENE_LAST", "binary", 1);
    setenv("NCZ_BH_ENGINE", "1 3 2 40 8", 1);
    setenv("NCZ_BH_ENGINE_AT", "1234", 1);
    assert(ncz_relaunch_update(env + slot, values));
    assert(!strcmp(env[slot], "NCZ_BLACKHOLE_SCENE_LAST=binary"));
    assert(!strcmp(env[slot + 1], "NCZ_BH_ENGINE=1 3 2 40 8"));
    assert(!strcmp(env[slot + 2], "NCZ_BH_ENGINE_AT=1234") && !env[slot + 3]);
    free(env[0]); free(env);
    char *plain[] = {NULL};
    env = ncz_linux_relaunch_env(plain, &slot);
    assert(env && slot == 1 && !env[slot]);
    unsetenv("NCZ_BLACKHOLE_SCENE_LAST");
    assert(ncz_relaunch_update(env + slot, values));
    assert(!strcmp(env[slot], "NCZ_BH_ENGINE=1 3 2 40 8"));
    assert(!strcmp(env[slot + 1], "NCZ_BH_ENGINE_AT=1234") && !env[slot + 2]);
    free(env);
    return 0;
}
