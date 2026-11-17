/* SPDX-License-Identifier: Apache-2.0 */
/* test_render_autoscale - the low-frame-rate engagement contract of the
 * continuous render-scale controller.
 *
 * The old discrete ladder keyed its step-down on ncz_stats_p95_recent(3) and
 * silently did nothing below ~10 fps: p95 needs 30 samples in the 3 s window,
 * and a saver at 7.5 fps produces only ~22, so the guard read -1 as "fast
 * enough". The continuous controller (NczRenderScale) keys off the per-frame
 * interval instead, so this test pins that a constant 133 ms frame time
 * (7.5 fps) drops the scale to the minimum well before 3 s of frames, and
 * that the warm-up still suppresses the first NCZ_RENDER_WARMUP_FRAMES
 * frames, so a shader compile or a resize burst cannot move the scale. */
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
    /* 1. Engagement below 10 fps: a constant 7.5 fps frame time must reach
     *    the minimum scale long before the old 3 s sample window filled.
     *    200 frames at 133 ms is ~26.6 s of saver time, 120 of it warm-up,
     *    so ~80 frames of controller time must be enough to get there. */
    {
        NczRenderScale c;
        ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                               NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                               NCZ_RENDER_WARMUP_FRAMES);
        int engaged_at = -1, f;
        for (f = 1; f <= 200; f++) {
            if (ncz_render_scale_update(&c, 133.0, f))
                if (engaged_at < 0) engaged_at = f;
            if (fabs(ncz_render_scale_value(&c) - NCZ_RENDER_SCALE_MIN) < EPS) break;
        }
        check_true("low-fps-reaches-min",
                   fabs(ncz_render_scale_value(&c) - NCZ_RENDER_SCALE_MIN) < EPS);
        check_true("low-fps-engages-after-warmup",
                   engaged_at > (int)NCZ_RENDER_WARMUP_FRAMES && engaged_at <= 200);
    }

    /* 2. The warm-up holds: nothing moves during the first
     *    NCZ_RENDER_WARMUP_FRAMES frames, even under hopeless load. */
    {
        NczRenderScale c;
        ncz_render_scale_init(&c, 1.0, NCZ_RENDER_SCALE_MIN, 1.0,
                               NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES,
                               NCZ_RENDER_WARMUP_FRAMES);
        int early = 0, f;
        for (f = 1; f <= NCZ_RENDER_WARMUP_FRAMES; f++)
            if (ncz_render_scale_update(&c, 500.0, f)) early++;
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

    if (failures) {
        printf("FAILED: %d case(s)\n", failures);
        return 1;
    }
    printf("OK: all cases passed\n");
    return 0;
}
