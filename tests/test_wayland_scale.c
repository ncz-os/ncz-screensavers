/* SPDX-License-Identifier: Apache-2.0 */
/* Unit tests for the Wayland scale maths (src/ncz_render.c):
 *
 *   - ncz_wayland_effective_scale(): the precedence chain
 *     fractional (120ths) > preferred_buffer_scale > output_scale, never
 *     below 1.0;
 *   - ncz_wayland_render_size(): the logical->physical sizing, in particular
 *     that the render-height cap and the render-scale ladder are applied in
 *     LOGICAL space and the result is multiplied by the output scale, so a
 *     scaled output keeps its extra pixels (the regression the review caught:
 *     feeding the physical height into the platform cap collapsed a 2x
 *     1920x1080 surface back to 1920x1080).
 *
 * These link src/ncz_render.c, so they assert against the real functions the
 * harness calls -- not a private copy of the formula. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "ncz_render.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
#define CHECKF(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); fails++; } } while (0)

static void test_effective_scale(void) {
    /* 1x: nothing set. */
    CHECK(ncz_wayland_effective_scale(0, 1, 1) == 1.0);
    /* Fractional wins: 120ths. */
    CHECK(ncz_wayland_effective_scale(120, 1, 1) == 1.0);
    CHECK(ncz_wayland_effective_scale(180, 1, 1) == 1.5);
    CHECK(ncz_wayland_effective_scale(240, 1, 1) == 2.0);
    CHECK(ncz_wayland_effective_scale(210, 1, 1) == 1.75);
    /* Fractional beats a larger integer fallback (an output carrying a 1.75
     * fractional scale reports preferred_buffer_scale == 1). */
    CHECK(ncz_wayland_effective_scale(210, 2, 2) == 1.75);
    /* No fractional: integer preferred_buffer_scale. */
    CHECK(ncz_wayland_effective_scale(0, 2, 1) == 2.0);
    CHECK(ncz_wayland_effective_scale(0, 3, 2) == 3.0);
    /* No fractional, no buffer scale: output scale. */
    CHECK(ncz_wayland_effective_scale(0, 1, 2) == 2.0);
    /* Never below 1.0. */
    CHECK(ncz_wayland_effective_scale(0, 0, 0) == 1.0);
    CHECK(ncz_wayland_effective_scale(60, 1, 1) == 1.0); /* 0.5 clamped to 1.0 */
}

static void test_render_size_unscaled(void) {
    int rw = 0, rh = 0;
    /* 1x, no scale reduction, no cap: native == physical, not scaled. */
    CHECK(ncz_wayland_render_size(1920, 1080, 1.0, 0, 1.0, &rw, &rh) == 0);
    CHECKF(rw == 1920 && rh == 1080, "got %dx%d", rw, rh);
    /* 1x with the Mali 1080 cap: unchanged (already at the cap). */
    CHECK(ncz_wayland_render_size(1920, 1080, 1.0, 1080, 1.0, &rw, &rh) == 0);
    CHECKF(rw == 1920 && rh == 1080, "got %dx%d", rw, rh);
    /* 1x 4K with the 1080 cap shrinks to 1920x1080 (regression pin). */
    CHECK(ncz_wayland_render_size(3840, 2160, 1.0, 1080, 1.0, &rw, &rh) == 1);
    CHECKF(rw == 1920 && rh == 1080, "got %dx%d", rw, rh);
}

