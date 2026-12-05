/* SPDX-License-Identifier: Apache-2.0 */
#ifndef NCZ_COMPAT_H
#define NCZ_COMPAT_H

#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL_stdinc.h>

#define strcasecmp SDL_strcasecmp
#define strncasecmp SDL_strncasecmp
#define strcasestr SDL_strcasestr
#define strtok_r SDL_strtok_r

#ifdef _WIN32
static inline int ncz_setenv(const char *name, const char *value, int overwrite)
{
    if (!overwrite && getenv(name)) return 0;
    if (_putenv_s(name, value) != 0) return -1;
    return SDL_SetEnvironmentVariable(SDL_GetEnvironment(), name, value, true) ? 0 : -1;
}
#define setenv ncz_setenv
#endif

#endif
