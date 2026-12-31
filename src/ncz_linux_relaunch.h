/* SPDX-License-Identifier: Apache-2.0 */
#ifndef NCZ_LINUX_RELAUNCH_H
#define NCZ_LINUX_RELAUNCH_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline char **ncz_linux_relaunch_env(char *const *env, size_t *last_slot) {
    size_t n = 0, used = 0;
    while (env[n]) n++;
    char **copy = calloc(n + 5, sizeof *copy);
    if (!copy) return NULL;
    for (size_t i = 0; i < n; i++) {
        if (!strncmp(env[i], "NCZ_BLACKHOLE_SCENE_LAST=", sizeof "NCZ_BLACKHOLE_SCENE_LAST=" - 1) ||
            !strncmp(env[i], "NCZ_BH_ENGINE=", sizeof "NCZ_BH_ENGINE=" - 1) ||
            !strncmp(env[i], "NCZ_BH_ENGINE_AT=", sizeof "NCZ_BH_ENGINE_AT=" - 1) ||
            !strncmp(env[i], "NCZ_BLACKHOLE_RELAUNCHED=", sizeof "NCZ_BLACKHOLE_RELAUNCHED=" - 1)) continue;
        copy[used] = strdup(env[i]);
        if (!copy[used]) {
            while (used) free(copy[--used]);
            free(copy);
            return NULL;
        }
        used++;
    }
    copy[used++] = "NCZ_BLACKHOLE_RELAUNCHED=1";
    *last_slot = used;
    return copy;
}

/* Keep the pre-roll options, but take these three values at exec time.
 * A pinned scene may have engine state and no previous-scene name. */
static inline int ncz_relaunch_update(char **tail, char values[3][128]) {
    static const char *const keys[] = {
        "NCZ_BLACKHOLE_SCENE_LAST", "NCZ_BH_ENGINE", "NCZ_BH_ENGINE_AT"
    };
    size_t used = 0;
    for (size_t i = 0; i < 3; ++i) {
        const char *value = getenv(keys[i]);
        if (!value) continue;
        int n = snprintf(values[i], 128, "%s=%s", keys[i], value);
        if (n < 0 || n >= 128) { tail[0] = NULL; return 0; }
        tail[used++] = values[i];
    }
    tail[used] = NULL;
    return 1;
}
#endif
