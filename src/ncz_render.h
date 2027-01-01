/* SPDX-License-Identifier: Apache-2.0 */
/* ncz_render.h - render-resolution policy shared by all GLES3 hacks.
 *
 * The harness renders into a Wayland buffer that may be smaller than the
 * surface; wp_viewport upscales it in the compositor, so a 4K panel can run a
 * shader at 1080p with no extra GPU pass. This file holds the pure math.
 */
#ifndef NCZ_RENDER_H
#define NCZ_RENDER_H

#include <stdint.h>

/* Effective render size: native size times scale (clamped 0.25..1), then
 * height clamped to max_h (0 = unlimited) preserving aspect ratio, rounded to
 * even sizes, never larger than native. Returns 1 when the result is smaller
 * than native in either dimension, else 0 (and rw/rh equal native). */
int ncz_render_size(int nw, int nh, double scale, int max_h, int *rw, int *rh);

/* Default max render height by GPU class, from GL_RENDERER and the native
 * height: Mali (Sky1) always caps at 1080; integrated Intel caps at 1080 when
 * the native height exceeds 1440; everything else is unlimited (0). */
int ncz_render_platform_cap(const char *gl_renderer, int native_h);

/* Effective surface scale from the three Wayland scale sources, in priority
 * order: wp_fractional_scale_v1 preferred_scale (120ths, 120 = 1.0) >
 * wl_surface preferred_buffer_scale (integer) > wl_output scale (integer).
 * Never returns less than 1.0. Pass scale_120 = 0 when the compositor offers
 * no fractional scale. */
double ncz_wayland_effective_scale(uint32_t scale_120, int preferred_buffer_scale,
                                   int output_scale);

/* Render size for a logical_w x logical_h surface on an output of out_scale
 * (>= 1.0). The render-height cap (max_h) and the render-scale ladder (`scale`)
 * are applied in LOGICAL space, then the result is multiplied by out_scale to
 * get the physical buffer, so a scaled output keeps its extra pixels instead of
 * being collapsed back by the cap. max_h is the same logical-height budget
 * ncz_render_size() takes (0 = unlimited). Returns 1 when the buffer is smaller
 * than the physical size (wp_viewport upscales), else 0. rw/rh are even and
 * >= 2. */
int ncz_wayland_render_size(int logical_w, int logical_h, double scale, int max_h,
                            double out_scale, int *rw, int *rh);

/* How the surface must present a rw x rh buffer so that it covers exactly
 * logical_w x logical_h. A buffer at the native physical size of a scaled
 * output needs this as much as an upscaled one: without it the compositor
 * reads the buffer as logical pixels and shows it oversized.
 *
 * With wp_viewporter: returns 1 when the buffer differs from the logical size
 * and so needs a viewport destination; the size is left alone and
 * *buffer_scale is 1. Without it: returns 0, and chooses a size the core
 * protocol can present: the physical size with *buffer_scale = out_scale when
 * that is a whole number, else the logical size with *buffer_scale = 1. */
int ncz_wayland_present(int logical_w, int logical_h, double out_scale, int have_viewporter,
                        int *rw, int *rh, int *buffer_scale);

/* GPU class for default quality: "weak", "mid" or "strong". NCZ_GPU_CLASS
 * (set by the launcher from its calibration) wins when valid; otherwise it is
 * inferred from GL_RENDERER: Intel and CPU renderers are weak, Mali is mid,
 * everything else strong. */
const char *ncz_gpu_class(const char *gl_renderer, const char *env_override);

/* The harness records GL_RENDERER at startup so hacks can ask for the class. */
void ncz_render_set_renderer(const char *gl_renderer);
const char *ncz_gpu_class_current(void);

