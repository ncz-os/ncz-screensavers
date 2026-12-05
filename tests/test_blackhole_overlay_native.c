/* SPDX-License-Identifier: Apache-2.0 */
/* The Black Hole overlay drawn at drawable resolution (src/blackhole_overlay.c
 * bho_set_scene_size, src/blackhole_native_overlay.h).
 *
 * When the harness renders the scene below the drawable size and upscales it,
 * the text used to be drawn into the small scene frame and resampled with the
 * picture. It is now laid out and rasterised on the drawable, with the glyph
 * scale derived from the scene frame so the text keeps its on-screen size.
 * These are CPU-only checks (no GL, no display):
 *
 *   1. The ownership state: the overlay is drawn exactly once per frame, by the
 *      scene draw when no harness announced a larger drawable (Wayland harness,
 *      no scaling, equal sizes) and by the harness pass otherwise; a stale
 *      announcement never defers a later frame.
 *   2. Layout: for integer drawable/scene ratios every block has exactly the
 *      scene block's text, a cell height and extent k times larger, and a
 *      position within ceil(k/2) pixels of k times the scene position (margin
 *      rounding); for a fractional ratio the cell height is within half a glyph
 *      step of the ideal. HUD and classic fonts, promo, facts, caption.
 *   3. The HUD still reports the scene frame ("WxH" is the render size).
 *   4. Equal sizes (and no scene size) give the layout the overlay always had.
 *   5. The rasterised glyphs of a native block are the scene block's glyphs with
 *      every texel k times larger: finer texels, nothing else moved or added.
 *   6. At drawable size no two overlay blocks overlap and the caption stays on
 *      the frame, for every catalogue object, with the scene at half size.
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

static int blocks_equal(const bho_block *a, const bho_block *b)
{
    if (a->q != b->q || a->px != b->px || a->line_count != b->line_count ||
        a->max_chars != b->max_chars || a->pitch != b->pitch ||
        a->x != b->x || a->y != b->y || a->w != b->w || a->h != b->h)
        return 0;
    for (int i = 0; i < a->line_count; i++)
        if (strcmp(a->lines[i], b->lines[i])) return 0;
    return 1;
}

static int layouts_equal(const bho_layout *a, const bho_layout *b)
{
    if (a->n != b->n || a->font != b->font) return 0;
    for (int i = 0; i < a->n; i++)
        if (!blocks_equal(&a->b[i], &b->b[i])) return 0;
    return 1;
}

/* Scene block vs native block, integer ratio k. */
static void check_block_scaled(const bho_block *sb, const bho_block *nb, int k, int font)
{
    int fh = bho_font_height(font);
    BH_CHECK(sb->q == nb->q);
    BH_CHECK(sb->line_count == nb->line_count);
    for (int i = 0; i < sb->line_count; i++) BH_CHECK(!strcmp(sb->lines[i], nb->lines[i]));
    BH_CHECK(nb->px == k * sb->px);
    BH_CHECK(nb->px / fh == k * (sb->px / fh));
    BH_CHECK(fabsf(nb->w - (float)k * sb->w) < 1e-3f);
    BH_CHECK(fabsf(nb->h - (float)k * sb->h) < 1e-3f);
    if (sb->pitch > 0) BH_CHECK(nb->pitch == k * sb->pitch);
    float tol = ceilf(0.5f * (float)k);
    BH_CHECK(fabsf(nb->x - (float)k * sb->x) <= tol);
    BH_CHECK(fabsf(nb->y - (float)k * sb->y) <= tol);
}

static void check_layouts_scaled(const bho_layout *sl, const bho_layout *nl, int k, int font)
{
    BH_CHECK(sl->n == nl->n);
    BH_CHECK(sl->font == nl->font);
    for (int i = 0; i < sl->n && i < nl->n; i++) check_block_scaled(&sl->b[i], &nl->b[i], k, font);
}

static const char *FACT = "A deliberately long rotating fact line that wraps onto a second "
                          "line of the fact block at every frame size";

/* ---- 2/3/4. layout equivalence ----------------------------------------- */
typedef struct { int sw, sh, nw, nh, k; } Pair;
static const Pair pairs[] = {
    {1920, 1080, 3840, 2160, 2}, {1280, 720, 2560, 1440, 2}, {1280, 800, 2560, 1600, 2},
    {1440, 900, 2880, 1800, 2},  {960, 540, 3840, 2160, 4},  {1080, 1920, 2160, 3840, 2},
    {1920, 1080, 1920, 1080, 1},
    {2560, 1440, 3840, 2160, 0}, {1500, 844, 3840, 2160, 0},     /* k = 0: fractional ratios */
};
#define NPAIRS ((int)(sizeof pairs / sizeof pairs[0]))

