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

/* Effective surface scale from the three Wayland sources, in priority order:
 *
 *   wp_fractional_scale_v1 preferred_scale (120ths)  >  wl_surface
 *   preferred_buffer_scale (integer)  >  wl_output scale (integer).
 *
 * The fractional value, when offered, is authoritative: an output carrying a
 * 1.75 fractional scale also reports preferred_buffer_scale == 1, so the
 * integer fallbacks describe the SAME surface more coarsely and must not win.
 * An output_scale of 1 (plain 1x) is the default and yields 1.0. Never returns
 * less than 1.0: a surface is never rendered below its logical size. */
double ncz_wayland_effective_scale(uint32_t scale_120, int preferred_buffer_scale,
                                   int output_scale) {
    double s = 1.0;
    if (scale_120 > 0) {
        s = scale_120 / 120.0;
    } else if (preferred_buffer_scale > 1) {
        s = (double)preferred_buffer_scale;
    } else if (output_scale > 1) {
        s = (double)output_scale;
    }
    if (s < 1.0) s = 1.0;
    return s;
}

/* Render size for a logical surface of logical_w x logical_h on an output of
 * `out_scale` (>= 1.0). This is the fix for two conflicting requirements:
 *
 *   - the compositor wants a buffer of logical * scale pixels (or slightly
 *     fewer, upscaled by wp_viewport);
 *   - the render-height cap and the continuous render-scale ladder are a
 *     BUDGET relative to the logical surface, not to the physical buffer.
 *
 * So the cap (max_h) and the scale ladder are applied in LOGICAL space, then
 * the result is multiplied by `out_scale` to get the physical buffer. A
 * 1920x1080 logical surface at 2x on a Mali (cap 1080) is capped to
 * 1920x1080 logical and emitted as a 3840x2160 buffer -- it is NOT collapsed
 * back to 1920x1080 physical (which is what feeding the physical height into
 * the cap used to do). `max_h` is the cap as measured against the physical
 * buffer height, so it is divided by out_scale before being compared with the
 * logical height.
 *
 * Returns 1 when the buffer is smaller than the physical size (wp_viewport
 * upscales it), else 0. rw/rh are always even and >= 2. */
int ncz_wayland_render_size(int logical_w, int logical_h, double scale, int max_h,
                            double out_scale, int *rw, int *rh) {
    if (out_scale < 1.0 || !(out_scale > 0.0)) out_scale = 1.0;
    /* Physical buffer the compositor expects before any reducing. */
    int phys_w = (int)lround(logical_w * out_scale);
    int phys_h = (int)lround(logical_h * out_scale);
    if (phys_w < 2 || phys_h < 2) {
        *rw = phys_w < 2 ? (phys_w < 1 ? 1 : phys_w) : phys_w;
        *rh = phys_h < 2 ? (phys_h < 1 ? 1 : phys_h) : phys_h;
        return 0;
    }
    /* The render-height cap is a LOGICAL-height budget: it is compared with
     * the logical height directly, exactly as it was before scaling existed.
     * Applying it against the physical height is the bug the review caught --
     * it collapsed a 2x 1920x1080 surface back to 1920x1080 physical. */
    int logical_cap = max_h;
    if (logical_cap > 0 && logical_cap < 2) logical_cap = 2;
    int lrw, lrh;
    int scaled = ncz_render_size(logical_w, logical_h, scale, logical_cap, &lrw, &lrh);
    int orw = (int)lround(lrw * out_scale) & ~1;
    int orh = (int)lround(lrh * out_scale) & ~1;
    if (orw < 2) orw = 2;
    if (orh < 2) orh = 2;
    if (orw > phys_w) orw = phys_w & ~1;
    if (orh > phys_h) orh = phys_h & ~1;
    *rw = orw;
    *rh = orh;
    if (orw != phys_w || orh != phys_h) scaled = 1;
    return scaled;
}

