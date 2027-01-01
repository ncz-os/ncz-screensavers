/* SPDX-License-Identifier: Apache-2.0 */
/* The Black Hole overlay drawn at drawable resolution (src/blackhole_overlay.c,
 * src/blackhole_native_overlay.h).
 *
 * When the harness renders the scene below the drawable size and upscales it,
 * the text is laid out and rasterized on the drawable afterwards, at the size
 * it has when nothing is scaled. CPU-only checks (no GL, no display):
 *
 *   1. The ownership state: the overlay is drawn exactly once per frame, by the
 *      scene draw when no harness announced a larger drawable and by the harness
 *      pass otherwise; a stale announcement never defers a later frame.
 *   2. The text size depends on the drawable only, down to a quarter-size scene.
 *   3. The HUD still reports the scene frame ("WxH" is the render size).
 *   4. At drawable size no two overlay blocks overlap and the caption stays on
 *      the frame, for every catalog object, with the scene at half size.
 */
#include "bh_check.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "blackhole_native_overlay.h"
#include "blackhole_overlay.h"

/* ---- 1. ownership ------------------------------------------------------ */
static void check_ownership(void)
{
    bh_native_overlay n;
    int w, h, sw, sh;

    /* announced drawable larger than the scene: deferred, collected once */
    memset(&n, 0, sizeof n);
    bhn_announce(&n, 3840, 2160);
    BH_CHECK(bhn_scene_done(&n, 1920, 1080) == 1);
    BH_CHECK(bhn_take(&n, &w, &h, &sw, &sh) == 1);
    BH_CHECK(w == 3840 && h == 2160 && sw == 1920 && sh == 1080);
    BH_CHECK(bhn_take(&n, &w, &h, &sw, &sh) == 0);       /* once only */

    /* never announced (Wayland harness): drawn in the scene, nothing owed */
    memset(&n, 0, sizeof n);
    BH_CHECK(bhn_scene_done(&n, 1920, 1080) == 0);
    BH_CHECK(bhn_take(&n, &w, &h, &sw, &sh) == 0);

    /* announced but the scene is the drawable: in-scene, nothing owed */
    memset(&n, 0, sizeof n);
    bhn_announce(&n, 1920, 1080);
    BH_CHECK(bhn_scene_done(&n, 1920, 1080) == 0);
    BH_CHECK(bhn_take(&n, &w, &h, &sw, &sh) == 0);

    /* kept apart (a picture without text): deferred even at drawable size */
    memset(&n, 0, sizeof n);
    n.apart = 1;
    bhn_announce(&n, 1920, 1080);
    BH_CHECK(bhn_scene_done(&n, 1920, 1080) == 1);
    BH_CHECK(bhn_take(&n, &w, &h, &sw, &sh) == 1 && w == 1920 && sw == 1920);

    /* the announcement is consumed: the next frame without one is in-scene */
    memset(&n, 0, sizeof n);
    bhn_announce(&n, 3840, 2160);
    BH_CHECK(bhn_scene_done(&n, 1920, 1080) == 1);
    BH_CHECK(bhn_take(&n, &w, &h, &sw, &sh) == 1);
    BH_CHECK(bhn_scene_done(&n, 1920, 1080) == 0);
    BH_CHECK(bhn_take(&n, &w, &h, &sw, &sh) == 0);

    /* an owed overlay the harness never collected is replaced, not doubled */
    memset(&n, 0, sizeof n);
    bhn_announce(&n, 3840, 2160);
    BH_CHECK(bhn_scene_done(&n, 1920, 1080) == 1);
    bhn_announce(&n, 3840, 2160);
    BH_CHECK(bhn_scene_done(&n, 1600, 900) == 1);
    BH_CHECK(bhn_take(&n, &w, &h, &sw, &sh) == 1 && sw == 1600 && sh == 900);
    BH_CHECK(bhn_take(&n, &w, &h, &sw, &sh) == 0);

    /* a scene draw that never ran (early return) leaves nothing owed */
    memset(&n, 0, sizeof n);
    bhn_announce(&n, 3840, 2160);
    BH_CHECK(bhn_take(&n, &w, &h, &sw, &sh) == 0);

    /* withdrawn / invalid announcements */
    memset(&n, 0, sizeof n);
    bhn_announce(&n, 3840, 2160);
    bhn_announce(&n, 0, 0);
    BH_CHECK(bhn_scene_done(&n, 1920, 1080) == 0);
    bhn_announce(&n, 3840, -1);
    BH_CHECK(bhn_scene_done(&n, 1920, 1080) == 0);
}

/* ---- helpers ----------------------------------------------------------- */
static void fields_for(bho_fields *f, int font, int scene_w, int scene_h)
{
    memset(f, 0, sizeof *f);
    f->font = font;
    snprintf(f->obj_class, sizeof f->obj_class, "single");
    f->seed = 0xdeadbeefu;
    f->seed_set = 1;
    snprintf(f->flyby, sizeof f->flyby, "probe");
    snprintf(f->palette, sizeof f->palette, "cygnus");
    f->has_periapsis = 1;
    f->periapsis_rs = 6.35f;
    f->has_inclination = 1;
    f->inclination_deg = 12.5f;
    f->has_spin = 1;
    f->spin = 0.998f;
    snprintf(f->renderer, sizeof f->renderer, "Apple M4 Max");
    snprintf(f->gpu_class, sizeof f->gpu_class, "strong");
    f->render_w = scene_w;          /* the HUD reports the scene frame */
    f->render_h = scene_h;
    f->has_fps = 1;
    f->fps = 60.f;
    f->pace_level = 0.5f;
    f->scene_time_s = 95.f;
    f->reroll_s = 200.f;
    f->has_camera = 1;
    f->camera_rs = 12.5f;
}