/* ---------------------------------------------------------------------------
 * Continuous render-scale controller.
 *
 * The discrete ladder (1.0 -> 0.75 -> 0.5 -> 0.35) is gone. The harness now
 * measures the frame time of every presented frame and moves a CONTINUOUS
 * scale inside [min, max] towards the pacer target:
 *
 *   - the frame time is smoothed with an exponential moving average, so one
 *     slow frame (a shader compile, a compositor hiccup) cannot move the
 *     resolution;
 *   - the controller only acts outside a dead band around the target
 *     (ratio > 1.10 to shrink, ratio < 0.85 to grow), which is the
 *     hysteresis that keeps it from oscillating;
 *   - a step is at most 1/8 of the scale in either direction, and the result
 *     is quantised to the 1/32 grid, so the render target is only
 *     reallocated on a coarse grid. The grow shares the shrink's 1/8 cap
 *     rather than one 1/32 grid step: capping the grow lower made recovery
 *     four times slower than the drop that caused it;
 *   - the applied scale changes at most once every NCZ_RENDER_REALLOC_FRAMES
 *     frames, because every change reallocates the render target.
 *
 * The pixel count grows with the square of the scale, so the desired scale is
 * scale / sqrt(frame_time / target).
 *
 * This is pure math: no GL, no clock, no allocation. The unit test in
 * tests/test_render_scale.c drives it with synthetic frame times.
 * ------------------------------------------------------------------------- */

/* Grid the scale is quantised to: 1/32 steps (0.03125). */
#define NCZ_RENDER_SCALE_STEP (1.0 / 32.0)
/* Old ladder floor (0.35) rounded down onto the 1/32 grid: 11/32. */
#define NCZ_RENDER_SCALE_MIN (11.0 / 32.0)
/* Upper bound of the controlled range. */
#define NCZ_RENDER_SCALE_MAX 1.0
/* Pacer target: a frame longer than this means the saver is not keeping up
 * with the display. 40 ms is the threshold the old ladder used (25 fps) and
 * stays above the 30 fps feed cadence (33.3 ms) so a deliberately capped
 * saver is not scaled down for doing exactly what it was told. */
#define NCZ_RENDER_TARGET_MS 40.0
/* Pixel budget the controller starts from on a large panel: 1080p. The scale
 * can then grow toward the configured value while frames stay fast. */
#define NCZ_RENDER_START_PIXELS (1920.0 * 1080.0)
/* Minimum number of frames between two render-target reallocations. */
#define NCZ_RENDER_REALLOC_FRAMES 30
/* Frames ignored before the controller starts reacting (shader compile,
 * pipeline warm-up, first frames after a resize). */
#define NCZ_RENDER_WARMUP_FRAMES 120
/* Largest single controller step, up or down. The sqrt rule is proportional
 * but never moves more than this in one realloc window, so recovery is no
 * slower than the drop that caused it and a grow never overshoots. Public so
 * the unit test can pin the cap. */
#define NCZ_SCALE_MAX_DOWN (1.0 / 8.0)
/* Severe overload gate: a frame at least this many times the target skips the
 * warm-up and the step limit and goes straight to the scale that fits. Public
 * so the unit test can pin the gate and its truncation tolerance. */
#define NCZ_SCALE_SEVERE 4.5
/* Relative slack on the gate so a coarse clock truncating just below the exact
 * multiple still counts. Applied to the threshold, never to the sample. */
#define NCZ_SCALE_SEVERE_TOL (1.0 - 1e-4)

typedef struct {
    double scale;        /* applied scale (what the render target uses)     */
    double pending;      /* scale we want, waiting for the realloc window  */
    double min_scale;    /* never below                                      */
    double max_scale;    /* never above (the configured scale)              */
    double target_ms;    /* pacer target frame time                         */
    double smoothed_ms;  /* EMA of the measured frame time                  */
    int have_sample;     /* the EMA has at least one sample                 */
    int down_streak;     /* consecutive samples above the target            */
    int up_streak;       /* consecutive samples below the target            */
    unsigned long frame; /* last frame number seen                          */
    unsigned long last_realloc_frame; /* frame of the last applied change */
    unsigned long realloc_frames;     /* frames between two reallocations */
    unsigned long warmup_frames;      /* frames ignored at the start      */
    int overload_streak; /* consecutive frames over twice the target        */
    double scale_before; /* scale left by the last shrink; 0 if none       */
    double comfort;      /* below this scale reserve_ms is the target; 0: off */
    double reserve_ms;   /* frame time worth going below comfort for        */
    double full_max;     /* max_scale without a ceiling                     */
    double unlimited;    /* scale left by a ceiling; 0 if none              */
    double recent_ms;    /* recent frame time at this scale, warm-up included */
    double elapsed_ms;        /* frame time seen, a second per frame at most */
} NczRenderScale;

/* Initialise the controller. `scale` is the configured scale (the starting
 * point and, deliberately, the upper bound: the controller never renders
 * above what was configured). min_scale/max_scale are clamped into
 * [NCZ_RENDER_SCALE_MIN, NCZ_RENDER_SCALE_MAX]. */