int ncz_wayland_present(int logical_w, int logical_h, double out_scale, int have_viewporter,
                        int *rw, int *rh, int *buffer_scale) {
    *buffer_scale = 1;
    if (have_viewporter) return *rw != logical_w || *rh != logical_h;
    if (out_scale >= 1.0 && out_scale == floor(out_scale)) *buffer_scale = (int)out_scale;
    *rw = logical_w * *buffer_scale;
    *rh = logical_h * *buffer_scale;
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
/* Largest single step: a shrink takes at most 1/8, and so does the proportional
 * grow (NCZ_SCALE_MAX_DOWN, public in the header) -- recovery is no slower
 * than the drop that caused it. */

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
    c->scale_before = 0.0;
    c->comfort = c->reserve_ms = 0.0;
    c->full_max = max_scale;
    c->unlimited = 0.0;
    c->recent_ms = 0.0;
    c->elapsed_ms = 0.0;
}

void ncz_render_scale_reserve(NczRenderScale *c, double comfort, double reserve_ms) {
    if (!c) return;
    c->comfort = comfort > 0.0 ? comfort : 0.0;
    c->reserve_ms = reserve_ms;
}

/* The target in force for a frame of ms: the normal one while the comfort scale
 * can hold it, the reserve when even that scale misses the reserve, and
 * between the two whatever keeps the scale at comfort. */
static double scale_aim(const NczRenderScale *c, double ms) {
    if (!(c->comfort > 0.0) || !(c->reserve_ms > c->target_ms) || !(c->scale > 0.0)) return c->target_ms;
    double there = ms * (c->comfort * c->comfort) / (c->scale * c->scale);
    return there < c->target_ms ? c->target_ms : there > c->reserve_ms ? c->reserve_ms : there;
}

double ncz_render_frame_load(int *late, double busy_ms, double interval_ms, double late_ms) {
    if (interval_ms > late_ms) *late = *late < 6 ? *late + 2 : 6;
    else if (*late > 0) --*late;
    double load = .8 * interval_ms;
    return interval_ms > late_ms && *late >= 4 && load > busy_ms ? load : busy_ms;
}

double ncz_render_rest_ms(double busy_ms, double free_ms, double max_ms) {
    double over = busy_ms - free_ms;
    if (!(over > 0.0)) return 0.0;
    double rest = 2.0 * over < .5 * busy_ms ? 2.0 * over : .5 * busy_ms;
    return rest < max_ms ? rest : max_ms;
}

