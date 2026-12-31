/* SPDX-License-Identifier: Apache-2.0 */
/* bh_specialize.h - platform-neutral runtime uniform specialization.
 *
 * The engine uploads ~140 uniforms per frame; most of them never change for
 * the life of a scene (measured 2026-12-07: of 144 uniforms, 89 are identical
 * across seeds 14/15/16, the 55 that differ are all seed-derived). Rewriting
 * the non-changing float/vec/int uniforms as compile-time consts in the
 * fragment shader made the tidal-disruption fullscreen scene 2.5-11x faster
 * on GPU and compiled faster (Mac/Metal 115 ms -> 14.6 ms per frame; Windows
 * Intel Iris Xe/D3D11 baked 21 ms, the original shader did not finish
 * compiling in 300 s). Loop bounds and branches fold when the values are
 * const. This module holds the source rewrite, the per-scene dynamic set,
 * the renderer policy, the variant cache hash and the drift learner; the
 * engine (gles3_blackhole.c) owns the GL side: snapshotting, the async
 * link, the watchdog, the self-check and the swap.
 *
 * The values depend on the seed, so a specialization is baked per run from
 * the first-draw snapshot; a baked shader is never shipped. See RESULTS.md in
 * the evidence directory for the measurements behind every number below.
 *
 * This file is pure logic: no GL, no SDL, no platform code. It builds and
 * unit-tests anywhere (tests/test_bh_specialize.c).
 */
#ifndef BH_SPECIALIZE_H
#define BH_SPECIALIZE_H

#include <stddef.h>
#include <stdint.h>

/* ---- environment --------------------------------------------------------- */

/* Specialization is opt-in: the engine runs it only when NCZ_BH_SPEC=1.
 * Even then bhsp_renderer_allows() refuses a software rasteriser
 * (SwiftShader/llvmpipe/softpipe/lavapipe/Microsoft Basic Render/WARP),
 * where folding changes numerics with no speedup to win and the parity
 * check would only risk the pixels; those renderers run the generic
 * program. */
/* Seconds a specialized variant may take to link before the generic program
 * is kept (default 20; NCZ_BH_SPEC_TIMEOUT overrides; <=0 disables the
 * limit). */
double bhsp_timeout(void);
/* Renderer policy: specialize only the backends the measurement evidence
 * names (ANGLE-over-Metal, Mesa GL, ANGLE-over-D3D11) plus any renderer the
 * maintainer whitelists with NCZ_BH_RENDERER=<substring>; software
 * rasterisers (SwiftShader, llvmpipe, softpipe, lavapipe, Microsoft Basic
 * Render, WARP) are always refused, because there folding risks numerics
 * with no speedup to win. `renderer` is the GL_RENDERER string; NULL means
 * "unknown": allow. */
int bhsp_renderer_allows(const char *renderer);
/* The first-use self-check result cache: a renderer whose variant failed
 * parity or speed once keeps the generic program for the rest of the
 * process (remembered failures are per renderer string, not persisted). */
void bhsp_renderer_fail_mark(const char *renderer);
int bhsp_renderer_failed(const char *renderer);
/* Relative epsilon for the drift learner: an engine value that changes by
 * more than eps * max(1,|old|) plus a small absolute floor marks the
 * uniform dynamic. */
#define BHSP_EPS_REL 1e-6

/* ---- values ------------------------------------------------------------- */

typedef enum { BHSP_F32, BHSP_I32, BHSP_BOOL } BhspKind;

typedef struct {
    char name[64];
    BhspKind kind;
    int n;                      /* component count 1..4 */
    float f[4];                 /* kind components (bool: nonzero = true) */
    int32_t i[4];               /* kind components */
} BhspValue;

typedef struct {
    BhspValue *v;
    size_t n, cap;
} BhspTable;

void bhsp_table_init(BhspTable *t);
void bhsp_table_free(BhspTable *t);
/* Deep-copy `src` into `dst` (dst is freed first). Returns 0 on allocation
 * failure, leaving dst empty. */
int bhsp_table_copy(BhspTable *dst, const BhspTable *src);
/* Insert or replace by name. Returns 0 on allocation failure. */
int bhsp_table_set(BhspTable *t, const char *name, BhspKind kind, const float f[4], int n);
const BhspValue *bhsp_table_find(const BhspTable *t, const char *name);

/* GLSL literal for a float component: %.9g, which round-trips every float32
 * exactly and is what the prototype used. NaN/Inf are refused (the engine
 * must not bake them). Returns 0 on failure. */
