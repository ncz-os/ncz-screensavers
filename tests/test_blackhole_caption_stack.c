/* SPDX-License-Identifier: Apache-2.0 */
/* The object caption is bottom-anchored one line pitch above the promo URL
 * (and the rotating fact lines beneath it), horizontally centred, never
 * vertically centred, and its lines never overlap, for every catalogue object
 * at every supported frame size with promo/facts/telemetry on and off. */
#include "bh_check.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "blackhole_overlay.h"

static const int sizes[][2] = {
    {1280, 720}, {1920, 1080}, {2560, 1440}, {3840, 2160},
    {3456, 2234}, {1024, 768}, {1440, 900}, {1080, 1920},
};
#define NSIZES ((int)(sizeof sizes / sizeof sizes[0]))

static int overlap(const bho_block *a, const bho_block *b)
{
    return a->x < b->x + b->w && b->x < a->x + a->w &&
           a->y < b->y + b->h && b->y < a->y + a->h;
}

static int checked;

static void check_one(const bh_object *o, int font, int w, int h, int promo, int facts, int tele)
{
    bho_fields fields = {.font = font, .obj_class = "single", .has_spin = 1,
                         .render_w = w, .render_h = h, .has_camera = 1};
    bho_layout corners, empty = {.font = font}, cap, play, flay;
    memset(&play, 0, sizeof play);
    memset(&flay, 0, sizeof flay);
    BH_CHECK(bho_layout_build(&corners, &fields, w, h) == 0);

    float lift = facts ? bho_fact_lift(w, h) : 0.f;
    if (promo) BH_CHECK(bho_promo_build_lift(&play, w, h, lift) == 0);
    if (facts)
        BH_CHECK(bho_fact_layout(&flay,
                                 "A deliberately long rotating fact line that wraps onto a second "
                                 "line of the fact block at every frame size",
                                 w, h, 0.f) == 0);

    float anchor = bho_caption_anchor(w, h, promo, facts);
    if (promo) BH_CHECK(anchor == play.b[0].y);
    else if (facts) BH_CHECK(anchor == flay.b[0].y);
    else BH_CHECK(anchor == 0.f);

    bho_caption_layout_above(&cap, tele ? &corners : &empty, anchor, o, w, h, NULL);
    if (cap.n != 1) {
        printf("caption did not lay out: %s font %d %dx%d promo %d facts %d tele %d\n",
               o->preset, font, w, h, promo, facts, tele);
        BH_CHECK(cap.n == 1);
        return;
    }
    checked++;
    const bho_block *b = &cap.b[0];
    int fh = bho_font_height(font);
    int scale = b->px / fh;
    BH_CHECK(scale >= 1);

    /* inside the frame, horizontally centred */
    BH_CHECK(b->x >= 0 && b->x + b->w <= w && b->y >= 0 && b->y + b->h <= h);
    BH_CHECK(fabsf((b->x + b->w / 2) - w / 2.f) <= 1.5f * scale + 1.f);

    /* lines never overlap, outlines (one scale step each side) included */
    BH_CHECK(b->pitch >= (fh + 2) * scale + scale);
    BH_CHECK(b->pitch - fh * scale >= 2 * scale + 1);
    BH_CHECK(b->line_count >= 2);
    BH_CHECK(fabsf(b->h - ((b->line_count - 1) * b->pitch + fh * scale)) < 0.5f);

    /* not vertically centred: the block sits in the lower half */
    BH_CHECK(b->y + b->h / 2 > h / 2.f);

    /* clear of promo, facts and corners */
    if (promo) {
        BH_CHECK(!overlap(b, &play.b[0]));
        BH_CHECK(b->y + b->h <= play.b[0].y - b->pitch + 0.5f);
    }
    if (facts)
        for (int i = 0; i < flay.n; i++) {
            BH_CHECK(!overlap(b, &flay.b[i]));
            if (!promo) BH_CHECK(b->y + b->h <= flay.b[0].y - b->pitch + 0.5f);
        }
    if (tele)
        for (int i = 0; i < corners.n; i++)
            BH_CHECK(!overlap(b, &corners.b[i]));
    if (!promo && !facts)
        BH_CHECK(b->y + b->h <= h - roundf((w < h ? w : h) * BHO_MARGIN_FRAC) + 0.5f);
}

static void check_object(const bh_object *o)
{
    for (int s = 0; s < NSIZES; s++)
        for (int font = BHO_FONT_HUD; font <= BHO_FONT_CLASSIC; font++)
            for (int m = 0; m < 8; m++)
                check_one(o, font, sizes[s][0], sizes[s][1], m & 1, !!(m & 2), !!(m & 4));
}

int main(void)
{
    int n = 0;
    for (size_t i = 0; i < sizeof bh_objects / sizeof bh_objects[0]; i++, n++)
        check_object(&bh_objects[i]);
    for (size_t i = 0; i < BH_OBJECTS_GEN_COUNT; i++, n++)
        check_object(&bh_objects_gen[i]);
    BH_CHECK(n == 194);
    printf("blackhole caption stack: %d objects, %d layouts checked\n", n, checked);
    return 0;
}