static void check_pair(const Pair *p, int font)
{
    bho_fields f;
    bho_layout sc, nat, plain_nat;
    bho_layout sp, np, sf, nf;
    fields_for(&f, font, p->sw, p->sh);

    /* the scene frame's own layout, no scene size set */
    bho_set_scene_size(0, 0);
    BH_CHECK(bho_layout_build(&sc, &f, p->sw, p->sh) == 0);
    float slift = bho_fact_lift(p->sw, p->sh);
    BH_CHECK(bho_promo_build_lift(&sp, p->sw, p->sh, slift) == 0);
    BH_CHECK(bho_fact_layout(&sf, FACT, p->sw, p->sh, 0.f) == 0);
    BH_CHECK(bho_layout_build(&plain_nat, &f, p->nw, p->nh) == 0);

    /* the drawable layout with the scene size declared */
    bho_set_scene_size(p->sw, p->sh);
    BH_CHECK(bho_layout_build(&nat, &f, p->nw, p->nh) == 0);
    float nlift = bho_fact_lift(p->nw, p->nh);
    BH_CHECK(bho_promo_build_lift(&np, p->nw, p->nh, nlift) == 0);
    BH_CHECK(bho_fact_layout(&nf, FACT, p->nw, p->nh, 0.f) == 0);
    bho_set_scene_size(0, 0);

    /* 3: the render size text is the scene frame's, in both layouts */
    char want[32];
    snprintf(want, sizeof want, "%dx%d", p->sw, p->sh);
    int found = 0;
    for (int i = 0; i < nat.n; i++)
        for (int l = 0; l < nat.b[i].line_count; l++)
            if (!strcmp(nat.b[i].lines[l], want)) found++;
    BH_CHECK(found == 1);

    if (p->k >= 1) {
        check_layouts_scaled(&sc, &nat, p->k, font);
        check_layouts_scaled(&sp, &np, p->k, BHO_FONT_HUD);
        check_layouts_scaled(&sf, &nf, p->k, BHO_FONT_HUD);
        BH_CHECK(fabsf(nlift - (float)p->k * slift) < 1e-3f);
        /* promo and facts keep their stack relation: facts below promo */
        BH_CHECK(np.b[0].y + np.b[0].h <= nf.b[0].y);
    }
    if (p->k == 1) {
        /* 4: equal sizes with the scene size declared == the plain layout */
        BH_CHECK(layouts_equal(&sc, &nat));
        BH_CHECK(layouts_equal(&sp, &np));
        BH_CHECK(layouts_equal(&sf, &nf));
    }
    if (p->k == 0) {
        /* fractional ratio: cell height within half a glyph step of the ideal */
        double ratio = (double)(p->nw < p->nh ? p->nw : p->nh) / (double)(p->sw < p->sh ? p->sw : p->sh);
        for (int i = 0; i < sc.n; i++) {
            double ideal = (double)(sc.b[i].px / bho_font_height(font)) * ratio;
            double got = (double)(nat.b[i].px / bho_font_height(font));
            BH_CHECK(fabs(got - ideal) <= 0.5 + 1e-9);
            BH_CHECK(got >= 1.0);
        }
    }
    (void)plain_nat;
}

/* ---- 5. rasterised glyphs --------------------------------------------- */
/* The draw (bho_draw_ink) places cell k of line l at (x + k * adv, y + l * pitch)
 * and magnifies every atlas texel by the block's integer glyph scale. */
static unsigned char *raster_block(const bho_block *b, int font, int *ow, int *oh)
{
    int fh = bho_font_height(font), fw = bho_font_width(font);
    int scale = b->px / fh;
    int adv = (fw + (font == BHO_FONT_CLASSIC ? 1 : 2)) * scale;
    int pitch = b->pitch > 0 ? b->pitch : (fh + BHO_LINE_GAP) * scale;
    int W = (int)ceilf(b->w), H = (int)ceilf(b->h);
    unsigned char *m = calloc((size_t)W * H, 1);
    BH_CHECK(m != NULL);
    for (int l = 0; l < b->line_count; l++)
        for (int c = 0; b->lines[l][c]; c++) {
            if (b->lines[l][c] <= ' ') continue;
            int g = (unsigned char)b->lines[l][c] - 0x20;
            for (int row = 0; row < fh; row++)
                for (int col = 0; col < fw; col++) {
                    if (!bho_font_texel(font, g, col, row)) continue;
                    for (int dy = 0; dy < scale; dy++)
                        for (int dx = 0; dx < scale; dx++) {
                            int x = c * adv + col * scale + dx, y = l * pitch + row * scale + dy;
                            BH_CHECK(x >= 0 && x < W && y >= 0 && y < H);   /* inside the block */
                            m[(size_t)y * W + x] = 1;
                        }
                }
        }
    *ow = W;
    *oh = H;
    return m;
}