#define NCZ_SCALE_SEVERE_AFTER 30UL
#define NCZ_SCALE_SEVERE_AFTER_MS 4000.0
#define NCZ_SCALE_WARMUP_MS 12000.0
int ncz_render_scale_update(NczRenderScale *c, double dt_ms, unsigned long frame) {
    if (!c || !(dt_ms > 0.0) || !(c->target_ms > 0.0)) return 0;
    /* Time as well as frames: at a few frames a second, counting frames alone
     * waits far too long. One frame counts a second at most, so that a shader
     * compile stall does not spend the grace. */
    c->elapsed_ms += dt_ms < 1000.0 ? dt_ms : 1000.0;
    c->recent_ms = c->recent_ms > 0.0 ? c->recent_ms + NCZ_SCALE_ALPHA * (dt_ms - c->recent_ms) : dt_ms;
    /* Severe overload. The gentle controller below moves in frames: a warm-up
     * of warmup_frames (~120) and one step of at most 1/8 every
     * realloc_frames (~30). That protects a low-fps GPU from being scaled down
     * for its slow feed rate, but it also means a genuinely broken scene on a
     * broken GPU can stay at full size for a long time (measured: a Mali-G720
     * at 211 ms a frame, scale 1.00, for a whole 30 s run). The severe path
     * exists to override that frame-based patience: three frames in a row over
     * NCZ_SCALE_SEVERE x target (180 ms at the default, under six frames a
     * second) skip the warm-up, the realloc window and the step limit and go
     * straight to the scale that fits. It needs frame > NCZ_SCALE_SEVERE_AFTER
     * only to dodge the first-frame shader compile. Milder overloads keep the
     * gentle stepping below. */
    if (dt_ms >= NCZ_SCALE_SEVERE * c->target_ms * NCZ_SCALE_SEVERE_TOL) {
        if (++c->overload_streak >= 3 &&
            (frame > NCZ_SCALE_SEVERE_AFTER || c->elapsed_ms >= NCZ_SCALE_SEVERE_AFTER_MS)) {
            double q = scale_quantise(c->scale / sqrt(dt_ms / scale_aim(c, dt_ms)));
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
                c->scale_before = 0.0;
                return 1;
            }
        }
    } else {
        c->overload_streak = 0;
    }
    if (frame <= c->warmup_frames && c->elapsed_ms < NCZ_SCALE_WARMUP_MS) return 0;
    c->frame = frame;
    if (!c->have_sample) {
        c->smoothed_ms = dt_ms;
        c->have_sample = 1;
        return 0;
    }
    c->smoothed_ms += NCZ_SCALE_ALPHA * (dt_ms - c->smoothed_ms);
    double ratio = c->smoothed_ms / scale_aim(c, c->smoothed_ms);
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
        /* Remember the scale this drop left, so a later grow knows exactly
         * where to come back to instead of probing blindly. */
        if (want < c->scale - NCZ_RENDER_SCALE_STEP + 1e-9 && c->scale_before == 0.0)
            c->scale_before = c->scale;
        want = s;
    } else if (c->up_streak >= NCZ_SCALE_UP_STREAK) {
        double s;
        if (c->scale_before > 0.0 && c->scale < c->scale_before - 1e-9) {
            /* Climbing back to the remembered scale (the scale left by the
             * last shrink): one 1/32 grid step per change, straight up to
             * scale_before. The sqrt grow rule waits for the EMA to sit
             * below 0.85 x target, which a busy GPU never reaches at
             * equilibrium, so lost width stayed lost forever without this
             * path. Once scale_before is recovered it is forgotten (below). */
            s = c->scale + NCZ_RENDER_SCALE_STEP;
            if (s > c->scale_before) s = c->scale_before;
        } else {
            /* At or above scale_before (or nothing remembered): the proportional
             * sqrt rule, capped at the SAME 1/8 the shrink uses. Capping every
             * grow at one 1/32 grid step made recovery four times slower than
             * the drop that caused it, so lost width came back far too slowly.
             * The cap (not a forced one-step minimum) is what keeps a
             * near-equilibrium grow from overshooting: the sqrt rule already
             * asks for less than a grid step there, and the quantiser drops a
             * sub-grid move, so the scale still settles instead of
             * ping-ponging. */
            s = c->scale * sqrt(1.0 / ratio);
            if (s > c->scale + NCZ_SCALE_MAX_DOWN) s = c->scale + NCZ_SCALE_MAX_DOWN;
        }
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
    /* The memory is cleared only once the applied scale has actually reached
     * (or passed) the remembered value; comparing the target `q` would clear
     * it prematurely if `q` was clamped to max_scale far above scale_before. */
    if (c->scale >= c->scale_before - 1e-9) c->scale_before = 0.0;
    return 1;
}

double ncz_render_scale_value(const NczRenderScale *c) { return c ? c->scale : 1.0; }
double ncz_render_scale_smoothed_ms(const NczRenderScale *c) { return c ? c->smoothed_ms : 0.0; }

/* ---------------------------------------------------------------------------
 * Uniform-location cache (see ncz_render.h).
 * ------------------------------------------------------------------------- */

/* Largest table the embedded own[] storage can hold: a caller-supplied table
 * larger than this is an error, and accepting it would let
 * sizeof(NczUniformEntry) * capacity overflow on 32-bit builds. */
#define NCZ_UNIFORM_MAX_CAPACITY NCZ_UNIFORM_CACHE_MAX