int bhsp_fmt_float(float x, char out[32]);
/* int (%" PRId32") and bool (true/false) literals. */
int bhsp_fmt_int(int32_t x, char out[32]);

/* ---- the rewrite --------------------------------------------------------- */

/* One uniform declaration found in the source. */
#define BHSP_DECL_MAX 256
typedef struct {
    size_t line;                /* 1-based */
    char type[16];              /* float, int, bool, vec2, ivec3, ... */
    char pq[16];                /* precision qualifier: "", "highp", ... */
    int is_array, has_sampler;  /* arrays and samplers are never baked */
    char names[8][64];
    int n_names;
} BhspDecl;

/* Result of a rewrite. Caller owns *out (bhsp_rewrite_free). */
typedef struct {
    char *out;                  /* NULL on failure */
    size_t out_len;             /* excludes the NUL */
    int baked, kept, lines;     /* baked consts, kept uniforms, source lines */
    /* Per-declaration detail (for tests and diagnostics). */
    BhspDecl *decls;
    int n_decls;
} BhspRewrite;

void bhsp_rewrite_free(BhspRewrite *r);

/* Rewrite `src` (NUL-terminated GLSL ES fragment source): replace every
 * declaration line
 *     uniform [precision] <type> name[, name...]; [comment]
 * whose type is a scalar or vector of float/int/bool/uint AND whose name is
 * neither in `dyn` nor missing from `vals`, with
 *     const [precision] <type> name = <literal>;
 * (vecN as type(comp,...)). Arrays (any `[` in the name), samplers and
 * anything not declared by the type list are left untouched. Names listed in
 * `dyn` stay uniform even when a value exists. The result is line-for-line
 * otherwise identical, and running the rewrite twice with the same inputs is
 * idempotent (a const line is not a uniform declaration). Returns 0 on
 * failure (out stays NULL); the caller must free with bhsp_rewrite_free. */
int bhsp_rewrite(const char *src, const BhspTable *vals, const char *const *dyn,
                 int dyn_count, BhspRewrite *out);

/* ---- the dynamic set ------------------------------------------------------ */

/* Per-scene uniforms that keep changing and must stay uniforms. Keyed by the
 * engine scene names ("single", "binary", "merger", "tde" (the
 * tidal-disruption scene), "galaxy" (the galaxy-zoom scene), "three-body",
 * "quasar"; "tidal-disruption" and "galaxy-zoom" are accepted as aliases).
 * Every scene also inherits the common set (u_time, u_resolution and the
 * rest). Returns NULL for an unknown scene (the caller then treats the scene
 * as fully dynamic: nothing is baked). */
const char *const *bhsp_dynamic_set(const char *scene, int *count);
/* 1 when `name` is in the common (all-scenes) dynamic set. */
int bhsp_dynamic_common(const char *name);

/* ---- the speed gate ------------------------------------------------------- */

/* Minimum relative frame-time gain for a baked variant to win (default
 * 0.15; NCZ_BH_SPEC_MIN_GAIN overrides; clamped to [0, 0.99], so garbage
 * means "any speedup wins" and absurd means "almost 2x or revert"). */
double bhsp_min_gain(void);
/* 1 when the variant is at least min_gain faster than the generic baseline:
 * var_ms <= gen_ms * (1 - min_gain). A non-positive baseline never passes
 * (no measurement is not a speedup). */
int bhsp_gate_pass(double gen_ms, double var_ms, double min_gain);
/* Arithmetic mean of n samples (0 when n <= 0 or xs is NULL). */
double bhsp_mean(const double *xs, int n);
/* Median of n samples, at most BHSP_TRIAL_N (0 when n <= 0 or xs is NULL).
 * The trial compares medians: one stall must not decide it. */
#define BHSP_TRIAL_N 30
double bhsp_median(const double *xs, int n);
/* First trials a variant gets before the generic program is kept for good. */
#define BHSP_TRIALS 3
/* The gain asked of a first variant after `earlier` trials without one: a third
 * of min_gain on a retry. A gain that several trials agree on is no noise. */
double bhsp_trial_gain(double min_gain, int earlier);

/* ---- the variant cache hash ----------------------------------------------- */

/* Stable FNV-1a over the baked (name, kind, components) tuples of `vals` in
 * table order plus a caller string (typically the shader source, so a source
 * change also changes the hash). The engine feeds this into the existing
 * program-cache path name. Not cryptographic; collisions mean one extra
 * compile, never a wrong program (the cache verifies link status). */