static void check_raster(const Pair *p, int font)
{
    bho_fields f;
    bho_layout sc, nat;
    fields_for(&f, font, p->sw, p->sh);
    bho_set_scene_size(0, 0);
    BH_CHECK(bho_layout_build(&sc, &f, p->sw, p->sh) == 0);
    bho_set_scene_size(p->sw, p->sh);
    BH_CHECK(bho_layout_build(&nat, &f, p->nw, p->nh) == 0);
    bho_set_scene_size(0, 0);
    long lit_s = 0, lit_n = 0;
    for (int i = 0; i < sc.n; i++) {
        int sw_, sh_, nw_, nh_;
        unsigned char *a = raster_block(&sc.b[i], font, &sw_, &sh_);
        unsigned char *b = raster_block(&nat.b[i], font, &nw_, &nh_);
        BH_CHECK(nw_ == p->k * sw_ && nh_ == p->k * sh_);
        for (int y = 0; y < nh_; y++)
            for (int x = 0; x < nw_; x++) {
                unsigned char want = a[(size_t)(y / p->k) * sw_ + x / p->k];   /* nearest k-fold */
                BH_CHECK(b[(size_t)y * nw_ + x] == want);
                lit_n += b[(size_t)y * nw_ + x];
            }
        for (int j = 0; j < sw_ * sh_; j++) lit_s += a[j];
        free(a);
        free(b);
    }
    BH_CHECK(lit_s > 0);
    BH_CHECK(lit_n == lit_s * p->k * p->k);        /* exactly k^2 more pixels, no more, no fewer */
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
    bho_set_scene_size(nw / 2, nh / 2);
    BH_CHECK(bho_layout_build(&corners, &f, nw, nh) == 0);
    float lift = facts ? bho_fact_lift(nw, nh) : 0.f;
    if (promo) BH_CHECK(bho_promo_build_lift(&play, nw, nh, lift) == 0);
    if (facts) BH_CHECK(bho_fact_layout(&flay, FACT, nw, nh, 0.f) == 0);
    float anchor = bho_caption_anchor(nw, nh, promo, facts);
    if (promo) BH_CHECK(anchor == play.b[0].y);
    else if (facts) BH_CHECK(anchor == flay.b[0].y);
    bho_caption_layout_above(&cap, tele ? &corners : &empty, anchor, o, nw, nh);
    bho_set_scene_size(0, 0);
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

    for (int i = 0; i < NPAIRS; i++)
        for (int font = BHO_FONT_HUD; font <= BHO_FONT_CLASSIC; font++) check_pair(&pairs[i], font);

    for (int i = 0; i < NPAIRS; i++) {
        if (pairs[i].k < 1) continue;
        for (int font = BHO_FONT_HUD; font <= BHO_FONT_CLASSIC; font++) check_raster(&pairs[i], font);
    }

    /* the scene size is cleared: a plain call is the plain layout again */
    {
        bho_fields f;
        bho_layout a, b;
        fields_for(&f, BHO_FONT_HUD, 1920, 1080);
        bho_set_scene_size(0, 0);
        BH_CHECK(bho_layout_build(&a, &f, 3840, 2160) == 0);
        bho_set_scene_size(1920, 1080);
        bho_set_scene_size(-1, 1080);                    /* invalid: back to plain */
        BH_CHECK(bho_layout_build(&b, &f, 3840, 2160) == 0);
        BH_CHECK(layouts_equal(&a, &b));
        BH_CHECK(a.b[0].px / bho_font_height(BHO_FONT_HUD) == 3);   /* plain 4K scale: 3 */
        bho_set_scene_size(1920, 1080);
        BH_CHECK(bho_layout_build(&b, &f, 3840, 2160) == 0);
        BH_CHECK(b.b[0].px / bho_font_height(BHO_FONT_HUD) == 2);   /* scene-1080p text size: 2 */
        bho_set_scene_size(0, 0);
    }

    static const int sizes[][2] = {{2560, 1440}, {3840, 2160}, {2880, 1800}, {3456, 2234}, {2160, 3840}};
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

    printf("blackhole native overlay: ownership, %d size pairs x 2 fonts, rasters, %d stacks\n",
           NPAIRS, stacks_checked);
    return 0;
}