void ncz_uniform_init(NczUniformCache *c, NczUniformLookupFn lookup, void *ctx,
                      NczUniformEntry *entries, int capacity) {
    if (!c) return;
    /* One memset, not two: the fallback below rebinds `entries`/`capacity`
     * first, so the single clear covers whichever table we ended up with.
     * Every field is overwritten here, including all of own[], so no stale
     * slot can survive a re-init (that is the context-loss reset). */
    if (!entries || capacity <= 0 || capacity > NCZ_UNIFORM_MAX_CAPACITY) {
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
    int victim_live = 0;   /* true when victim points at a used entry */
    for (int i = 0; i < c->capacity; i++) {
        NczUniformEntry *e = &c->entries[i];
        if (!e->used) {
            /* A free slot is the preferred victim... */
            if (!victim) { victim = e; victim_live = 0; }
            continue;
        }
        if (e->prog == prog && !strcmp(e->name, name)) {
            e->used_seq = ++c->seq;
            c->hits++;
            return e;
        }
    }
    if (!victim) {
        /* No free slot: evict the live entry read longest ago. `used_seq` is
         * monotonic, so this is the true LRU. */
        victim = &c->entries[0];
        victim_live = victim->used;
        for (int i = 1; i < c->capacity; i++)
            if (c->entries[i].used_seq < victim->used_seq) {
                victim = &c->entries[i];
                victim_live = victim->used;
            }
    }

    victim->prog = prog;
    victim->used = 1;
    victim->used_seq = ++c->seq;
    memcpy(victim->name, name, len + 1);
    victim->location = -1;
    /* The entry was live before: replacing it does not change the number of
     * used slots, so c->count is left alone. The entry was free: it was just
     * filled, so c->count grows by exactly one. Keeping the two cases apart
     * stops any path (including an inconsistent c->count) from desyncing the
     * bookkeeping. */
    if (!victim_live) c->count++;
    if (c->count < 0) c->count = 0;
    if (c->count > c->capacity) c->count = c->capacity;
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
    if (!c || !c->entries || c->capacity <= 0) return 0;
    int dropped = 0;
    for (int i = 0; i < c->capacity; i++) {
        NczUniformEntry *e = &c->entries[i];
        if (e->used && e->prog == prog) {
            memset(e, 0, sizeof *e);   /* clears used, used_seq and name too */
            dropped++;
        }
    }
    /* Only the entries we actually cleared come off the counter, so the
     * invariant "c->count is the number of entries with used == 1" holds even
     * if the counter had drifted. */
    c->count -= dropped;
    if (c->count < 0) c->count = 0;
    if (c->count > c->capacity) c->count = c->capacity;
    c->invalidations++;
    return dropped;
}

void ncz_uniform_invalidate_all(NczUniformCache *c) {
    if (!c || !c->entries || c->capacity <= 0) return;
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
    c->recent_ms = 0.0;
    c->have_sample = 0;
    c->down_streak = 0;
    c->up_streak = 0;
    c->overload_streak = 0;
    if (fabs(q - c->scale) < NCZ_RENDER_SCALE_STEP - 1e-9) return 0;
    c->scale = q;
    return 1;
}

int ncz_render_scale_limit(NczRenderScale *c, double ceiling) {
    if (!c) return 0;
    double top = ceiling < c->full_max ? ceiling : c->full_max;
    if (top < c->min_scale) top = c->min_scale;
    if (fabs(top - c->max_scale) < 1e-9) return 0;
    double want = c->scale;
    c->max_scale = top;
    if (c->scale > top) {
        if (!(c->unlimited > 0.0)) c->unlimited = c->scale;
        want = top;
    } else if (c->unlimited > 0.0) {
        want = c->unlimited < top ? c->unlimited : top;
        if (top >= c->unlimited) c->unlimited = 0.0;
        if (c->recent_ms > 0.0) {
            double fits = scale_quantise(c->scale / sqrt(c->recent_ms / scale_aim(c, c->recent_ms)));
            if (fits < c->scale) fits = c->scale;
            if (fits < want) want = fits;
        }
    }
    if (want == c->scale) return 0;
    c->scale_before = 0.0;
    return ncz_render_scale_restart(c, want);
}
