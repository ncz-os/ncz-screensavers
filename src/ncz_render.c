/* SPDX-License-Identifier: Apache-2.0 */
#include "ncz_render.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef NCZ_SDL
#include "ncz_compat.h"
#else
#include <strings.h>
#endif

int ncz_render_size(int nw, int nh, double scale, int max_h, int *rw, int *rh) {
    if (nw < 2 || nh < 2) { *rw = nw; *rh = nh; return 0; }
    if (!(scale >= 0.25)) scale = 0.25;
    if (scale > 1.0) scale = 1.0;
    if (scale >= 0.9999 && (max_h <= 0 || nh <= max_h)) { *rw = nw; *rh = nh; return 0; }
    double w = nw * scale, h = nh * scale;
    if (max_h > 0 && h > max_h) {
        double k = (double)max_h / h;
        w *= k;
        h = max_h;
    }
    int ow = ((int)floor(w + 0.5)) & ~1;
    int oh = ((int)floor(h + 0.5)) & ~1;
    if (ow < 2) ow = 2;
    if (oh < 2) oh = 2;
    if (ow >= nw && oh >= nh) { *rw = nw; *rh = nh; return 0; }
    if (ow > nw) ow = nw & ~1;
    if (oh > nh) oh = nh & ~1;
    *rw = ow;
    *rh = oh;
    return 1;
}

int ncz_render_platform_cap(const char *r, int native_h) {
    if (!r) return 0;
    if (strcasestr(r, "mali")) return 1080;
    if (strcasestr(r, "intel") && native_h > 1440) return 1080;
    return 0;
}

const char *ncz_gpu_class(const char *r, const char *env) {
    if (env && !strcasecmp(env, "weak")) return "weak";
    if (env && !strcasecmp(env, "mid")) return "mid";
    if (env && !strcasecmp(env, "strong")) return "strong";
    if (!r) return "mid";
    if (strcasestr(r, "intel") || strcasestr(r, "llvmpipe") || strcasestr(r, "softpipe") || strcasestr(r, "lavapipe")) return "weak";
    if (strcasestr(r, "mali") || strcasestr(r, "adreno") || strcasestr(r, "powervr") || strcasestr(r, "xclipse") || strcasestr(r, "apple")) return "mid";   /* mobile GPUs */
    return "strong";
}

static char g_render_renderer[512];
void ncz_render_set_renderer(const char *r) { snprintf(g_render_renderer, sizeof g_render_renderer, "%s", r ? r : ""); }
const char *ncz_gpu_class_current(void) {
    return ncz_gpu_class(g_render_renderer[0] ? g_render_renderer : NULL, getenv("NCZ_GPU_CLASS"));
}

/* ---------------------------------------------------------------------------
 * Continuous render-scale controller (see ncz_render.h).
 * ------------------------------------------------------------------------- */

/* EMA weight of one frame sample. 0.25 reacts within a handful of frames
 * while still averaging out a single slow frame. */
#define NCZ_SCALE_ALPHA 0.25
/* Dead band around the target: shrink above 1.10, grow below 0.85. */
#define NCZ_SCALE_BAND_HI 1.10
#define NCZ_SCALE_BAND_LO 0.85
/* Consecutive samples needed before the scale moves. */
#define NCZ_SCALE_DOWN_STREAK 2
#define NCZ_SCALE_UP_STREAK 30
/* Largest single step: a shrink takes at most 1/8, a grow at most 1/32 (the
 * grow is the slow one, so a controller that overshoots does not ping-pong). */
#define NCZ_SCALE_MAX_DOWN (1.0 / 8.0)
#define NCZ_SCALE_MAX_UP NCZ_RENDER_SCALE_STEP
/* The grow has to clear the quantiser (a move smaller than one 1/32 grid
 * step is dropped), so a grow ends up exactly at NCZ_SCALE_MAX_UP. */
#define NCZ_SCALE_MIN_UP NCZ_RENDER_SCALE_STEP

/* Round a scale onto the 1/32 grid. */
static double scale_quantise(double s) {
    double q = floor(s * 32.0 + 0.5) / 32.0;
    if (q < 0.0) q = 0.0;
    if (q > 1.0) q = 1.0;
    return q;
}

void ncz_render_scale_init(NczRenderScale *c, double scale, double min_scale,
                            double max_scale, double target_ms,
                            unsigned long realloc_frames, unsigned long warmup_frames) {
    if (!(min_scale > 0.0)) min_scale = NCZ_RENDER_SCALE_MIN;
    if (!(max_scale > 0.0)) max_scale = NCZ_RENDER_SCALE_MAX;
    if (min_scale > max_scale) { double t = min_scale; min_scale = max_scale; max_scale = t; }
    if (min_scale < NCZ_RENDER_SCALE_MIN) min_scale = NCZ_RENDER_SCALE_MIN;
    if (max_scale > NCZ_RENDER_SCALE_MAX) max_scale = NCZ_RENDER_SCALE_MAX;
    if (min_scale > max_scale) min_scale = max_scale;
    if (!(target_ms > 0.0)) target_ms = NCZ_RENDER_TARGET_MS;
    if (scale < min_scale) scale = min_scale;
    if (scale > max_scale) scale = max_scale;

    c->scale = scale;
    c->pending = scale;
    c->min_scale = min_scale;
    c->max_scale = max_scale;
    c->target_ms = target_ms;
    c->smoothed_ms = 0.0;
    c->have_sample = 0;
    c->down_streak = 0;
    c->up_streak = 0;
    c->overload_streak = 0;
    c->frame = 0;
    c->last_realloc_frame = 0;
    c->realloc_frames = realloc_frames ? realloc_frames : NCZ_RENDER_REALLOC_FRAMES;
    c->warmup_frames = warmup_frames;
}

