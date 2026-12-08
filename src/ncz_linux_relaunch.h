/* SPDX-License-Identifier: Apache-2.0 */
#ifndef NCZ_LINUX_RELAUNCH_H
#define NCZ_LINUX_RELAUNCH_H
#include <stdlib.h>
#include <string.h>

static inline char **ncz_linux_relaunch_env(char *const *env, size_t *last_slot) {
    size_t n = 0, used = 0;
    while (env[n]) n++;
    char **copy = calloc(n + 3, sizeof *copy);
    if (!copy) return NULL;
    for (size_t i = 0; i < n; i++) {
        if (!strncmp(env[i], "NCZ_BLACKHOLE_SCENE_LAST=", sizeof "NCZ_BLACKHOLE_SCENE_LAST=" - 1) ||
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
#endif
