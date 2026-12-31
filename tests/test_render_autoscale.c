/* SPDX-License-Identifier: Apache-2.0 */
/* test_render_autoscale - the low-frame-rate engagement contract of the
 * continuous render-scale controller.
 *
 * The old discrete ladder keyed its step-down on ncz_stats_p95_recent(3) and
 * silently did nothing below ~10 fps: p95 needs 30 samples in the 3 s window,
 * and a saver at 7.5 fps produces only ~22, so the guard read -1 as "fast
 * enough". The continuous controller (NczRenderScale) keys off the per-frame
 * interval instead. Ordinary overload scales down after warm-up; severe
 * overload can skip the remaining warm-up after three consecutive frames. */
#include "ncz_render.h"
#include <math.h>
#include <stdio.h>

#define EPS 1e-6

static int failures;

static void check_true(const char *name, int cond) {
    printf("%-32s : %s\n", name, cond ? "PASS" : "FAIL");
    if (!cond) failures++;
}

int main(void) {
    /* Allow one reallocation window per 1/8 step, including the final step. */
    {
        NczRenderScale c;
        ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                               NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                               NCZ_RENDER_WARMUP_FRAMES);
        int engaged_at = -1, f;
        for (f = 1; f <= (int)(NCZ_RENDER_WARMUP_FRAMES + 6 * NCZ_RENDER_REALLOC_FRAMES); f++) {
            if (ncz_render_scale_update(&c, 133.0, f))
                if (engaged_at < 0) engaged_at = f;
            if (fabs(ncz_render_scale_value(&c) - NCZ_RENDER_SCALE_MIN) < EPS) break;
        }
        check_true("low-fps-reaches-min",
                   fabs(ncz_render_scale_value(&c) - NCZ_RENDER_SCALE_MIN) < EPS);
        check_true("low-fps-engages-after-warmup",
                   engaged_at > (int)NCZ_RENDER_WARMUP_FRAMES && engaged_at <= (int)NCZ_RENDER_WARMUP_FRAMES + 3);
    }

    /* 2. The warm-up holds: nothing moves during the first
     *    NCZ_RENDER_WARMUP_FRAMES frames, for ordinary overload. */
    {
        NczRenderScale c;
        ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                               NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                               NCZ_RENDER_WARMUP_FRAMES);
        int early = 0, f;
        for (f = 1; f <= NCZ_RENDER_WARMUP_FRAMES; f++)
            if (ncz_render_scale_update(&c, 150.0, f)) early++;
        check_true("warmup-holds", early == 0 &&
                   fabs(ncz_render_scale_value(&c) - 1.0) < EPS);
    }

    /* 3. Fast saver: well under the target, the scale holds at the
     *    configured value (no scaling at all). */
    {
        NczRenderScale c;
        ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                               NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                               NCZ_RENDER_WARMUP_FRAMES);
        int changes = 0, f;
        for (f = 1; f <= 400; f++)
            if (ncz_render_scale_update(&c, 10.0, f)) changes++;
        check_true("fast-holds", changes == 0 &&
                   fabs(ncz_render_scale_value(&c) - 1.0) < EPS);
    }

    {
        NczRenderScale c = { .overload_streak = 2 };
        ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                              NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                              NCZ_RENDER_WARMUP_FRAMES);
        int first = ncz_render_scale_update(&c, 211.0, 31);
        int second = ncz_render_scale_update(&c, 211.0, 32);
        int third = ncz_render_scale_update(&c, 211.0, 33);
        check_true("severe-requires-three-new-frames", !first && !second && third);
    }

    if (failures) {
        printf("FAILED: %d case(s)\n", failures);
        return 1;
    }
    printf("OK: all cases passed\n");
    return 0;
}