#define NCZ_SCALE_SEVERE 4.5
/* Not in the first frames: those carry the shader compile and the first uploads. */
#define NCZ_SCALE_SEVERE_AFTER 30UL
int ncz_render_scale_update(NczRenderScale *c, double dt_ms, unsigned long frame) {
    if (!c || !(dt_ms > 0.0)) return 0;
    /* Severe overload. The controller below counts in frames: a warm-up of 120
     * frames and one step of at most 1/8 every 30 frames. On a GPU that draws
     * 5 frames a second that is a minute before the scale reaches its floor,
     * so a slow scene on a slow GPU stayed at full size (measured: a Mali-G720
     * at 211 ms a frame, scale 1.00, for a whole 30 s run). Three frames in a
     * row over NCZ_SCALE_SEVERE times the target (180 ms at the default, under
     * six frames a second) skip the warm-up, the window and the step limit and
     * go straight to the scale that fits. Milder overloads keep the gentle
     * stepping below. */
    if (dt_ms > NCZ_SCALE_SEVERE * c->target_ms) {
        if (++c->overload_streak >= 3 && frame > NCZ_SCALE_SEVERE_AFTER) {
            double q = scale_quantise(c->scale / sqrt(dt_ms / c->target_ms));
            if (q < c->min_scale) q = c->min_scale;
            c->overload_streak = 0;
            if (q < c->scale - NCZ_RENDER_SCALE_STEP + 1e-9) {
                c->scale = q;
                c->pending = q;
                c->frame = frame;
                c->last_realloc_frame = frame;
                c->have_sample = 0;
                c->down_streak = 0;
                c->up_streak = 0;
                return 1;
            }
        }
    } else {
        c->overload_streak = 0;
    }
    if (frame <= c->warmup_frames) return 0;
    c->frame = frame;
    if (!c->have_sample) {
        c->smoothed_ms = dt_ms;
        c->have_sample = 1;
        return 0;
    }
    c->smoothed_ms += NCZ_SCALE_ALPHA * (dt_ms - c->smoothed_ms);
    double ratio = c->smoothed_ms / c->target_ms;
    if (ratio > NCZ_SCALE_BAND_HI) { c->down_streak++; c->up_streak = 0; }
    else if (ratio < NCZ_SCALE_BAND_LO) { c->up_streak++; c->down_streak = 0; }
    else { c->down_streak = 0; c->up_streak = 0; }

    double want = c->pending;
    if (c->down_streak >= NCZ_SCALE_DOWN_STREAK) {
        /* The pixel count grows with the square of the scale: to make the
         * frame time fit the target, the scale has to shrink with
         * sqrt(target / frame_time). */
        double s = c->scale / sqrt(ratio);
        /* A single shrink step is at most 1/8: never drop further, and never
         * force a small overload to jump a whole 1/8 (the quantiser rounds the
         * neutral sqrt step onto the 1/32 grid). */
        if (s < c->scale - NCZ_SCALE_MAX_DOWN) s = c->scale - NCZ_SCALE_MAX_DOWN;
        want = s;
    } else if (c->up_streak >= NCZ_SCALE_UP_STREAK) {
        double s = c->scale * sqrt(1.0 / ratio);
        /* A single grow step is at most 1/32 but at least one grid step, so a
         * grow actually moves: the quantiser drops sub-step moves. */
        if (s > c->scale + NCZ_SCALE_MAX_UP) s = c->scale + NCZ_SCALE_MAX_UP;
        if (s < c->scale + NCZ_SCALE_MIN_UP) s = c->scale + NCZ_SCALE_MIN_UP;
        want = s;
    } else {
        /* Inside the dead band (or not enough consecutive samples): the load
         * is as it should be, so any pending change is dropped again. */
        c->pending = c->scale;
        return 0;
    }

    if (want < c->min_scale) want = c->min_scale;
    if (want > c->max_scale) want = c->max_scale;
    double q = scale_quantise(want);
    if (q < c->min_scale) q = c->min_scale;
    if (q > c->max_scale) q = c->max_scale;
    if (fabs(q - c->scale) < NCZ_RENDER_SCALE_STEP - 1e-9) return 0;

    c->pending = q;
    /* Reallocating the render target is the expensive part: wait for the
     * realloc window before the change is applied. */
    if (frame - c->last_realloc_frame < c->realloc_frames) return 0;
    c->scale = q;
    c->last_realloc_frame = frame;
    return 1;
}