uint64_t bhsp_hash(const BhspTable *vals, const char *extra);

/* ---- the drift learner ---------------------------------------------------- */

/* Learns that a baked uniform actually changes: when the engine later
 * uploads a value that moved by more than the epsilon, the name is marked
 * dynamic for the rest of the run (the next specialization bakes without
 * it). Recompiles are rate limited: at most one recompile attempt per
 * BH_SPEC_RECOMPILE_MIN_S (30 s) and at most BH_SPEC_RECOMPILE_MAX (3) per
 * scene run. The rate limiter is testable through an explicit clock
 * (bhsp_learner_clock); the engine passes its own monotonic time. */
#define BH_SPEC_RECOMPILE_MIN_S 30.0
#define BH_SPEC_RECOMPILE_MAX 3

typedef struct {
    char name[64];
    double t;                   /* monotonic seconds when marked */
} BhspLearnEvent;

#define BHSP_LEARN_MAX 64

typedef struct {
    BhspTable *vals;             /* borrowed: the engine's snapshot table */
    const char *const *dyn;     /* borrowed, unless owned_dyn is set */
    int dyn_count;
    char **owned_dyn;           /* adopted via bhsp_learner_adopt (else NULL) */
    int owned_count;
    double eps, eps_abs;        /* learner thresholds */
    /* Rate-limit state (learner-owned). */
    double last_recompile;      /* monotonic seconds; -1 = never */
    int recompiles;             /* attempts this scene run */
    int rebuild_pending;        /* a promotion has not been rebuilt yet */
    /* Promotions: names marked dynamic for the rest of the run. */
    char promoted[BHSP_LEARN_MAX][64];
    int n_promoted;
    int promoted_total;         /* promotions recorded (may exceed the ring) */
    /* Learn events (for tests/diagnostics); fixed ring. */
    BhspLearnEvent events[64];
    int n_events;
    double (*clock)(void *ud);  /* monotonic seconds */
    void *ud;
} BhspLearner;

void bhsp_learner_init(BhspLearner *l, BhspTable *vals, const char *const *dyn, int dyn_count,
                      double (*clock)(void *ud), void *ud);
void bhsp_learner_retarget(BhspLearner *l, BhspTable *vals, const char *const *dyn, int dyn_count);
/* Adopt an owned merged set (from bhsp_learner_merged) as the learner's
 * dynamic set, freeing the previously adopted one. Borrowed sets passed via
 * init/retarget are never freed. */
void bhsp_learner_adopt(BhspLearner *l, char **names, int count);
/* Release the adopted (owned) dynamic set and detach the learner from its
 * borrowed snapshot table. Borrowed sets are never freed. NULL-tolerant. */
void bhsp_learner_free(BhspLearner *l);
/* Was `name` promoted to dynamic by the learner? */
int bhsp_learner_dynamic(const BhspLearner *l, const char *name);
/* The current dynamic set including learner promotions (caller frees the
 * returned pointer with bhsp_merged_free; it is a malloc'd array of names).
 * Used to rebuild the specialization after a promotion. */
char **bhsp_learner_merged(const BhspLearner *l, int *count);
void bhsp_merged_free(char **names, int count);
/* Observe one engine upload. `now` is supplied by the caller's clock so the
 * rate limit is testable. Actions:
 *   - name not baked (no value / dynamic / unknown): nothing happens.
 *   - value moved by more than eps: the name is promoted (recorded), and if
 *     the rate limit allows, a recompile is requested (returns 1); otherwise
 *     the promotion is recorded and the rebuild stays pending until
 *     bhsp_learner_rebuild_due() says the limit allows it.
 *   - within eps: nothing happens (the snapshot stays at the baked value).
 * Returns 1 when the caller should rebuild/recompile the specialization,
 * 0 when nothing to do. `value` is the newly uploaded value (n components). */
int bhsp_learner_observe(BhspLearner *l, const char *name, BhspKind kind, const float *value, int n, double now);

/* A promotion whose rebuild the rate limit held back leaves a stale constant
 * in the live variant. Call this each frame: it returns 1 once, when a pending
 * rebuild is allowed (and counts it as a recompile attempt). */
int bhsp_learner_rebuild_due(BhspLearner *l, double now);

#endif /* BH_SPECIALIZE_H */