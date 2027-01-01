/* SPDX-License-Identifier: Apache-2.0 */
/* Unit tests for the CONTINUOUS render-scale controller (src/ncz_render.c).
 *
 * The controller replaces the old discrete ladder (1.0 -> 0.75 -> 0.5 ->
 * 0.35). These tests drive it with synthetic frame times and pin:
 *
 *   - it converges to the pacer target instead of stopping at a rung;
 *   - it does not oscillate under noisy frame times;
 *   - it clamps at the minimum and the maximum scale;
 *   - the render size it produces never breaks the render-height cap
 *     (NCZ_MAX_RENDER_HEIGHT, the O6N lock-screen slowness root cause);
 *   - the scale only moves on the 1/32 grid and only every N frames.
 */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ncz_render.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
#define CHECKF(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); fails++; } } while (0)

/* Deterministic noise (no rand(), so the test is reproducible). */
static unsigned int lcg_state = 12345u;
static double lcg_unit(void) {           /* uniform in [-1, 1] */
    lcg_state = lcg_state * 1103515245u + 12345u;
    return ((double)((lcg_state >> 8) & 0xffff) / 32768.0) - 1.0;
}

/* Frame-time model: a fixed cost plus a pixel-bound cost that grows with the
 * square of the scale (the render target is scale^2 pixels). */
static double model_ms(double scale) { return 10.0 + 90.0 * scale * scale; }

/* Run the controller for `frames` frames, feeding model_ms(scale) back in.
 * Returns the number of times the controller asked for a reallocation. */
static int run(NczRenderScale *c, unsigned long frames, unsigned long *applied) {
    int changes = 0;
    unsigned long f;
    for (f = 1; f <= frames; f++) {
        if (ncz_render_scale_update(c, model_ms(ncz_render_scale_value(c)), f)) {
            changes++;
            if (applied) (*applied)++;
        }
    }
    return changes;
}

/* Work time of a scene that costs `half` ms at scale 0.5, all of it by pixel. */
static double settle(NczRenderScale *c, double half, unsigned long *f, int frames, int *changes) {
    if (changes) *changes = 0;
    for (int i = 0; i < frames; i++) {
        double k = ncz_render_scale_value(c) / 0.5;
        if (ncz_render_scale_update(c, half * k * k, ++*f) && changes) ++*changes;
    }
    double k = ncz_render_scale_value(c) / 0.5;
    return half * k * k;
}