double ncz_render_scale_value(const NczRenderScale *c) { return c ? c->scale : 1.0; }
double ncz_render_scale_smoothed_ms(const NczRenderScale *c) { return c ? c->smoothed_ms : 0.0; }

/* ---------------------------------------------------------------------------
 * Uniform-location cache (see ncz_render.h).
 * ------------------------------------------------------------------------- */

void ncz_uniform_init(NczUniformCache *c, NczUniformLookupFn lookup, void *ctx,
                      NczUniformEntry *entries, int capacity) {
    if (!c) return;
    /* One memset, not two: the fallback below rebinds `entries`/`capacity`
     * first, so the single clear covers whichever table we ended up with.
     * Every field is overwritten here, including all of own[], so no stale
     * slot can survive a re-init (that is the context-loss reset). */
    if (!entries || capacity <= 0) {
        entries = c->own;
        capacity = NCZ_UNIFORM_CACHE_MAX;
    }
    memset(entries, 0, sizeof *entries * (size_t)capacity);
    c->lookup = lookup;
    c->ctx = ctx;
    c->entries = entries;
    c->capacity = capacity;
    c->count = 0;
    c->seq = 0;
    c->hits = 0;
    c->misses = 0;
    c->invalidations = 0;
}

/* Slot for (prog, name), creating it if needed. A new entry is resolved by the
 * driver query; an existing one is only stamped. Returns NULL when the name is
 * too long to key on (the caller then queries directly). */
static NczUniformEntry *uniform_slot(NczUniformCache *c, unsigned int prog,
                                     const char *name) {
    size_t len = strlen(name);
    if (len >= NCZ_UNIFORM_NAME_MAX) return NULL;

    NczUniformEntry *victim = NULL;
    for (int i = 0; i < c->capacity; i++) {
        NczUniformEntry *e = &c->entries[i];
        if (!e->used) {
            /* A free slot is the preferred victim... */
            if (!victim) victim = e;
            continue;
        }
        if (e->prog == prog && !strcmp(e->name, name)) {
            e->used_seq = ++c->seq;
            c->hits++;
            return e;
        }
    }
    if (!victim) {
        /* Full of live entries: evict the one read longest ago. `used_seq` is
         * monotonic, so this is the true LRU. */
        victim = &c->entries[0];
        for (int i = 1; i < c->capacity; i++)
            if (c->entries[i].used_seq < victim->used_seq) victim = &c->entries[i];
        c->count--;                        /* replacing a live entry */
    }

    victim->prog = prog;
    victim->used = 1;
    victim->used_seq = ++c->seq;
    memcpy(victim->name, name, len + 1);
    victim->location = -1;
    c->count++;
    if (c->lookup) {
        c->misses++;
        victim->location = c->lookup(c->ctx, prog, name);
    }
    return victim;
}

int ncz_uniform(NczUniformCache *c, unsigned int prog, const char *name) {
    if (!c || !c->entries || c->capacity <= 0 || !prog || !name) return -1;
    if (!c->lookup) return -1;
    NczUniformEntry *e = uniform_slot(c, prog, name);
    if (!e) {
        /* Over-long name: answer it, but never cache it (a truncated key would
         * collide with another uniform that shares the prefix). */
        c->misses++;
        return c->lookup(c->ctx, prog, name);
    }
    return e->location;
}

int ncz_uniform_invalidate(NczUniformCache *c, unsigned int prog) {
    if (!c || !c->entries) return 0;
    int dropped = 0;
    for (int i = 0; i < c->capacity; i++) {
        NczUniformEntry *e = &c->entries[i];
        if (e->used && e->prog == prog) {
            memset(e, 0, sizeof *e);
            dropped++;
        }
    }
    c->count -= dropped;
    if (c->count < 0) c->count = 0;
    c->invalidations++;
    return dropped;
}

void ncz_uniform_invalidate_all(NczUniformCache *c) {
    if (!c || !c->entries) return;
    memset(c->entries, 0, sizeof *c->entries * (size_t)c->capacity);
    c->count = 0;
    c->seq = 0;
    c->invalidations++;
}

int ncz_uniform_cache_count(const NczUniformCache *c) { return c ? c->count : 0; }
unsigned long ncz_uniform_cache_misses(const NczUniformCache *c) { return c ? c->misses : 0; }
unsigned long ncz_uniform_cache_hits(const NczUniformCache *c) { return c ? c->hits : 0; }

int ncz_render_scale_restart(NczRenderScale *c, double scale) {
    if (!c) return 0;
    if (scale < c->min_scale) scale = c->min_scale;
    if (scale > c->max_scale) scale = c->max_scale;
    double q = scale_quantise(scale);
    if (q < c->min_scale) q = c->min_scale;
    if (q > c->max_scale) q = c->max_scale;
    c->pending = q;
    c->smoothed_ms = 0.0;
    c->have_sample = 0;
    c->down_streak = 0;
    c->up_streak = 0;
    c->overload_streak = 0;
    if (fabs(q - c->scale) < NCZ_RENDER_SCALE_STEP - 1e-9) return 0;
    c->scale = q;
    return 1;
}