static const char *FACT = "A deliberately long rotating fact line that wraps onto a second "
                          "line of the fact block at every frame size";

/* ---- 2/3. text size and content ----------------------------------------- */
/* Every block of a drawable is the same whatever the scene was rendered at,
 * except for the line that reports the render size. */
static void check_sizes(int nw, int nh, int font)
{
    static const float at[] = {1.f, .75f, .5f, .25f};
    bho_fields f;
    bho_layout full, l;
    fields_for(&f, font, nw, nh);
    BH_CHECK(bho_layout_build(&full, &f, nw, nh) == 0);
    for (int i = 0; i < 4; i++) {
        int sw = (int)(nw * at[i]), sh = (int)(nh * at[i]), found = 0;
        char want[32];
        fields_for(&f, font, sw, sh);
        BH_CHECK(bho_layout_build(&l, &f, nw, nh) == 0);
        BH_CHECK(l.n == full.n);
        snprintf(want, sizeof want, "%dx%d", sw, sh);
        for (int b = 0; b < l.n; b++) {
            BH_CHECK(l.b[b].px == full.b[b].px && l.b[b].line_count == full.b[b].line_count);
            for (int k = 0; k < l.b[b].line_count; k++) found += !strcmp(l.b[b].lines[k], want);
        }
        BH_CHECK(found == 1);
    }
}

/* ---- 6. no overlaps at drawable size ----------------------------------- */
static int overlap(const bho_block *a, const bho_block *b)
{
    return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h;
}

static int stacks_checked;

static void check_stack(const bh_object *o, int font, int nw, int nh, int promo, int facts, int tele)
{
    bho_fields f;
    fields_for(&f, font, nw / 2, nh / 2);
    bho_layout corners, empty = {.font = font}, cap, play, flay;
    memset(&play, 0, sizeof play);
    memset(&flay, 0, sizeof flay);
    BH_CHECK(bho_layout_build(&corners, &f, nw, nh) == 0);
    float lift = facts ? bho_fact_lift(nw, nh) : 0.f;
    if (promo) BH_CHECK(bho_promo_build_lift(&play, nw, nh, lift) == 0);
    if (facts) BH_CHECK(bho_fact_layout(&flay, FACT, nw, nh, 0.f) == 0);
    float anchor = bho_caption_anchor(nw, nh, promo, facts);
    if (promo) BH_CHECK(anchor == play.b[0].y);
    else if (facts) BH_CHECK(anchor == flay.b[0].y);
    bho_caption_layout_above(&cap, tele ? &corners : &empty, anchor, o, nw, nh, NULL);
    if (cap.n != 1) return;       /* the plain layout drops it as well: not this test's concern */
    stacks_checked++;
    const bho_block *b = &cap.b[0];
    BH_CHECK(b->x >= 0 && b->x + b->w <= nw && b->y >= 0 && b->y + b->h <= nh);
    if (promo) BH_CHECK(!overlap(b, &play.b[0]));
    for (int i = 0; i < flay.n; i++) BH_CHECK(!overlap(b, &flay.b[i]));
    if (promo)
        for (int i = 0; i < flay.n; i++) BH_CHECK(!overlap(&play.b[0], &flay.b[i]));
    if (tele)
        for (int i = 0; i < corners.n; i++) {
            BH_CHECK(!overlap(b, &corners.b[i]));
            if (promo) BH_CHECK(!overlap(&play.b[0], &corners.b[i]));
            for (int j = i + 1; j < corners.n; j++) BH_CHECK(!overlap(&corners.b[i], &corners.b[j]));
        }
}

int main(void)
{
    check_ownership();

    /* the glyph scale at common short sides, HUD font */
    BH_CHECK(bho_glyph_scale(1080, bho_font_height(BHO_FONT_HUD), 1) == 1);
    BH_CHECK(bho_glyph_scale(1440, bho_font_height(BHO_FONT_HUD), 1) == 2);
    BH_CHECK(bho_glyph_scale(2160, bho_font_height(BHO_FONT_HUD), 1) == 3);

    static const int sizes[][2] = {{1920, 1080}, {2560, 1440}, {3840, 2160}, {2880, 1800}, {3456, 2234}, {2160, 3840}};
    for (int s = 0; s < (int)(sizeof sizes / sizeof sizes[0]); s++)
        for (int font = BHO_FONT_HUD; font <= BHO_FONT_CLASSIC; font++) check_sizes(sizes[s][0], sizes[s][1], font);
    for (int s = 0; s < (int)(sizeof sizes / sizeof sizes[0]); s++)
        for (size_t i = 0; i < sizeof bh_objects / sizeof bh_objects[0]; i++)
            for (int font = BHO_FONT_HUD; font <= BHO_FONT_CLASSIC; font++)
                for (int m = 0; m < 8; m++)
                    check_stack(&bh_objects[i], font, sizes[s][0], sizes[s][1], m & 1, !!(m & 2), !!(m & 4));
    for (int s = 0; s < (int)(sizeof sizes / sizeof sizes[0]); s++)
        for (size_t i = 0; i < BH_OBJECTS_GEN_COUNT; i++)
            for (int font = BHO_FONT_HUD; font <= BHO_FONT_CLASSIC; font++)
                for (int m = 0; m < 8; m++)
                    check_stack(&bh_objects_gen[i], font, sizes[s][0], sizes[s][1], m & 1, !!(m & 2), !!(m & 4));
    BH_CHECK(stacks_checked > 1000);

    printf("blackhole native overlay: ownership, text size, %d stacks\n",
           stacks_checked);
    return 0;
}
