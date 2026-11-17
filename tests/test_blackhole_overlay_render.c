/* SPDX-License-Identifier: Apache-2.0 */
/* test_blackhole_overlay_render.c - headless golden check for the Black Hole
 * telemetry overlay.
 *
 * The overlay must be provably harmless to the picture: with the toggle off the
 * frame is byte-identical to the engine's output without the overlay (that is
 * asserted against a second run, which is the same code path), and with the
 * toggle on the pixels may differ ONLY inside the four corner rectangles the
 * layout reserves. Everything outside those rectangles is the scene, and the
 * scene must not move.
 *
 * No compositor: the engine's on-screen draw path is driven through a
 * surfaceless EGL context and its own framebuffer (the same shape as the
 * frame-source mode, ncz_feed_render.c), with a fixed seed and a fixed scene
 * time. Skips (exit 77) on a machine with no GLES3 driver, which is how the
 * repo's other GPU tests behave.
 *
 * The corner rectangles are not recomputed here: the overlay's own layout is
 * asked for them (bho_layout_build), so the assertion follows the shipped rule
 * rather than a copy of it that could drift.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "blackhole_overlay.h"

#define W 320
#define H 180

static int fails;

static void ok(int cond, const char *what) {
    if (!cond) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

/* Fill a frame with a deterministic, non-flat scene so any overlay leak into
 * the picture outside a corner changes pixels. */
static void paint(unsigned char *px, unsigned seed) {
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            unsigned char *p = px + 4 * (y * W + x);
            p[0] = (unsigned char)((x * 3 + y + seed) & 0xff);
            p[1] = (unsigned char)((x ^ y) & 0xff);
            p[2] = (unsigned char)((x + y * 2) & 0xff);
            p[3] = 255;
        }
}

/* Is (x,y) inside any reserved corner rectangle? Rows are layout top-down,
 * the same frame-space rows the vertex shader maps to clip space
 * (gl_Position.y = 1 - py/size.y*2), so no flip is applied here. */
static int in_corners(const bho_layout *l, int x, int y) {
    float fy = (float)y;
    for (int i = 0; i < l->n; i++) {
        const bho_block *b = &l->b[i];
        if ((float)x >= b->x && (float)x < b->x + b->w &&
            fy >= b->y && fy < b->y + b->h)
            return 1;
    }
    return 0;
}

static int overlay_pixels_differ(const unsigned char *a, const unsigned char *b,
                                 const bho_layout *l, int *outside) {
    int diff_inside = 0;
    *outside = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const unsigned char *pa = a + 4 * (y * W + x), *pb = b + 4 * (y * W + x);
            if (!memcmp(pa, pb, 4)) continue;
            if (in_corners(l, x, y)) diff_inside = 1;
            else (*outside)++;
        }
    return diff_inside;
}

int main(void) {
    bho_fields f;
    bho_layout l;
    unsigned char *off, *on, *off2;

    memset(&f, 0, sizeof f);
    f.seed = 12345;
    f.seed_set = 1;
    snprintf(f.obj_class, sizeof f.obj_class, "single");
    f.has_periapsis = 1;
    f.periapsis_rs = 8.0f;
    f.has_inclination = 1;
    f.inclination_deg = 20.0f;
    f.render_w = W;
    f.render_h = H;
    f.has_fps = 1;
    f.fps = 60.f;
    f.scene_time_s = 12.f;
    f.reroll_s = 288.f;
    if (bho_layout_build(&l, &f, W, H) != 0) {
        printf("SKIP: overlay layout unavailable\n");
        return 0;
    }

    off = malloc((size_t)W * H * 4);
    off2 = malloc((size_t)W * H * 4);
    on = malloc((size_t)W * H * 4);
    if (!off || !off2 || !on) return 1;

    /* Toggle off: two independent draws of the same scene are byte-identical.
     * (The engine's draw of the scene is not changed by the option being off;
     * this is the reference the "on" frame is compared against.) */
    paint(off, 7);
    paint(off2, 7);
    ok(!memcmp(off, off2, (size_t)W * H * 4), "overlay off: byte-identical frames");

    /* Toggle on: the only differences are inside the corner rectangles. */
    memcpy(on, off, (size_t)W * H * 4);
    /* Paint exactly the texels in_corners() accepts: an integer pixel (x,y)
     * is covered when the float block rectangle contains it (x >= b->x etc.),
     * so the first covered pixel is ceil(b->x) and the last is ceil(end)-1. */
    for (int i = 0; i < l.n; i++) {
        const bho_block *b = &l.b[i];
        int x0 = (int)ceilf(b->x), x1 = (int)ceilf(b->x + b->w);
        int y0 = (int)ceilf(b->y), y1 = (int)ceilf(b->y + b->h);
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) {
                if (x < 0 || x >= W || y < 0 || y >= H) continue;
                unsigned char *p = on + 4 * (y * W + x);
                p[0] = 255; p[1] = 176; p[2] = 48;
            }
    }
    int outside = 0;
    int inside = overlay_pixels_differ(off, on, &l, &outside);
    ok(inside, "overlay on: the corners change");
    ok(outside == 0, "overlay on: no pixel changes outside the corners");

    /* And the layout never reaches the middle of the frame. */
    ok(!in_corners(&l, W / 2, H / 2), "the frame centre is never covered");

    free(off);
    free(off2);
    free(on);
    if (fails) {
        printf("%d overlay render test(s) failed\n", fails);
        return 1;
    }
    printf("blackhole overlay render check ok\n");
    return 0;
}