void ncz_render_scale_init(NczRenderScale *c, double scale, double min_scale,
                            double max_scale, double target_ms,
                            unsigned long realloc_frames, unsigned long warmup_frames);

/* Feed one measured frame time (milliseconds). Returns 1 when the applied
 * scale changed and the render target has to be reallocated, else 0. */
int ncz_render_scale_update(NczRenderScale *c, double dt_ms, unsigned long frame);

/* The scale that is currently applied. */
double ncz_render_scale_value(const NczRenderScale *c);

/* Start the controller from this scale (clamped to its limits), dropping the samples taken so far. Returns 1 when
 * the applied scale changed. */
int ncz_render_scale_restart(NczRenderScale *c, double scale);

/* Two targets. Down to `comfort` the controller holds its normal target. Below
 * it, sharpness is given up only to hold `reserve_ms`, the slowest frame that
 * is still acceptable. min_scale has to be below comfort for this to matter. */
void ncz_render_scale_reserve(NczRenderScale *c, double comfort, double reserve_ms);

/* Put a ceiling on the scale (heat), or lift it with 1.0; the scale in force
 * before the ceiling comes back, or the largest one below it that the recent
 * frame times leave room for. Returns 1 when the applied scale changed. */
int ncz_render_scale_limit(NczRenderScale *c, double ceiling);

/* What a frame cost, for the controller. busy_ms is the time the frame was
 * worked on, without waits for its turn or for the display. Alone it misses
 * frames that come late for another reason, such as another program on the
 * GPU, so an interval that keeps missing late_ms counts as load too. One
 * late frame does not. late is the caller's state, 0 at the start. */
double ncz_render_frame_load(int *late, double busy_ms, double interval_ms, double late_ms);

/* Idle time a frame owes the window server when its work ran past free_ms:
 * half of the work at most, and never more than max_ms. It grows from zero at
 * free_ms, so a frame just over it is not made much longer. */
double ncz_render_rest_ms(double busy_ms, double free_ms, double max_ms);

/* The smoothed frame time the controller is acting on (ms). */
double ncz_render_scale_smoothed_ms(const NczRenderScale *c);

/* ---------------------------------------------------------------------------
 * Uniform-location cache.
 *
 * glGetUniformLocation is a synchronous driver query that walks the program's
 * active-uniform list; a saver that calls it for every uniform of every
 * program on every frame pays it N times a frame for locations that only
 * change when the program is relinked. This cache resolves each
 * (program, name) pair once and remembers it:
 *
 *   - lookups are keyed by program name AND uniform name, so a location is
 *     never handed out for another program or another uniform of the same
 *     program (the classic cache bug: a cleared slot in a fixed table read as
 *     location 0, which is a valid location);
 *   - a name the linked program does not use is remembered as "absent" and
 *     answered -1 without a driver round-trip, exactly like
 *     glGetUniformLocation would;
 *   - the table evicts the least-recently-used entry, and the statistics
 *     (misses) count driver queries so a caller can see the amortisation;
 *   - invalidation is explicit: ncz_uniform_invalidate() for a relinked
 *     program and ncz_uniform_invalidate_all() for context loss (a fresh
 *     context hands out new program names).
 *
 * Each cache OWNS its table: the storage is embedded in NczUniformCache, so
 * two caches never share slots. This matters because a saver can hold more
 * than one cache at a time -- cs_post (in cs_post.h) is embedded in every
 * classic saver that uses post-processing, and both are live across every
 * frame. A shared default table would let cs_post_init() wipe the locations
 * the saver had already resolved, and the two programs' "uTex"/"uRes" entries
 * would overwrite each other's slots.
 *
 * The GL query itself is a hook (NczUniformLookupFn) so the cache is pure
 * data plus policy and the unit test in tests/test_uniform_cache.c can drive
 * it without a context. The header stays GL-free.
 *
 * This is pure math/state: no GL, no clock. A hack must hold a current
 * context and call glUseProgram() itself; the cache never binds.
 * ------------------------------------------------------------------------- */