static void test_render_size_scaled(void) {
    int rw = 0, rh = 0;

    /* THE REGRESSION: 1920x1080 logical at 2x on a Mali (cap 1080). The old
     * code fed the 2160 physical height into the 1080 cap and collapsed the
     * buffer to 1920x1080 physical. It must now be 3840x2160. */
    CHECK(ncz_wayland_render_size(1920, 1080, 1.0, 1080, 2.0, &rw, &rh) == 0);
    CHECKF(rw == 3840 && rh == 2160, "2x 1080p logical got %dx%d (expected 3840x2160)", rw, rh);

    /* Same surface, no cap: still the full physical buffer. */
    CHECK(ncz_wayland_render_size(1920, 1080, 1.0, 0, 2.0, &rw, &rh) == 0);
    CHECKF(rw == 3840 && rh == 2160, "got %dx%d", rw, rh);

    /* Fractional 1.5x: 1920x1080 logical -> 2880x1620 physical. */
    CHECK(ncz_wayland_render_size(1920, 1080, 1.0, 0, 1.5, &rw, &rh) == 0);
    CHECKF(rw == 2880 && rh == 1620, "got %dx%d", rw, rh);

    /* 1.75x: 2194x1234 logical -> 3839.5->3840 x 2159.5->2160 (even). */
    CHECK(ncz_wayland_render_size(2194, 1234, 1.0, 0, 1.75, &rw, &rh) == 0);
    CHECKF(rw == 3840 && rh == 2160, "got %dx%d", rw, rh);

    /* Render-scale ladder in LOGICAL space: at 2x with rscale 0.5 and NO cap,
     * a 1920x1080 logical surface renders 960x540 logical -> 1920x1080
     * physical, upscaled by the compositor. */
    CHECK(ncz_wayland_render_size(1920, 1080, 0.5, 0, 2.0, &rw, &rh) == 1);
    CHECKF(rw == 1920 && rh == 1080, "got %dx%d (expected 1920x1080)", rw, rh);

    /* Logical cap respects the aspect ratio: 3840x2160 logical at 1x with the
     * 1080 cap -> 1920x1080 physical (the ladder, not the scale, reduces). */
    CHECK(ncz_wayland_render_size(3840, 2160, 1.0, 1080, 1.0, &rw, &rh) == 1);
    CHECKF(rw == 1920 && rh == 1080, "got %dx%d", rw, rh);

    /* Sizes are always even and at least 2. */
    CHECK(ncz_wayland_render_size(1001, 601, 0.75, 0, 1.75, &rw, &rh) == 1);
    CHECKF(rw % 2 == 0 && rh % 2 == 0, "odd size %dx%d", rw, rh);
    CHECKF(rw >= 2 && rh >= 2, "tiny size %dx%d", rw, rh);

    /* Degenerate: below 2px collapses to the raw physical (no scaling). */
    CHECK(ncz_wayland_render_size(1, 1, 1.0, 0, 2.0, &rw, &rh) == 0);
    CHECKF(rw == 2 && rh == 2, "got %dx%d", rw, rh);
}

/* Buffer and destination for a logical surface at an output scale. */
static void present(int lw, int lh, double scale, int viewporter, int *rw, int *rh, int *bs, int *fit) {
    ncz_wayland_render_size(lw, lh, 1.0, 0, scale, rw, rh);
    *fit = ncz_wayland_present(lw, lh, scale, viewporter, rw, rh, bs);
}

static void test_present(void) {
    int rw, rh, bs, fit;
    /* THE REGRESSION: a native-size buffer on a 2x output got no viewport
     * destination and was shown at twice the size (MacBookPro16,1). */
    present(1536, 960, 2.0, 1, &rw, &rh, &bs, &fit);
    CHECKF(rw == 3072 && rh == 1920 && fit == 1 && bs == 1, "2x got %dx%d fit %d bs %d", rw, rh, fit, bs);
    /* 1.5x keeps its physical buffer and has a destination too. */
    present(2560, 1440, 1.5, 1, &rw, &rh, &bs, &fit);
    CHECKF(rw == 3840 && rh == 2160 && fit == 1 && bs == 1, "1.5x got %dx%d fit %d bs %d", rw, rh, fit, bs);
    /* 1x native needs nothing; 1x reduced needs a destination. */
    present(1920, 1080, 1.0, 1, &rw, &rh, &bs, &fit);
    CHECK(rw == 1920 && rh == 1080 && fit == 0 && bs == 1);
    rw = 960; rh = 540;
    CHECK(ncz_wayland_present(1920, 1080, 1.0, 1, &rw, &rh, &bs) == 1 && rw == 960 && rh == 540);

    /* No wp_viewporter: a whole scale uses the core buffer scale (the buffer
     * must be an exact multiple), a fractional one the logical size. */
    present(1537, 961, 2.0, 0, &rw, &rh, &bs, &fit);
    CHECKF(rw == 3074 && rh == 1922 && fit == 0 && bs == 2, "got %dx%d fit %d bs %d", rw, rh, fit, bs);
    present(2560, 1440, 1.5, 0, &rw, &rh, &bs, &fit);
    CHECKF(rw == 2560 && rh == 1440 && fit == 0 && bs == 1, "got %dx%d fit %d bs %d", rw, rh, fit, bs);
    present(1920, 1080, 1.0, 0, &rw, &rh, &bs, &fit);
    CHECK(rw == 1920 && rh == 1080 && fit == 0 && bs == 1);
}

int main(void) {
    test_present();
    test_effective_scale();
    test_render_size_unscaled();
    test_render_size_scaled();
    if (fails == 0) {
        printf("PASS\n");
        return 0;
    }
    printf("FAIL %d\n", fails);
    return 1;
}
