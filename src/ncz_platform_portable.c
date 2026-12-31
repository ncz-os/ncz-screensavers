/* SPDX-License-Identifier: Apache-2.0 */
/* Platform hooks for the standalone SDL window. */
#include "ncz_platform_portable.h"
#include "ncz_preset_io.h"
#include "ncz_platform.h"
#include "gles3_harness_hooks.h"
#include "ncz_time_offset.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static int frame_width, frame_height;

double ncz_now(void)
{
    return (double)SDL_GetTicksNS() * 1e-9;
}

uint32_t ncz_seed(void)
{
    uint32_t seed = SDL_rand_bits();
    return seed ? seed : 1;
}

static int packaged_path(const char *dir, const char *name, char *out, size_t cap)
{
    const char *base = SDL_GetBasePath();
    if (!base || !name || !out || !cap) return 0;
    int n = snprintf(out, cap, "%s%s/%s", base, dir, name);
    return n > 0 && (size_t)n < cap;
}

int ncz_asset_path(const char *name, char *out, int cap)
{
    if (!name || !out || cap <= 0) return 0;
    const char *dir = ncz_path_env("NCZ_ASSET_DIR");
    if (dir && *dir) {
        int n = snprintf(out, (size_t)cap, "%s/%s", dir, name);
        return n > 0 && n < cap;
    }
    return packaged_path("shaders", name, out, (size_t)cap);
}

int ncz_packaged_preset_dir(const char *group, char *out, size_t cap)
{
    return packaged_path("presets", group, out, cap);
}

void ncz_harness_attach_frame_size(int w, int h)
{
    if (w > 0) frame_width = w;
    if (h > 0) frame_height = h;
}

void ncz_frame_size(int *w, int *h)
{
    if (w) *w = frame_width;
    if (h) *h = frame_height;
}

void ncz_log_diag(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    fputs("[diag] ", stderr);
    vfprintf(stderr, fmt, args);
    fputc('\n', stderr);
    fflush(stderr);
    va_end(args);
}

int ncz_env_read_int(const char *key, int *out)
{
    (void)key;
    (void)out;
    return 0;
}

long long ncz_time_offset_budget_ns(void)
{
    return 0;
}

int ncz_time_offset_budget_changed(void)
{
    return 0;
}