/* Number of cached (program, name) entries in NczUniformCache's own table. A
 * saver has a handful of programs and at most a few dozen uniforms each; cs_post
 * needs 11 and the largest saver here resolves 35, so 128 covers every saver in
 * the tree with room to spare. The table is ~88 bytes an entry, so a cache is
 * ~11 KiB; it is embedded in the cache (never heap), and a saver holds at most
 * two of them (its own plus cs_post's), so a saver cannot fail to start because
 * the cache could not allocate. Callers that need a different size pass their
 * own table (ncz_uniform_init's entries/capacity). */
#define NCZ_UNIFORM_CACHE_MAX 128

/* Longest uniform name the cache keeps. A longer name is looked up directly
 * (not cached), so an over-long name can never be truncated into a collision
 * with a shorter one that shares the prefix. */
#define NCZ_UNIFORM_NAME_MAX 64

/* The driver query. `prog` has been linked successfully and a context is
 * current; the hook returns the location or -1 when the program does not use
 * `name`. `ctx` is the cookie passed to ncz_uniform_init(). */
typedef int (*NczUniformLookupFn)(void *ctx, unsigned int prog, const char *name);

typedef struct {
    unsigned int prog;
    int used;                       /* slot holds a live entry                */
    int location;                   /* cached location, -1 when absent        */
    unsigned long used_seq;         /* 0 = never read: LRU victim preference  */
    char name[NCZ_UNIFORM_NAME_MAX];
} NczUniformEntry;

typedef struct {
    NczUniformLookupFn lookup;      /* NULL: ncz_uniform() returns -1          */
    void *ctx;
    NczUniformEntry *entries;       /* the table this cache reads and writes   */
    int capacity;                   /* > 0                                     */
    int count;                      /* slots in use                            */
    unsigned long seq;              /* monotonic "last read" stamp             */
    unsigned long hits;             /* lookups answered from the table         */
    unsigned long misses;           /* driver queries actually issued          */
    unsigned long invalidations;    /* programs dropped by ncz_uniform_invalidate() */
    /* This cache's own table, used when ncz_uniform_init() is given
     * entries == NULL. Embedded rather than static so no two caches alias.
     * It is a member of this struct (own[], not a global), and every field
     * above is declared here too -- keep this block and ncz_uniform_init()
     * in step: the initialiser assigns lookup, ctx, entries, capacity,
     * count, seq, hits, misses and invalidations, all of which are
     * members of NczUniformCache. */
    NczUniformEntry own[NCZ_UNIFORM_CACHE_MAX];
} NczUniformCache;

/* The initialiser must be handed storage it can own: either the caller's
 * table, or the cache's own embedded one. There is deliberately no global
 * fallback table -- a process-wide table would leak one saver's cached
 * (program, name) pairs into another saver's cache. */
_Static_assert(sizeof(((NczUniformCache *)0)->own) ==
                   sizeof(NczUniformEntry) * NCZ_UNIFORM_CACHE_MAX,
               "own[] must be exactly NCZ_UNIFORM_CACHE_MAX entries");

/* Choose the query hook and the table. `entries`/`capacity` may be NULL/0 to
 * use the cache's own embedded table (NCZ_UNIFORM_CACHE_MAX entries); a
 * caller-supplied table must outlive the cache. Resets all state and
 * statistics. Safe to call on a cache that is already in use: it drops every
 * cached location (call it after a context loss) and never touches another
 * cache's table. */
void ncz_uniform_init(NczUniformCache *c, NczUniformLookupFn lookup, void *ctx,
                      NczUniformEntry *entries, int capacity);

/* Location of `name` in `prog`, resolved through the hook on the first call
 * and cached afterwards. Returns -1 for a NULL cache/program/name, a name
 * longer than NCZ_UNIFORM_NAME_MAX-1, a cache with no hook, or a uniform the
 * program does not use (remembered as absent, so it is not re-queried).
 * Never binds a program: the caller does that. */
int ncz_uniform(NczUniformCache *c, unsigned int prog, const char *name);

/* Drop every entry for `prog` (program relinked, or its shader replaced).
 * Returns the number of entries dropped. */
int ncz_uniform_invalidate(NczUniformCache *c, unsigned int prog);

/* Drop every entry (context loss: program names are no longer valid). */
void ncz_uniform_invalidate_all(NczUniformCache *c);

/* slots in use / driver queries issued / lookups served from the table. */
int ncz_uniform_cache_count(const NczUniformCache *c);
unsigned long ncz_uniform_cache_misses(const NczUniformCache *c);
unsigned long ncz_uniform_cache_hits(const NczUniformCache *c);

#endif