static void test_reserve(void) {
    NczRenderScale c;
    unsigned long f = 0;
    int moved;
    /* A Mac: 14.5 ms of work, comfort at half size, 26 ms in reserve. */
#define MAC(at) do { ncz_render_scale_init(&c, at, NCZ_RENDER_SCALE_MIN, 1.0, 14.5, NCZ_RENDER_REALLOC_FRAMES, NCZ_RENDER_WARMUP_FRAMES); \
        ncz_render_scale_reserve(&c, 0.5, 26.0); f = 0; } while (0)
    /* Between the two targets: half size is kept, 60 a second is not worth more. */
    MAC(1.0);
    settle(&c, 20.0, &f, 2000, NULL);
    CHECKF(fabs(ncz_render_scale_value(&c) - 0.5) < 1e-9, "20 ms at half size settled at %.4f", ncz_render_scale_value(&c));
    /* Beyond the reserve: below half size, and 30 a second holds. */
    MAC(1.0);
    double ms = settle(&c, 40.0, &f, 2000, NULL);
    CHECKF(ncz_render_scale_value(&c) < 0.5 && ms < 30.0, "40 ms scene: scale %.4f, %.1f ms", ncz_render_scale_value(&c), ms);
    settle(&c, 40.0, &f, 1000, &moved);
    CHECK(moved == 0);
    /* The load goes away: back to half size and above. */
    settle(&c, 8.0, &f, 2000, NULL);
    CHECKF(ncz_render_scale_value(&c) > 0.55, "no recovery: %.4f", ncz_render_scale_value(&c));
    /* A scene far too heavy stops at the floor. */
    MAC(1.0);
    settle(&c, 400.0, &f, 2000, NULL);
    CHECK(fabs(ncz_render_scale_value(&c) - NCZ_RENDER_SCALE_MIN) < 1e-9);
    /* Without a reserve nothing changes: the normal target goes to the floor. */
    ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0, 14.5, 30, 120);
    f = 0;
    settle(&c, 20.0, &f, 2000, NULL);
    CHECK(ncz_render_scale_value(&c) < 0.47);

    /* Heat: a ceiling at once, control below it, and the old size afterwards. */
    MAC(0.9);
    CHECK(ncz_render_scale_limit(&c, 0.7) == 1);
    CHECK(ncz_render_scale_value(&c) <= 0.7 + 1.0 / 64.0);
    CHECK(ncz_render_scale_limit(&c, 0.7) == 0);
    CHECK(ncz_render_scale_limit(&c, 1.0) == 1);
    CHECK(fabs(ncz_render_scale_value(&c) - 0.90625) < 1e-9);
    CHECK(ncz_render_scale_limit(&c, 0.7) == 1);
    settle(&c, 40.0, &f, 2000, NULL);
    CHECKF(ncz_render_scale_value(&c) < 0.5, "a warm machine kept %.4f", ncz_render_scale_value(&c));
    settle(&c, 1.0, &f, 3000, NULL);
    CHECK(ncz_render_scale_value(&c) <= 0.7 + 1.0 / 64.0);
    /* Held small while a shader is built, then let go: back to the size the
     * frames leave room for, not to a start size the scene cannot hold. */
    MAC(0.6);
    CHECK(ncz_render_scale_limit(&c, 0.0) == 1);
    CHECK(fabs(ncz_render_scale_value(&c) - NCZ_RENDER_SCALE_MIN) < 1e-9);
    for (int i = 0; i < 60; i++) ncz_render_scale_update(&c, 12.4, ++f);
    CHECK(ncz_render_scale_limit(&c, 1.0) == 1);
    CHECKF(fabs(ncz_render_scale_value(&c) - 0.5) < 1e-9, "let go at %.4f", ncz_render_scale_value(&c));
    MAC(0.6);
    ncz_render_scale_limit(&c, 0.0);
    for (int i = 0; i < 60; i++) ncz_render_scale_update(&c, 3.0, ++f);
    ncz_render_scale_limit(&c, 1.0);
    CHECKF(fabs(ncz_render_scale_value(&c) - 0.59375) < 1e-9, "let go at %.4f", ncz_render_scale_value(&c));
#undef MAC

    /* Late frames: one is a hitch, a run of them is load. */
    int late = 0;
    CHECK(ncz_render_frame_load(&late, 20.0, 33.3, 40.0) == 20.0);
    CHECK(ncz_render_frame_load(&late, 20.0, 60.0, 40.0) == 20.0);
    CHECK(fabs(ncz_render_frame_load(&late, 20.0, 50.0, 40.0) - 40.0) < 1e-9);
    CHECK(ncz_render_frame_load(&late, 45.0, 50.0, 40.0) == 45.0);
    for (int i = 0; i < 6; i++) CHECK(ncz_render_frame_load(&late, 20.0, 33.3, 40.0) == 20.0);
    CHECK(late == 0);

    /* The rest starts at nothing, never shrinks and is never above half. */
    CHECK(ncz_render_rest_ms(33.0, 33.0, 100.0) == 0.0);
    CHECK(fabs(ncz_render_rest_ms(34.0, 33.0, 100.0) - 2.0) < 1e-9);
    double before = 0.0;
    for (double b = 20.0; b < 400.0; b += 0.5) {
        double r = ncz_render_rest_ms(b, 33.0, 100.0);
        CHECK(r >= before && r <= 0.5 * b && r <= 100.0);
        before = r;
    }
    CHECK(before == 100.0);
}

int main(void) {
    NczRenderScale c;
    test_reserve();

    /* ---- 1. converges to the pacer target ---------------------------- */
    ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                           NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                           NCZ_RENDER_WARMUP_FRAMES);
    unsigned long applied = 0;
    run(&c, 4000, &applied);
    double s = ncz_render_scale_value(&c);
    double ft = model_ms(s);
    /* The target is 40 ms; the model hits it at scale sqrt(30/90) = 0.577. */
    CHECKF(s > 0.45 && s < 0.72, "converged scale %.4f out of range\n", s);
    CHECKF(ft > 30.0 && ft < 50.0, "converged frame time %.2f ms out of range\n", ft);
    /* It must have settled: no change in the last 400 frames. */
    {
        NczRenderScale c2 = c;
        int tail = 0;
        unsigned long f;
        for (f = 4001; f <= 4400; f++)
            if (ncz_render_scale_update(&c2, model_ms(ncz_render_scale_value(&c2)), f)) tail++;
        CHECKF(tail == 0, "controller kept moving after convergence (%d changes)\n", tail);
    }
    /* Every applied scale sits on the 1/32 grid. */
    CHECKF(fabs(s * 32.0 - floor(s * 32.0 + 0.5)) < 1e-6, "scale %.6f is not on the 1/32 grid\n", s);

    /* ---- 2. no oscillation under noisy frame times -------------------- */
    /* The frame time hovers around the target with +/-15 % noise and does
     * NOT depend on the scale: the controller must stay where it is. */
    ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                           NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                           NCZ_RENDER_WARMUP_FRAMES);
    int noisy_changes = 0;
    unsigned long f;
    for (f = 1; f <= 4000; f++) {
        double dt = NCZ_RENDER_TARGET_MS * (1.0 + 0.15 * lcg_unit());
        if (ncz_render_scale_update(&c, dt, f)) noisy_changes++;
    }
    CHECKF(noisy_changes <= 2, "noisy frame times caused %d scale changes\n", noisy_changes);
    CHECKF(ncz_render_scale_value(&c) >= 0.99, "noisy frame times moved the scale to %.4f\n",
           ncz_render_scale_value(&c));

    /* The same, but starting from a reduced scale with a scale-dependent
     * frame time: the controller must come back up slowly (1/32 per step)
     * towards the equilibrium and must not flip-flop. */
    ncz_render_scale_init(&c, 0.5, NCZ_RENDER_SCALE_MIN, 1.0,
                           NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                           NCZ_RENDER_WARMUP_FRAMES);
    int up_changes = 0, flips = 0, dir = 0;
    double prev = ncz_render_scale_value(&c);
    for (f = 1; f <= 4000; f++) {
        double dt = model_ms(ncz_render_scale_value(&c)) * (1.0 + 0.10 * lcg_unit());
        if (ncz_render_scale_update(&c, dt, f)) {
            up_changes++;
            double now = ncz_render_scale_value(&c);
            int ndir = (now > prev) ? 1 : ((now < prev) ? -1 : 0);
            if (ndir && dir && ndir != dir) flips++;
            if (ndir) dir = ndir;
            prev = now;
        }
    }
    CHECKF(up_changes > 0, "controller never recovered from a reduced scale\n");
    CHECKF(flips == 0, "controller flipped direction %d times\n", flips);
    CHECKF(ncz_render_scale_value(&c) > 0.5, "controller did not grow the scale\n");
    CHECKF(ncz_render_scale_value(&c) <= 0.75, "controller overshot to %.4f\n",
           ncz_render_scale_value(&c));
    CHECKF(ncz_render_scale_value(&c) <= 1.0, "controller exceeded the maximum scale\n");

    /* ---- 3. clamps at the minimum ------------------------------------ */
    ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                           NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                           NCZ_RENDER_WARMUP_FRAMES);
    for (f = 1; f <= 3000; f++)
        ncz_render_scale_update(&c, 200.0, f);   /* hopeless load */
    s = ncz_render_scale_value(&c);
    CHECKF(fabs(s - NCZ_RENDER_SCALE_MIN) < 1e-9, "scale %.6f did not clamp at the minimum %.6f\n",
           s, NCZ_RENDER_SCALE_MIN);
    CHECKF(s >= NCZ_RENDER_SCALE_MIN, "scale %.6f went below the minimum\n", s);

    /* ---- 4. clamps at the maximum ------------------------------------ */
    ncz_render_scale_init(&c, 0.5, NCZ_RENDER_SCALE_MIN, 1.0,
                           NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                           NCZ_RENDER_WARMUP_FRAMES);
    for (f = 1; f <= 3000; f++)
        ncz_render_scale_update(&c, 5.0, f);     /* very fast */
    s = ncz_render_scale_value(&c);
    CHECKF(fabs(s - 1.0) < 1e-9, "scale %.6f did not clamp at the maximum\n", s);

    /* A configured scale is the upper bound: the controller never renders
     * above what was configured. */
    ncz_render_scale_init(&c, 0.5, NCZ_RENDER_SCALE_MIN, 0.5,
                           NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                           NCZ_RENDER_WARMUP_FRAMES);
    for (f = 1; f <= 3000; f++)
        ncz_render_scale_update(&c, 5.0, f);
    CHECKF(ncz_render_scale_value(&c) <= 0.5 + 1e-9, "controller exceeded the configured scale\n");

    /* ---- 5. the render-height cap is honoured ------------------------ */
    /* NCZ_MAX_RENDER_HEIGHT must keep working exactly as before: the render
     * height never exceeds the cap, whatever the controller does. */
    {
        int rw, rh;
        ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                               NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                               NCZ_RENDER_WARMUP_FRAMES);
        for (f = 1; f <= 2000; f++) {
            ncz_render_scale_update(&c, 120.0, f);
            double sc = ncz_render_scale_value(&c);
            ncz_render_size(3840, 2160, sc, 1080, &rw, &rh);
            CHECKF(rh <= 1080, "render height %d exceeded the cap at scale %.4f\n", rh, sc);
        }
        /* At full scale the 4K panel still renders at 1080p (unchanged). */
        CHECK(ncz_render_size(3840, 2160, 1.0, 1080, &rw, &rh) == 1 && rw == 1920 && rh == 1080);
    }

    /* ---- 6. the reallocation rate is bounded ------------------------- */
    {
        unsigned long applied2 = 0;
        ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                               NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                               NCZ_RENDER_WARMUP_FRAMES);
        unsigned long g;
        for (g = 1; g <= 1000; g++)
            if (ncz_render_scale_update(&c, 200.0, g)) applied2++;
        /* 1000 frames / 30 frames per reallocation, plus the first one. */
        CHECKF(applied2 <= 1000 / NCZ_RENDER_REALLOC_FRAMES + 1,
               "%lu reallocations in 1000 frames (limit %lu)\n", applied2,
               (unsigned long)(1000 / NCZ_RENDER_REALLOC_FRAMES + 1));
    }

    /* ---- 7. the warm-up is respected --------------------------------- */
    {
        ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                               NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                               NCZ_RENDER_WARMUP_FRAMES);
        int early = 0;
        unsigned long g;
        /* An ordinary overload (under 4.5 times the target) changes nothing in the warm-up. */
        /* 79 frames of 150 ms are 11.85 s: under both ends of the warm-up. */
        for (g = 1; g <= 79; g++)
            if (ncz_render_scale_update(&c, 150.0, g)) early++;
        CHECKF(early == 0, "controller reacted during the warm-up (%d changes)\n", early);
        /* The warm-up also ends by time: at this rate 120 frames take 18 s. */
        int timed = 0;
        for (; g <= 110; g++)
            if (ncz_render_scale_update(&c, 150.0, g)) timed++;
        CHECKF(timed >= 1, "no reaction after 12 s of slow frames (%d changes)\n", timed);
        /* A severe one changes nothing in the first seconds (compile hitches), and is acted on
         * after 4 s or 30 frames: a GPU drawing two frames a second cannot wait for a count. */
        ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                               NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                               NCZ_RENDER_WARMUP_FRAMES);
        early = 0;
        for (g = 1; g <= 7; g++)
            if (ncz_render_scale_update(&c, 500.0, g)) early++;
        CHECKF(early == 0, "controller reacted to the first frames (%d changes)\n", early);
        int late = 0;
        for (; g <= 20; g++)
            if (ncz_render_scale_update(&c, 500.0, g)) late++;
        CHECKF(late >= 1 && ncz_render_scale_value(&c) < 0.5,
               "a severe overload after the first seconds was not acted on (%d changes)\n", late);
    }

    /* ---- 8. a shrink step is capped at 1/8, not forced to it ---------- */
    /* Feed a CONSTANT frame time and look at every applied step. The growth
     * of the EMA and the shrink streak mean a single update can at most halve
     * the measured ratio, so the unclamped sqrt step is never larger than
     * scale * (1 - 1/sqrt(2)) = 0.293 * scale: an unclamped controller always
     * takes at least two steps to drop 1/8, a controller with the inverted
     * clamp takes exactly one, every time. */

    /* (a) frame time only slightly above the band: ratio 1.15 = 46 ms. */
    {
        ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                               NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                               NCZ_RENDER_WARMUP_FRAMES);
        double dt = NCZ_RENDER_TARGET_MS * 1.15;
        double prev = ncz_render_scale_value(&c);
        int steps = 0, g;
        for (g = 1; g <= 200 && steps < 3; g++) {
            if (ncz_render_scale_update(&c, dt, g)) {
                double now = ncz_render_scale_value(&c);
                double drop = now - prev;
                steps++;
                /* sqrt(40/46) = 0.9325: the neutral step is 0.0675, which
                 * the grid rounds to 2 x 1/32. One or two grid steps, and
                 * nowhere near the 1/8 the inverted clamp forced. */
                CHECKF(drop >= -2.0 * NCZ_RENDER_SCALE_STEP - 1e-9 &&
                       drop <= -NCZ_RENDER_SCALE_STEP + 1e-9,
                       "ratio 1.15: step %d moved %.5f (%.4f -> %.4f); "
                       "expected one or two 1/32 grid steps, not 1/8\n",
                       steps, drop, prev, now);
                CHECKF(drop > -0.125 + 1e-9,
                       "ratio 1.15: step %d shrank by 1/8 (%.4f -> %.4f)\n",
                       steps, prev, now);
                prev = now;
            }
        }
        CHECKF(steps > 0, "ratio 1.15: controller never shrank\n");
    }

    /* (b) frame time 4x the target: a single applied step is at most 1/8. */
    {
        ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                               NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                               NCZ_RENDER_WARMUP_FRAMES);
        double dt = NCZ_RENDER_TARGET_MS * 4.0;
        double prev = ncz_render_scale_value(&c);
        int steps = 0, g, capped = 0;
        for (g = 1; g <= 3000; g++) {
            if (ncz_render_scale_update(&c, dt, g)) {
                double now = ncz_render_scale_value(&c);
                double drop = prev - now;
                steps++;
                CHECKF(drop <= 0.125 + 1e-9,
                       "ratio 4.0: step %d shrank by %.5f (%.4f -> %.4f), "
                       "more than the 1/8 cap\n", steps, drop, prev, now);
                if (fabs(drop - 0.125) < 1e-9) capped++;
                prev = now;
            }
        }
        CHECKF(steps > 0, "ratio 4.0: controller never shrank\n");
        /* sqrt(4) would ask for half the scale in one go; the cap must hold
         * it to 1/8, and the grid must let it reach exactly 1/8 (4 x 1/32). */
        CHECKF(capped > 0, "ratio 4.0: no step reached the 1/8 cap "
               "(steps=%d)\n", steps);
        CHECKF(fabs(ncz_render_scale_value(&c) - NCZ_RENDER_SCALE_MIN) < 1e-9,
               "ratio 4.0: scale %.4f did not clamp at the minimum\n",
               ncz_render_scale_value(&c));
    }

    /* (c) a grow is proportional and capped at 1/8, and still moves by at
     * least 1/32 (the quantiser drops sub-step moves). */
    {
        ncz_render_scale_init(&c, 0.5, NCZ_RENDER_SCALE_MIN, 1.0,
                               NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                               NCZ_RENDER_WARMUP_FRAMES);
        double prev = ncz_render_scale_value(&c);
        int steps = 0, g;
        for (g = 1; g <= 20000; g++) {
            /* 5 ms is 1/8 of the target: sqrt(8) would ask for ~2.8x, so the
             * 1/8 cap applies and the grow is a full 1/8 -- never more. */
            if (ncz_render_scale_update(&c, 5.0, g)) {
                double now = ncz_render_scale_value(&c);
                double grow = now - prev;
                steps++;
                CHECKF(grow >= NCZ_RENDER_SCALE_STEP - 1e-9,
                       "grow: step %d moved %.5f (%.4f -> %.4f), less than "
                       "one grid step\n", steps, grow, prev, now);
                CHECKF(grow <= NCZ_SCALE_MAX_DOWN + 1e-9,
                       "grow: step %d moved %.5f (%.4f -> %.4f), more than "
                       "the 1/8 cap\n", steps, grow, prev, now);
                prev = now;
            }
        }
        CHECKF(steps > 0, "grow: controller never grew\n");
        CHECKF(fabs(ncz_render_scale_value(&c) - 1.0) < 1e-9,
               "grow: scale %.4f did not reach the configured maximum\n",
               ncz_render_scale_value(&c));
    }

    /* ---- 9. a dropped scale climbs back to where it left (scale_before) -- */
    /* The EMA grow rule waits for the smoothed frame time to fall below
     * 0.85 x target, which a GPU near its equilibrium never reaches. Without
     * the remembered scale_before the scale would stay dropped forever. With
     * it, recovery climbs straight back to the remembered value, then stops.
     * The climb is capped at the same 1/8 the shrink uses, not at one 1/32
     * grid step: capping it made recovery four times slower than the drop
     * that caused it. */
    {
        ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                               NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                               NCZ_RENDER_WARMUP_FRAMES);
        /* Force a big shrink: the severe path (three frames over 4.5 x target)
         * jumps straight to the scale that fits. */
        int dropped = 0;
        unsigned long g;
        for (g = 1; g <= 40 && dropped < 3; g++)
            dropped += ncz_render_scale_update(&c, 500.0, g);
        double dropped_scale = ncz_render_scale_value(&c);
        CHECKF(dropped_scale < 0.5,
               "severe path did not drop the scale (%.4f)\n", dropped_scale);

        /* Feed frame times comfortably inside the grow band (< 0.85 x target
         * = 34 ms) but well above the model equilibrium (~36 ms at the floor
         * scale): the EMA sits near 30 ms, ratio ~0.75, so the up-streak runs
         * but the sqrt grow rule would barely move. The recovery path must
         * carry the scale back to ~1.0 one grid step at a time. */
        double prev = dropped_scale;
        int steps = 0, reached = 0;
        for (g = 50; g < 20000 && ncz_render_scale_value(&c) < 1.0 - 1e-9; g++) {
            if (ncz_render_scale_update(&c, 30.0, g)) {
                double now = ncz_render_scale_value(&c);
                double grow = now - prev;
                steps++;
                CHECKF(grow >= NCZ_RENDER_SCALE_STEP - 1e-9,
                       "recovery: step %d moved %.5f (%.4f -> %.4f), less than "
                       "one grid step\n", steps, grow, prev, now);
                CHECKF(grow <= NCZ_SCALE_MAX_DOWN + 1e-9,
                       "recovery: step %d moved %.5f (%.4f -> %.4f), more than "
                       "the 1/8 cap\n", steps, grow, prev, now);
                prev = now;
                reached = 1;
            }
        }
        CHECKF(reached == 1,
               "scale %.4f never climbed back after dropping (scale_before "
               "lost)\n", ncz_render_scale_value(&c));
        CHECKF(ncz_render_scale_value(&c) >= 1.0 - 1e-9,
               "recovery stopped at %.4f instead of returning to the "
               "configured scale\n", ncz_render_scale_value(&c));
    }

    /* ---- 9b. recovery from a deep drop is not one grid step per second -- */
    /* The review finding: capping every grow at one 1/32 step made recovery
     * four times slower than the 1/8 shrink. A far-below-band frame time must
     * now move more than one grid step in a single realloc window. */
    {
        ncz_render_scale_init(&c, 0.5, NCZ_RENDER_SCALE_MIN, 1.0,
                              NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                              NCZ_RENDER_WARMUP_FRAMES);
        double prev = ncz_render_scale_value(&c);
        int saw_big_step = 0;
        unsigned long g;
        for (g = 1; g <= 20000; g++) {
            if (ncz_render_scale_update(&c, 5.0, g)) {
                double now = ncz_render_scale_value(&c);
                if (now - prev > NCZ_RENDER_SCALE_STEP + 1e-9) saw_big_step = 1;
                prev = now;
            }
        }
        CHECKF(saw_big_step,
               "recovery: a far-below-band grow never moved more than one "
               "1/32 grid step\n");
    }

    /* ---- 9c. the severe gate tolerates truncation at any target -------- */
    /* The gate is NCZ_SCALE_SEVERE x target; a frame time quantised onto a
     * coarse clock (for example to whole microseconds) can land just under it.
     * The tolerance is relative to the gate so it scales with a non-40 ms
     * target, and it is applied to the THRESHOLD, not by inflating the sample.
     * Feed a frame a microsecond-truncating clock leaves 0.5 us below the gate
     * and require the severe path to fire. */
    {
        double tgt = 100.0 / 3.0;                     /* 33.333... */
        double gate = NCZ_SCALE_SEVERE * tgt;
        double frame_ms = gate - 0.0005;              /* 0.5 us under the gate */
        NczRenderScale t;
        ncz_render_scale_init(&t, 1.0, NCZ_RENDER_SCALE_MIN, 1.0, tgt,
                              NCZ_RENDER_REALLOC_FRAMES,
                              NCZ_RENDER_WARMUP_FRAMES);
        int fired = 0;
        unsigned long g;
        for (g = 1; g <= 60; g++)
            if (ncz_render_scale_update(&t, frame_ms, g)) fired = 1;
        CHECKF(fired && ncz_render_scale_value(&t) < 1.0 - 1e-9,
               "severe gate missed a frame that truncates just below "
               "%.4f x %.4f (scale %.4f)\n", NCZ_SCALE_SEVERE, tgt,
               ncz_render_scale_value(&t));
    }

    /* ---- 9d. the severe gate is not widened past the truncation -------- */
    /* The tolerance must only absorb sub-microsecond truncation, not let the
     * severe path fire on a frame that is genuinely faster than the gate. A
     * frame 1 ms under the gate is more than truncation noise and must NOT
     * take the severe fast path: the scale stays put through the warm-up. */
    {
        double tgt = 40.0;                            /* default gate 180 ms */
        double gate = NCZ_SCALE_SEVERE * tgt;
        double frame_ms = gate - 1.0;                 /* genuinely faster */
        NczRenderScale t;
        ncz_render_scale_init(&t, 1.0, NCZ_RENDER_SCALE_MIN, 1.0, tgt,
                              NCZ_RENDER_REALLOC_FRAMES,
                              NCZ_RENDER_WARMUP_FRAMES);
        int fired = 0;
        unsigned long g;
        for (g = 1; g <= 60; g++)
            if (ncz_render_scale_update(&t, frame_ms, g)) fired = 1;
        CHECKF(!fired && fabs(ncz_render_scale_value(&t) - 1.0) < 1e-9,
               "severe gate fired on a frame faster than %.4f x %.1f "
               "(scale %.4f)\n", NCZ_SCALE_SEVERE, tgt,
               ncz_render_scale_value(&t));
    }

    if (fails) { fprintf(stderr, "%d check(s) failed\n", fails); return 1; }
    printf("render-scale controller: all checks passed\n");
    return 0;
}
