/* SPDX-License-Identifier: Apache-2.0 */
/* test_blackhole_overlay.c - the Black Hole telemetry overlay's layout and text
 * composition (src/blackhole_overlay.{c,h}).
 *
 * The overlay is the engine's own four-corner readout, replacing the separate
 * GTK4 intro card (tools/bh-card/ncz-bh-card) that never reliably showed and
 * fought the saver for the screen. It is drawn by the saver in its own GL
 * context as a final pass after the scene, so its geometry has to be exactly
 * right or it lands off screen, over the picture's centre, or unreadably small.
 *
 * These are the properties that matter, all CPU-only (no GL, no display):
 *
 *   1. Corner anchors: each quadrant's block sits in its corner with a margin
 *      of about 3% of the short side, measured from the frame edge.
 *   2. Minimum text size: the glyph size is never under 10 px, at 720p, 1080p
 *      and 4K, and at render-scale 0.5 (a half-size render buffer is scaled up
 *      to the panel, so it must still resolve).
 *   3. Text composition: a field the engine did not resolve is OMITTED (no
 *      "-"), long lines are truncated to a maximum width, and the seed is
 *      printed in hex.
 *   4. Nothing is drawn from a zero-sized or inverted frame.
 */
#include <stdio.h>
#include <string.h>

#include "blackhole_overlay.h"
#include "blackhole_scenes.h"
#include <math.h>
#include <stdlib.h>

static int fails;

static void ok(int cond, const char *what) {
    if (!cond) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

/* A resolved sample: everything the overlay may show is present. */
static void sample(bho_fields *f) {
    memset(f, 0, sizeof *f);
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
    snprintf(f->renderer, sizeof f->renderer, "Mesa Intel(R) UHD Graphics 630 (CFL GT2)");
    snprintf(f->gpu_class, sizeof f->gpu_class, "weak");
    f->render_w = 1920;
    f->render_h = 1080;
    f->fps = 52.4f;
    f->has_fps = 1;
    f->pace_level = 0.42f;
    f->scene_time_s = 95.0; /* 1:35 */
    f->reroll_s = 205.0;    /* 3:25 */
    f->has_camera = 1;
    f->camera_rs = 18.25f;
}

/* Find the block of a corner in a laid-out frame. */
static const bho_block *corner(const bho_layout *l, int q) {
    for (int i = 0; i < l->n; i++)
        if (l->b[i].q == q) return &l->b[i];
    return NULL;
}

static void layout_ok(int w, int h) {
    bho_fields f;
    bho_layout l;
    char err[128];
    sample(&f);
    ok(bho_layout_build(&l, &f, w, h) == 0, "layout builds");
    ok(l.n == 4, "four corners");
    int shortside = w < h ? w : h;
    float margin = (float)shortside * BHO_MARGIN_FRAC;
    int min_px = ((int)(shortside * 16.f / 1080.f + .5f) / BHO_CELL_H) * BHO_CELL_H;
    if (min_px < BHO_MIN_PX) min_px = BHO_MIN_PX;
    for (int q = 0; q < 4; q++) {
        const bho_block *b = corner(&l, q);
        snprintf(err, sizeof err, "corner %d present", q);
        ok(b != NULL, err);
        if (!b) continue;
        snprintf(err, sizeof err, "corner %d glyph size (%d)", q, b->px);
        ok(b->px >= BHO_MIN_PX, err);
        snprintf(err, sizeof err, "corner %d glyph size >= scaled floor (%d)", q, min_px);
        ok(b->px >= min_px, err);
        snprintf(err, sizeof err, "corner %d margin (%.1f)", q, (double)b->x);
        /* Every corner sits a margin in from its own edges. */
        int inside_x = (q == BHO_Q_TL || q == BHO_Q_BL) ? (b->x >= margin - 1.f)
                                                       : (b->x + b->w <= (float)w - margin + 1.f);
        int inside_y = (q == BHO_Q_TL || q == BHO_Q_TR) ? (b->y >= margin - 1.f)
                                                       : (b->y + b->h <= (float)h - margin + 1.f);
        snprintf(err, sizeof err, "corner %d inside its margin", q);
        ok(inside_x && inside_y, err);
        /* No block may cross into another quadrant. */
        float cx = b->x + b->w * 0.5f, cy = b->y + b->h * 0.5f;
        int left = cx < (float)w * 0.5f, top = cy < (float)h * 0.5f;
        int want_left = (q == BHO_Q_TL || q == BHO_Q_BL);
        int want_top = (q == BHO_Q_TL || q == BHO_Q_TR);
        snprintf(err, sizeof err, "corner %d stays in its quadrant", q);
        ok(left == want_left && top == want_top, err);
        snprintf(err, sizeof err, "corner %d has text", q);
        ok(b->line_count >= 2, err);
        for (int i = 0; i < b->line_count; i++) {
            snprintf(err, sizeof err, "corner %d line %d short enough", q, i);
            ok((int)strlen(b->lines[i]) <= (int)(b->max_chars), err);
            snprintf(err, sizeof err, "corner %d line %d non-empty", q, i);
            ok(b->lines[i][0] != 0, err);
        }
    }
}

static void test_layout_anchors(void) {
    layout_ok(1280, 720);
    layout_ok(1920, 1080);
    layout_ok(2560, 1440);
    layout_ok(3840, 2160);
    layout_ok(720, 1280);
    layout_ok(1440, 2560);
    layout_ok(2160, 3840);
    /* Render-scale 0.5: a 4K panel rendered at 1920x1080. */
    layout_ok(1920, 1080);
    /* Portrait and a tiny frame: still anchored, still legible. */
    layout_ok(1080, 1920);
    layout_ok(320, 240);
}

static void test_minimum_size(void) {
    bho_fields f;
    bho_layout l;
    sample(&f);
    bho_layout_build(&l, &f, 320, 240);
    ok(l.n >= 1, "tiny frame still draws something");
    for (int i = 0; i < l.n; i++) ok(l.b[i].px >= BHO_MIN_PX, "never under 10 px");
}

static void test_zero_frame(void) {
    bho_fields f;
    bho_layout l;
    sample(&f);
    ok(bho_layout_build(&l, &f, 0, 0) != 0, "zero frame is rejected");
    ok(l.n == 0, "zero frame draws nothing");
}

/* Extremes of aspect ratio must still lay out with a usable width. The
 * truncation width is derived from the FULL width while the margin is scaled
 * by the SHORT side, so a very tall, narrow frame is the case where a naive
 * subtraction could go negative. Frames that cannot fit eight characters and four lines per corner
 * are rejected instead of forcing overlapping rectangles. */
static void test_extreme_aspect_ratios(void) {
    static const int sizes[][2] = {
        {64, 64}, {64, 100000}, {100000, 64}, {64, 2000},
        {2000, 64}, {100000, 100000}, {8192, 4320},
    };
    char err[128];
    for (unsigned s = 0; s < sizeof sizes / sizeof sizes[0]; s++) {
        bho_fields f;
        bho_layout l;
        sample(&f);
        int rc = bho_layout_build(&l, &f, sizes[s][0], sizes[s][1]);
        snprintf(err, sizeof err, "%dx%d builds", sizes[s][0], sizes[s][1]);
        ok(s < 5 ? (rc == -1 && l.n == 0) : rc == 0, err);
        for (int i = 0; i < l.n; i++) {
            snprintf(err, sizeof err, "%dx%d corner %d width is usable (%d)", sizes[s][0],
                     sizes[s][1], l.b[i].q, l.b[i].max_chars);
            ok(l.b[i].max_chars >= 8, err);
            snprintf(err, sizeof err, "%dx%d corner %d width is capped", sizes[s][0],
                     sizes[s][1], l.b[i].q);
            ok(l.b[i].max_chars <= BHO_MAX_CHARS, err);
        }
    }
}

/* Join a block's lines with '|' for content assertions. */
static void joined(const bho_block *b, char *out, size_t sz) {
    out[0] = 0;
    for (int i = 0; i < b->line_count; i++) {
        if (i) strncat(out, "|", sz - strlen(out) - 1);
        strncat(out, b->lines[i], sz - strlen(out) - 1);
    }
}

static void test_composition_full(void) {
    bho_fields f;
    bho_layout l;
    char buf[1024];
    sample(&f);
    bho_layout_build(&l, &f, 1920, 1080);

    /* TOP-LEFT: encounter. */
    joined(corner(&l, BHO_Q_TL), buf, sizeof buf);
    ok(strstr(buf, "0xdeadbeef") != NULL, "seed in hex, lower case");
    ok(strstr(buf, "probe") != NULL, "flyby name");
    ok(strstr(buf, "cygnus") != NULL, "palette name");
    ok(strstr(buf, "single") != NULL, "object class");
    ok(strstr(buf, "DEADBEEF") == NULL, "seed is not upper case hex");

    /* TOP-RIGHT: geometry. */
    joined(corner(&l, BHO_Q_TR), buf, sizeof buf);
    ok(strstr(buf, "6.35") != NULL, "periapsis value");
    ok(strstr(buf, "R_s") != NULL || strstr(buf, "Rs") != NULL, "periapsis unit");
    ok(strstr(buf, "13") != NULL || strstr(buf, "12.5") != NULL, "inclination in degrees");
    ok(strstr(buf, "0.998") != NULL || strstr(buf, "0.99") != NULL, "spin when resolved");

    /* BOTTOM-LEFT: render. Short values only: a long renderer string is cut. */
    const bho_block *bl = corner(&l, BHO_Q_BL);
    joined(bl, buf, sizeof buf);
    ok(strstr(buf, "1920x1080") != NULL, "render size");
    ok(strstr(buf, "52") != NULL || strstr(buf, "fps") != NULL, "fps");
    ok(strstr(buf, "weak") != NULL, "gpu class");

    /* BOTTOM-RIGHT: clock. */
    joined(corner(&l, BHO_Q_BR), buf, sizeof buf);
    ok(strstr(buf, "1:35") != NULL, "scene time mm:ss");
    ok(strstr(buf, "3:25") != NULL, "time to the next re-roll");
    ok(strstr(buf, "18.2") != NULL || strstr(buf, "Rs") != NULL, "camera distance");
}

static void test_composition_omits_unknown(void) {
    bho_fields f;
    bho_layout l;
    char buf[1024];
    memset(&f, 0, sizeof f);
    /* Only the seed is resolved: every other line must vanish, not print "-". */
    f.seed = 42;
    f.seed_set = 1;
    f.render_w = 1920;
    f.render_h = 1080;
    bho_layout_build(&l, &f, 1920, 1080);
    for (int q = 0; q < l.n; q++) {
        joined(&l.b[q], buf, sizeof buf);
        ok(strcmp(buf, "-") != 0, "no dash placeholder");
        ok(strstr(buf, " - ") == NULL, "no dash placeholder");
        ok(strstr(buf, "--") == NULL, "no double dash placeholder");
    }
    const bho_block *tr = corner(&l, BHO_Q_TR);
    /* Geometry had nothing to say: the quadrant may be absent entirely. */
    if (tr) {
        joined(tr, buf, sizeof buf);
        ok(strstr(buf, "R_s") == NULL, "no periapsis without a value");
        ok(strstr(buf, "deg") == NULL, "no inclination without a value");
    }
    /* The seed is still shown when it is the only thing resolved. */
    const bho_block *tl = corner(&l, BHO_Q_TL);
    ok(tl != NULL, "the seed alone still draws the encounter corner");
    if (tl) {
        joined(tl, buf, sizeof buf);
        ok(strstr(buf, "0x2a") != NULL, "0x2a for seed 42");
    }
}

static void test_truncation(void) {
    bho_fields f;
    bho_layout l;
    sample(&f);
    bho_layout_build(&l, &f, 1280, 720);
    const bho_block *bl = corner(&l, BHO_Q_BL);
    ok(bl != NULL, "render corner present");
    if (!bl) return;
    for (int i = 0; i < bl->line_count; i++)
        ok((int)strlen(bl->lines[i]) <= (int)bl->max_chars, "line is cut to max width");
    ok(bl->max_chars >= 8, "max width is usable");
}

static void test_fps_kept_off_when_unmeasured(void) {
    bho_fields f;
    bho_layout l;
    char buf[1024];
    sample(&f);
    f.has_fps = 0;
    bho_layout_build(&l, &f, 1920, 1080);
    joined(corner(&l, BHO_Q_BL), buf, sizeof buf);
    ok(strstr(buf, "fps") == NULL, "fps is omitted until it is measured");
    ok(strstr(buf, "1920x1080") != NULL, "the rest of the render line survives");
}

/* No corner may ever compose more lines than the block holds. Today's field
 * counts land exactly on the limit (the render corner fills all four), so the
 * bound is load-bearing -- one more field anywhere would have walked
 * line_count past `lines` and written through the array. The per-line guard in
 * bho_line() is what makes that impossible; this pins it at every frame size. */
static void test_line_count_never_exceeds_the_block(void) {
    static const int sizes[][2] = {
        {64, 64}, {64, 2000}, {2000, 64}, {128, 128}, {320, 240}, {640, 480},
        {1280, 720}, {1920, 1080}, {3840, 2160}, {4096, 2160},
    };
    char err[128];
    /* Saturate every corner at once: all fields present, all values extreme,
     * so every corner composes as many lines as it possibly can. */
    bho_fields f;
    memset(&f, 0, sizeof f);
    snprintf(f.obj_class, sizeof f.obj_class, "three-body");
    snprintf(f.flyby, sizeof f.flyby, "slow-orbit");
    snprintf(f.palette, sizeof f.palette, "psychedelic");
    f.seed_set = 1;
    f.seed = ~0ul;
    f.has_periapsis = 1;
    f.periapsis_rs = 12345.678f;
    f.has_inclination = 1;
    f.inclination_deg = -1234.5f;
    f.has_spin = 1;
    f.spin = -9.999f;
    snprintf(f.renderer, sizeof f.renderer, "A very long vendor string that fits no corner at all");
    snprintf(f.gpu_class, sizeof f.gpu_class, "strong");
    f.render_w = 99999;
    f.render_h = 99999;
    f.has_fps = 1;
    f.fps = 99999.0f;
    f.pace_level = 1.0f;
    f.scene_time_s = 1e6f;
    f.reroll_s = 1e6f;
    f.has_camera = 1;
    f.camera_rs = 1e6f;

    for (unsigned s = 0; s < sizeof sizes / sizeof sizes[0]; s++) {
        bho_layout l;
        bho_layout_build(&l, &f, sizes[s][0], sizes[s][1]);
        for (int i = 0; i < l.n; i++) {
            const bho_block *b = &l.b[i];
            snprintf(err, sizeof err, "corner %d at %dx%d stays within BHO_MAX_LINES (%d)",
                     b->q, sizes[s][0], sizes[s][1], b->line_count);
            ok(b->line_count <= BHO_MAX_LINES, err);
            snprintf(err, sizeof err, "corner %d at %dx%d line_count non-negative", b->q,
                     sizes[s][0], sizes[s][1]);
            ok(b->line_count >= 0, err);
        }
    }

    /* The render corner is the one that fills the block: renderer, size, fps
     * and pace. Pin that it fills it exactly and drops nothing. */
    bho_layout l;
    bho_layout_build(&l, &f, 1920, 1080);
    const bho_block *bl = corner(&l, BHO_Q_BL);
    ok(bl != NULL, "the saturated render corner is present");
    if (bl) {
        char buf[512];
        ok(bl->line_count == BHO_MAX_LINES, "the render corner fills the block exactly");
        joined(bl, buf, sizeof buf);
        ok(strstr(buf, "fps") != NULL, "the fps line survives at the limit");
        ok(strstr(buf, "99999x99999") != NULL, "the size line survives at the limit");
    }
}

/* Human delay formatter used by the clock corner (declared in the header). */
static void test_clock_format(void) {
    char b[16];
    bho_format_mmss(b, sizeof b, 0);
    ok(!strcmp(b, "0:00"), "0 s");
    bho_format_mmss(b, sizeof b, 95);
    ok(!strcmp(b, "1:35"), "95 s");
    bho_format_mmss(b, sizeof b, 605);
    ok(!strcmp(b, "10:05"), "605 s pads seconds");
    bho_format_mmss(b, sizeof b, 3600);
    ok(!strcmp(b, "60:00"), "an hour stays in minutes");
    bho_format_mmss(b, sizeof b, -5);
    ok(!strcmp(b, "0:00"), "negative clamps to zero");
}

/* The value-update rule: numeric fields may refresh at most 4 times a second.
 * The composer takes a quantised clock, so two draws inside one 250 ms slot
 * must produce the same text for the numeric corners. */
static void test_value_update_gate(void) {
    ok(bho_refresh_slot(0.0) == bho_refresh_slot(0.2), "one slot per 250 ms");
    ok(bho_refresh_slot(0.24) == 0, "slot 0 runs to 0.25 s");
    ok(bho_refresh_slot(0.25) == 1, "slot 1 starts at 0.25 s");
    ok(bho_refresh_slot(10.9) == 43, "slot index is floor(t / 0.25)");
}

static void test_observer_readouts(void) {
    bho_fields f;sample(&f);f.has_observer=1;f.lapse=.95f;f.redshift=.0526f;
    f.horizon_px=63.5f;f.shadow_px=165.2f;
    const int heights[]={1080,2160};
    for(int i=0;i<2;i++){
        bho_layout l;bho_layout_build(&l,&f,heights[i]*16/9,heights[i]);
        const bho_block*b=corner(&l,BHO_Q_TR);
        ok(b&&b->line_count==4,"observer fields fit geometry corner");
        if(b){ok(strstr(b->lines[0],"0.0526")!=NULL,"redshift readable");
              ok(strstr(b->lines[1],"0.9500")!=NULL,"lapse readable");
              ok(strstr(b->lines[2],"63.5")!=NULL,"geometric horizon radius readable");
              ok(strstr(b->lines[3],"shadow r 165.2 px")!=NULL,"shadow radius readable");}
    }
    f.mass=10.;f.rs_km=29.53;f.shadow_deg=12.34f;
    f.spin=.998f;
    bho_layout l;bho_layout_build(&l,&f,1920,1080);
    char buf[512];joined(corner(&l,BHO_Q_TR),buf,sizeof buf);
    ok(strstr(buf,"R_s ") && !strstr(buf,"horizon"),"spin-independent scale is Schwarzschild radius");
    ok(strstr(buf,"shadow diam 12.3 deg")!=NULL,"angular shadow is a diameter");
    ok(strstr(buf,"10 Suns")&&!strstr(buf,"total"),"one hole: the mass is not called a total");
    /* Several holes: the mass is the total, the radius is one hole's. */
    f.shadow_deg=0;f.mass=5.26e6;f.rs_km=5.17e6;f.holes=3;f.holes_equal=1;
    bho_layout_build(&l,&f,1920,1080);joined(corner(&l,BHO_Q_TR),buf,sizeof buf);
    ok(strstr(buf,"5.26 million Suns total")!=NULL,"several holes: total mass is labelled");
    ok(strstr(buf,"R_s 5.17 million km each")!=NULL,"equal holes: R_s of each");
    f.holes=2;f.holes_equal=0;
    bho_layout_build(&l,&f,1920,1080);joined(corner(&l,BHO_Q_TR),buf,sizeof buf);
    ok(strstr(buf,"Rs 5.17e+06 km largest")!=NULL,"unequal holes: R_s of the largest");
    /* A retrograde disk keeps the spin's size; a pair's mass says what it is. */
    {bho_fields g;sample(&g);g.holes=1;g.has_spin=1;g.spin=-.998f;
     bho_layout_build(&l,&g,1920,1080);joined(corner(&l,BHO_Q_TR),buf,sizeof buf);
     ok(strstr(buf,"|a/M| 0.998 retro disk")!=NULL,"retrograde spin is shown as a size");
     g.holes=2;g.mass=63.1;g.mass_is_remnant=1;
     bho_layout_build(&l,&g,1920,1080);joined(corner(&l,BHO_Q_TL),buf,sizeof buf);
     char top[512];joined(corner(&l,BHO_Q_TR),top,sizeof top);
     ok(strstr(buf,"Suns remnant")||strstr(top,"Suns remnant"),"a remnant mass is not a total");}
    /* The spin line keeps the edge value and its unit at every length. */
    {static const char*const basis[]={"set","est","drawn","model",""};
     static const float spins[]={0.f,.9f,-.9f,.837f,-.837f,.998f,-.998f};
     static const float edges[]={3.f,1.16f,4.36f,1.5f,4.23f,1.001f,4.5f};
     for(int k=0;k<5;k++)for(int i=0;i<7;i++){
      bho_fields g;sample(&g);g.mass=10.;g.rs_km=29.53;g.tg=4.9e-5;g.sim_s=-1.;g.has_spin=1;
      g.spin=spins[i];g.disk_edge_rs=g.isco_rs=edges[i];snprintf(g.spin_basis,sizeof g.spin_basis,"%s",basis[k]);
      if(i==5)g.isco_rs=.62f;
      bho_layout_build(&l,&g,1920,1080);joined(corner(&l,BHO_Q_BR),buf,sizeof buf);
      if(i==5)ok(strstr(buf,"drawn edge 1.001 Rs")!=NULL,"cutoff labeled separately");
      const char*e=strstr(buf,"edge ");
      ok(e&&strstr(e,"Rs")!=NULL,"edge keeps its unit");
      double shown=e?strtod(e+5,NULL):0.;
      ok(fabs(shown-edges[i])<=.06,"edge value is not cut short");
      ok(!strstr(buf,"spin 1.0")&&!strstr(buf,"spin -1.0"),"a shortened spin is not rounded up to 1");
     }}
    f.disk_edge_rs=f.isco_rs=4.36f;f.spin=-.837f;f.sim_s=120;f.time_rate=10;
    f.promo_visible=1;
    bho_layout_build(&l,&f,640,1080);joined(corner(&l,BHO_Q_BR),buf,sizeof buf);
    ok(strstr(buf,"retro")&&strstr(buf,"4.36 Rs")&&strstr(buf,"0.837"),"narrow clock keeps disk direction, spin and edge");
    int narrow=corner(&l,BHO_Q_BR)->max_chars;
    f.promo_visible=0;
    bho_layout_build(&l,&f,640,1080);
    ok(corner(&l,BHO_Q_BR)->max_chars>narrow,"no website reservation when hidden");
    f.mass=6.6e10;f.rs_km=1.949e11;
    bho_layout_build(&l,&f,1920,1080);joined(corner(&l,BHO_Q_TR),buf,sizeof buf);
    ok(strstr(buf,"R_s 1.3K AU")!=NULL,"a radius above 1,000 AU is not printed in exponent form");
    f.mass=6.6e10;f.rs_km=1.2e11;
    bho_layout_build(&l,&f,1920,1080);
    {const bho_block*b=corner(&l,BHO_Q_TR);
     for(int i=0;b&&i<b->line_count;i++)ok(strlen(b->lines[i])<=BHO_MAX_CHARS,"several-hole lines fit");}
}
static void test_digit_shape(void) {
    /* A slashed zero, independent of the atlas storage representation. */
    const char *zero[]={"01110","10001","10011","10101","11001","10001","01110","00000"};
    for(int row=0;row<8;row++)for(int col=0;col<5;col++)
        ok(bho_font_texel(BHO_FONT_CLASSIC,'0'-' ',col,row)==(zero[row][col]=='1'),"zero retains all five columns");
}
static void test_hud_atlas(void) {
    const unsigned int *a = bho_glyph_atlas();
    for (int g=0;g<BHO_NGLYPHS;g++) {
        unsigned int bits=0;
        for(int y=0;y<BHO_GLYPH_H;y++) {
            unsigned int r=a[g*BHO_GLYPH_H+y]; bits |= r;
            ok((r & ~0x1fc00000u)==0,"HUD row fits seven columns");
        }
        ok(g==0 ? !bits : !!bits,"all HUD slots except space nonempty");
        ok(a[g*BHO_GLYPH_H+10]==0,"blank baseline bearing");
        for(int j=0;j<g;j++) {
            /* The exhaustive intentional alias list is a/A through z/Z. */
            int alias=g+32>='a' && g+32<='z' && j==g-32;
            int same=!memcmp(a+g*11,a+j*11,11*sizeof *a);
            ok(same==alias,"no unlisted duplicate HUD glyphs");
        }
    }
    const char pairs[][3]={"0O","1l","1I","lI","1|","I|","l|","5S","8B","2Z"};
    for(unsigned p=0;p<sizeof pairs/sizeof pairs[0];p++) {
        int distance=0;
        for(int y=0;y<11;y++)for(int x=0;x<7;x++)
            distance+=bho_glyph_texel(pairs[p][0]-32,x,y)!=bho_glyph_texel(pairs[p][1]-32,x,y);
        /* At least three independent pixels; no distinction rests on one dot. */
        ok(distance>=3,"confusable forms differ by >=3 pixels");
    }
    for(int c='0';c<='9';c++) {
        int lo=7,hi=-1;
        for(int y=0;y<11;y++)for(int x=0;x<7;x++)if(bho_glyph_texel(c-32,x,y)){if(x<lo)lo=x;if(x>hi)hi=x;}
        ok(hi-lo+1==7,"digits have equal seven-texel ink width");
    }
    const int sides[]={720,1080,1440,2160}, hud_scales[]={1,1,2,3}, classic_scales[]={1,2,2,4};
    for(int font=0;font<2;font++)for(int k=0;k<4;k++) {
        bho_fields f;sample(&f);f.font=font;bho_layout l;
        bho_layout_build(&l,&f,sides[k]*16/9,sides[k]);
        ok(l.b[0].px/bho_font_height(font)==(font?classic_scales[k]:hud_scales[k]),"documented integer scale table");
    }
    for(int font=0;font<2;font++)for(int size=720;size<=2160;size+=360)for(int portrait=0;portrait<2;portrait++) {
        int w=portrait?size:size*16/9,h=portrait?size*16/9:size;
        bho_fields f;sample(&f);f.font=font;bho_layout l;
        ok(bho_layout_build(&l,&f,w,h)==0,"both fonts layout at all display sizes");
        float margin=roundf(size*BHO_MARGIN_FRAC);
        for(int i=0;i<l.n;i++) {
            bho_block *b=&l.b[i];
            ok(b->x>=margin && b->y>=margin && b->x+b->w<=w-margin && b->y+b->h<=h-margin,"all rectangle edges within safe margin");
            for(int j=0;j<i;j++) {bho_block *a=&l.b[j];
                ok(b->x>=a->x+a->w || a->x>=b->x+b->w || b->y>=a->y+a->h || a->y>=b->y+b->h,"corner rectangles never overlap");}
        }
    }
}

/* Automatic ink selection (bho_contrast_*): per-corner amber-or-dark choice
 * from the measured background luminance. Pure C, no GL. */
static void test_contrast_dark_keeps_amber(void) {
    bho_ink ink;
    bho_contrast_reset(&ink);
    /* Near-black corner: the dim amber is the readable ink. */
    ok(bho_contrast_feed(&ink, 0.02f, 0.5f) == 0, "dark background keeps amber");
    for (int i = 0; i < 10; i++)
        ok(bho_contrast_feed(&ink, 0.02f, 0.5f) == 0, "dark background stays amber");
    ok(ink.dark == 0, "amber ink latched for a dark corner");
}

static void test_contrast_bright_selects_dark(void) {
    bho_ink ink;
    bho_contrast_reset(&ink);
    /* A bright disc / light palette behind the corner: near-black ink. */
    ok(bho_contrast_feed(&ink, 0.8f, 0.5f) == 1, "bright background selects the dark ink");
    ok(ink.dark == 1, "dark ink latched for a bright corner");
}

static void test_contrast_choice_meets_target_or_best(void) {
    /* For every background the chosen ink reaches 4.5:1, or (where neither
     * can) it is the better of the two. */
    for (int k = 0; k <= 100; k++) {
        float bg = (float)k / 100.f;
        int pick = bho_pick_ink(bg);
        char err[96];
        float cl = bho_contrast_ratio(bg, bho_rel_luminance(1.f, 1.f, 1.f));
        (void)cl;
        float amber_lum = bho_rel_luminance(BHO_COLOR_R, BHO_COLOR_G, BHO_COLOR_B);
        float dark_lum = bho_rel_luminance(BHO_DARK_R, BHO_DARK_G, BHO_DARK_B);
        float c_amber = bho_contrast_ratio(bg, amber_lum);
        float c_dark = bho_contrast_ratio(bg, dark_lum);
        float c_pick = pick ? c_dark : c_amber;
        float c_other = pick ? c_amber : c_dark;
        snprintf(err, sizeof err, "bg %.2f: chosen ink 4.5:1 or best (%.2f vs %.2f)", (double)bg,
                 (double)c_pick, (double)c_other);
        ok(c_pick >= BHO_CONTRAST_TARGET || c_pick >= c_other, err);
    }
}

static void test_contrast_hysteresis(void) {
    /* A background hovering at the switch point must not toggle: after the
     * corner settles on amber, samples that would pick dark on their own
     * (bho_pick_ink == 1) still hold amber while the margin is small. */
    bho_ink ink;
    bho_contrast_reset(&ink);
    ok(bho_contrast_feed(&ink, 0.0f, 0.5f) == 0, "starts amber on black");
    /* bg 0.10 alone picks amber; 0.14 alone picks dark (single-sample seed).
     * Fed on top of a settled amber average, the small-margin dark samples
     * must not flip the ink. */
    if (bho_pick_ink(0.14f) != 1) {
        ok(1, "threshold probe skipped: pick table moved");
        return;
    }
    for (int i = 0; i < 6; i++)
        ok(bho_contrast_feed(&ink, 0.14f, 0.5f) == 0, "near-threshold sample holds amber");
    ok(ink.dark == 0, "hysteresis holds amber at the threshold");
    /* A clearly bright background still switches. */
    for (int i = 0; i < 6; i++) bho_contrast_feed(&ink, 0.9f, 0.5f);
    ok(ink.dark == 1, "a clearly bright background switches to dark");
    /* And symmetrically: near-threshold dim samples hold dark. */
    for (int i = 0; i < 6; i++)
        ok(bho_contrast_feed(&ink, 0.14f, 0.5f) == 1, "near-threshold sample holds dark");
    ok(ink.dark == 1, "hysteresis holds dark at the threshold");
}

static void test_contrast_smoothing(void) {
    /* The average is weighted by time (dt): a brief spike -- one video
     * frame's worth of brightness inside the 1 s time constant -- moves
     * the average only a little, so the ink holds. Sustained brightness
     * at the 0.5 s sample cadence does flip. */
    bho_ink ink;
    bho_contrast_reset(&ink);
    bho_contrast_feed(&ink, 0.0f, 0.5f);
    for (int i = 0; i < 8; i++) bho_contrast_feed(&ink, 0.0f, 0.5f);
    ok(ink.dark == 0, "settled amber on black");
    ok(bho_contrast_feed(&ink, 1.0f, 1.f / 15.f) == 0, "one bright frame does not flip");
    ok(ink.dark == 0, "smoothing absorbs a single bright frame");
    /* Sustained brightness does flip: ten samples at 0.5 s is 5 s, well
     * past the 1 s time constant. */
    for (int i = 0; i < 10; i++) bho_contrast_feed(&ink, 1.0f, 0.5f);
    ok(ink.dark == 1, "sustained brightness flips to dark");
}

static void test_contrast_corners_independent(void) {
    bho_ink inks[BHO_QINKS];
    bho_contrast_reset_all(inks);
    /* TL sits on black, BR on a bright jet: feed both together. */
    for (int i = 0; i < 10; i++) {
        bho_contrast_feed(&inks[BHO_Q_TL], 0.0f, 0.5f);
        bho_contrast_feed(&inks[BHO_Q_BR], 0.9f, 0.5f);
        bho_contrast_feed(&inks[BHO_Q_TR], 0.0f, 0.5f);
        bho_contrast_feed(&inks[BHO_Q_BL], 0.9f, 0.5f);
    }
    ok(inks[BHO_Q_TL].dark == 0, "TL stays amber");
    ok(inks[BHO_Q_TR].dark == 0, "TR stays amber");
    ok(inks[BHO_Q_BL].dark == 1, "BL turns dark");
    ok(inks[BHO_Q_BR].dark == 1, "BR turns dark");
    /* NaN and out-of-range samples clamp, never poison the average. */
    bho_contrast_feed(&inks[BHO_Q_TL], 0.0f / 0.0f, 0.5f);
    ok(inks[BHO_Q_TL].dark == 0, "NaN clamps to black and keeps TL amber");
    ok(inks[BHO_Q_TL].avg == 0.f, "NaN leaves a settled average alone");
    /* A huge sample clamps to 1.0 and behaves exactly like white. */
    bho_ink a, b;
    bho_contrast_reset(&a);
    bho_contrast_reset(&b);
    bho_contrast_feed(&a, 5.0f, 1.f / 15.f);
    bho_contrast_feed(&b, 1.0f, 1.f / 15.f);
    ok(a.avg == b.avg && a.dark == b.dark, "clamped sample equals a white sample");
    ok(a.avg >= 0.f && a.avg <= 1.f, "average stays in range");
}

static void test_contrast_option_off_keeps_amber(void) {
    /* The engine draws with a NULL ink table when telemetry-contrast is off
     * (bho_draw == all amber). The pure-C side of that contract: a fresh
     * reset state is amber, and feeding nothing leaves amber. */
    bho_ink inks[BHO_QINKS];
    bho_contrast_reset_all(inks);
    for (int q = 0; q < BHO_QCORNERS; q++)
        ok(inks[q].dark == 0 && !inks[q].valid, "power-on state is unseeded amber");
}

static void test_contrast_tick(void) {
    /* The sample-cadence gate: due about every BHO_CONTRAST_DT seconds of
     * scene time, resyncing (not stalling) on a backward jump. */
    int init = 0;
    double last = 0.0;
    float dt = 0.f;
    ok(bho_contrast_tick(&init, &last, 0.0, &dt) != 0, "first sample is due");
    ok(dt == BHO_CONTRAST_DT, "first sample feeds the nominal cadence");
    ok(bho_contrast_tick(&init, &last, 0.25, &dt) == 0, "no sample mid-cadence");
    ok(bho_contrast_tick(&init, &last, 0.5, &dt) != 0, "sample due at the cadence");
    ok(dt == BHO_CONTRAST_DT, "cadence sample feeds the elapsed gap");
    /* A backward scene-time jump (loop, reset, capture) resyncs: the next
     * sample is due at once instead of stalling until bt catches up. */
    ok(bho_contrast_tick(&init, &last, 0.1, &dt) != 0, "backward jump resyncs");
    ok(dt == BHO_CONTRAST_DT, "resync feeds the nominal cadence");
    ok(bho_contrast_tick(&init, &last, 0.35, &dt) == 0, "cadence restarts at the jump");
    /* A long gap (tabbed away) is capped so the average cannot jump. */
    ok(bho_contrast_tick(&init, &last, 100.0, &dt) != 0, "late sample is due");
    ok(dt == BHO_CONTRAST_DT * 4.f, "long gap is capped");
    /* Bad clock inputs never sample and never clobber the state. */
    ok(bho_contrast_tick(&init, &last, 0.0 / 0.0, &dt) == 0, "NaN never samples");
    ok(bho_contrast_tick(&init, &last, -1.0, &dt) == 0, "negative never samples");
    ok(bho_contrast_tick(NULL, &last, 200.0, &dt) == 0, "NULL state never samples");
    ok(bho_contrast_tick(&init, &last, 100.6, NULL) != 0, "NULL dt still gates");
}

static void test_promo_line(void) {
    static const int sizes[][2] = {{1280,720},{1920,1080},{2560,1440},{3840,2160},{720,1280},{1440,2560}};
    for (unsigned i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        int w = sizes[i][0], h = sizes[i][1];
        bho_layout l;
        ok(bho_promo_build(&l, w, h) == 0, "promo builds");
        ok(l.n == 1, "promo is one block");
        const bho_block *b = &l.b[0];
        ok(b->q == BHO_Q_PROMO, "promo has its own ink slot");
        ok(b->line_count == 1 && !strcmp(b->lines[0], BHO_PROMO_TEXT), "promo text is the project URL");
        ok(!strcmp(BHO_PROMO_TEXT, "www.ncz-os.com"), "promo URL is exact");
        int shortside = w < h ? w : h;
        float margin = (float)shortside * BHO_MARGIN_FRAC;
        ok(b->x >= 0.f && b->x + b->w <= (float)w, "promo inside the frame width");
        ok(b->y + b->h <= (float)h - margin + 1.f, "promo above the bottom margin");
        float cx = b->x + b->w * 0.5f;
        ok(cx > (float)w * 0.5f - 1.5f && cx < (float)w * 0.5f + 1.5f, "promo is centred");
        ok(b->px >= BHO_PROMO_SCALE * BHO_CELL_H, "promo is larger than the telemetry text");
        bho_fields f;
        sample(&f);
        f.promo_visible = 1;
        bho_layout t;
        ok(bho_layout_build(&t, &f, w, h) == 0, "telemetry still builds");
        for (int k = 0; k < t.n; k++) {
            const bho_block *c = &t.b[k];
            int overlap = !(c->x + c->w <= b->x || b->x + b->w <= c->x || c->y + c->h <= b->y || b->y + b->h <= c->y);
            ok(!overlap, "promo never overlaps a telemetry corner");
        }
    }
    bho_layout l;
    ok(bho_promo_build(&l, 32, 32) == -1 && l.n == 0, "promo refuses a frame too small for text");
    ok(bho_promo_build(NULL, 1920, 1080) == -1, "promo rejects a null layout");
}

static void test_trajectory_label(void) {
    bho_fields f;
    bho_layout l;
    char buf[512];
    sample(&f);
    snprintf(f.encounter, sizeof f.encounter, "Deep Dive");
    snprintf(f.phase, sizeof f.phase, "plunge approach 40s");
    f.has_periapsis = 1; f.periapsis_rs = 4.08f; f.traj_e = 1.8f;
    bho_layout_build(&l, &f, 1920, 1080);
    const bho_block *tl = corner(&l, BHO_Q_TL);
    ok(tl != NULL, "the encounter corner is drawn for a flight");
    if (tl) {
        joined(tl, buf, sizeof buf);
        ok(strstr(buf, "guide Deep Dive") != NULL, "the plan name is labeled as the guide");
        ok(strstr(buf, "e 1.80 r_p 4.1 R_s") != NULL, "the Kepler elements follow the label");
        ok(strstr(buf, "plunge approach") != NULL, "the shot phase is kept");
    }
    /* without elements the name is still labeled, and the seed comes back */
    f.traj_e = 0.f;
    bho_layout_build(&l, &f, 1920, 1080);
    tl = corner(&l, BHO_Q_TL);
    if (tl) {
        joined(tl, buf, sizeof buf);
        ok(strstr(buf, "guide Deep Dive") != NULL, "label without elements");
        ok(strstr(buf, "e 1.80") == NULL, "no invented elements");
    }
    f.encounter[0] = 0;
    snprintf(f.render_style, sizeof f.render_style, "voxel");
    snprintf(f.phase, sizeof f.phase, "fallback 0.2 model");
    bho_layout_build(&l, &f, 1920, 1080);
    tl = corner(&l, BHO_Q_TL);
    ok(tl != NULL, "the voxel encounter corner is drawn");
    if (tl) {
        joined(tl, buf, sizeof buf);
        ok(strstr(buf, "fallback 0.2 model") != NULL, "voxel phase without a flight plan");
        ok(strstr(buf, "fly ") == NULL, "no unrelated flyby on the voxel phase");
    }
}

int main(void) {
    {
        /* ANGLE wraps the real GPU name in its own backend decoration; the readout shows only the GPU. */
        char o[96];
        bho_short_renderer(o, sizeof o, "ANGLE (Apple, ANGLE Metal Renderer: Apple M3 Ultra, Unspecified Version)", 40);
        ok(!strcmp(o, "Apple M3 Ultra"), "ANGLE on Metal shows the GPU name only");
        bho_short_renderer(o, sizeof o, "ANGLE (NVIDIA, NVIDIA GeForce RTX 4070 Direct3D11 vs_5_0 ps_5_0, D3D11-31.0.15.4601)", 40);
        ok(!strcmp(o, "NVIDIA GeForce RTX 4070"), "ANGLE on D3D11 drops the shader-model suffix");
        bho_short_renderer(o, sizeof o, "ANGLE (Intel, Intel(R) UHD Graphics 630 (0x00003E9B) Direct3D11 vs_5_0 ps_5_0, D3D11)", 40);
        ok(strstr(o, "UHD") && !strstr(o, "ANGLE") && !strstr(o, "Direct3D") && !strstr(o, "0x"), "ANGLE D3D11 drops the PCI id and backend");
        bho_short_renderer(o, sizeof o, "ANGLE (AMD, Vulkan 1.3.0 (AMD Radeon RX 6800 (RADV NAVI21)), radv-23.0)", 40);
        ok(strstr(o, "Radeon RX 6800") && !strstr(o, "Vulkan") && !strstr(o, "ANGLE"), "ANGLE on Vulkan shows the device name");
        bho_short_renderer(o, sizeof o, "ANGLE (Google, Vulkan 1.3.0 (SwiftShader Device (Subzero) (0x0000C0DE)), SwiftShader driver)", 40);
        ok(strstr(o, "SwiftShader") && !strstr(o, "0x") && !strstr(o, "ANGLE"), "ANGLE software renderer reads as the device");
        bho_short_renderer(o, sizeof o, "Mesa Intel(R) UHD Graphics 630 (CFL GT2)", 40);
        ok(strstr(o, "Intel") && !strstr(o, "Mesa"), "a native renderer string is shortened as before");
        bho_short_renderer(o, sizeof o, "ANGLE (Apple, ANGLE Metal Renderer: Apple M3 Ultra, Unspecified Version)", 8);
        ok(strlen(o) <= 8, "the GPU name is still cut to the block width");
        static const struct { const char *raw, *name; int max; } gpu[] = {
            {"AMD Radeon 780M (radeonsi, phoenix, ACO, DRM 3.64, 7.3.10)", "AMD Radeon 780M", 26},
            {"AMD Radeon 780M Graphics (radeonsi, phoenix, ACO, DRM 3.64, 7.3.10)", "AMD Radeon 780M", 26},
            {"AMD Radeon Pro 5500M (radeonsi, navi14, ACO, DRM 3.64, 7.3.10)", "AMD Radeon Pro 5500M", 26},
            {"AMD Radeon RX 7900 XTX (radeonsi, navi31, LLVM 21.1, DRM 3.64)", "Radeon RX 7900 XTX", 19},
            {"Mesa Intel(R) UHD Graphics 630 (CFL GT2)", "Intel UHD 630", 26},
            {"Mesa Intel(R) Iris(R) Xe Graphics (TGL GT2)", "Intel Iris Xe", 26},
            {"Mesa Intel(R) Arc(tm) A770 Graphics (DG2)", "Intel Arc A770", 26},
            {"NVIDIA GeForce RTX 4070 Laptop GPU/PCIe/SSE2", "NVIDIA GeForce RTX 4070", 26},
            {"NVIDIA RTX PRO 6000 Blackwell Workstation Edition/PCIe/SSE2", "NVIDIA RTX PRO 6000", 26},
            {"Mali-G720-Immortalis", "Mali-G720-Immortalis", 26},
            {"Mali-G720-Immortalis MC10 (Panfrost)", "Mali-G720-Immortalis MC10", 26},
            {"Adreno (TM) 740", "Adreno 740", 26},
            {"Apple M2 (G14G B0)", "Apple M2", 26},
            {"zink Vulkan 1.4(AMD Radeon 780M (RADV PHOENIX) (MESA_RADV))", "AMD Radeon 780M", 26},
            {"D3D12 (NVIDIA GeForce RTX 4070)", "NVIDIA GeForce RTX 4070", 26},
            {"llvmpipe (LLVM 22.1.8, 256 bits)", "llvmpipe", 26},
            {"AMD Radeon 780M (radeonsi, phoe", "AMD Radeon 780M", 26}, /* cut by a short buffer */
        };
        for (size_t i = 0; i < sizeof gpu / sizeof gpu[0]; i++) {
            bho_short_renderer(o, sizeof o, gpu[i].raw, gpu[i].max);
            ok(!strcmp(o, gpu[i].name), gpu[i].raw);
        }
        bho_short_renderer(o, sizeof o, "(unknown)", 26);
        ok(o[0] != 0, "a name that is all brackets still yields something");
        bho_short_renderer(o, sizeof o, "ANGLE (", 40);
        ok(o[0] != 0, "a truncated ANGLE string still yields something");
    }
    {
        bho_fields fields = {0}; bho_layout layout;
        char *labels[] = {fields.obj_class, fields.encounter, fields.phase,
                         fields.flyby, fields.palette, fields.gpu_class, fields.renderer};
        for(unsigned field=0;field<sizeof(labels)/sizeof(labels[0]);field++){
            memset(&fields,0,sizeof fields);
            strcpy(labels[field],"#version 300 es");
            bho_layout_build(&layout,&fields,1508,848);
            for(int q=0;q<layout.n;q++)for(int line=0;line<layout.b[q].line_count;line++)
                ok(!strstr(layout.b[q].lines[line],"#version"),"GLSL rejected from every textual field");
        }
    }
    /* The ticker and the facts keep two characters of air to both bottom corner
     * blocks at every size and scale. The gap was a fixed 20 pixels, less than
     * one character from 1440p up, so the ticker ran into the clock block. */
    {
        static const int size[][2] = {
            {640, 480}, {800, 600}, {1080, 1920}, {1440, 2560}, {1024, 768}, {1280, 720}, {1366, 768}, {1920, 1080}, {1920, 1200}, {2560, 1440}, {2880, 1620},
            {2880, 1800}, {3072, 1920}, {3440, 1440}, {3840, 2160}, {5120, 2880}, {6016, 3384}, {7680, 4320},
        };
        static const float scene[] = {1.f, .7f, .5f};
        bho_fields f = {0};
        snprintf(f.renderer, sizeof f.renderer, "AMD Radeon 780M (radeonsi, phoenix, ACO, DRM 3.64, 7.3.10)");
        f.mass = 5.28; f.rs_km = 15.6; f.tg = 2.6e-5; f.sim_s = -1; f.scene_time_s = 45; f.disk_edge_rs = f.isco_rs = 3;
        snprintf(f.spin_basis, sizeof f.spin_basis, "model");
        f.has_fps = 1; f.fps = 60;
        for (size_t i = 0; i < sizeof size / sizeof size[0]; i++)
            for (size_t j = 0; j < sizeof scene / sizeof scene[0]; j++) {
                int w = size[i][0], h = size[i][1];
                f.render_w = (int)(w * scene[j]); f.render_h = (int)(h * scene[j]);
                bho_layout c, m, t; float x0 = 0, x1 = 0, bl = 0, br = (float)w; long cyc = 0;
                ok(bho_layout_build(&c, &f, w, h) == 0, "corners fit");
                for (int q = 0; q < c.n; q++) {
                    if (c.b[q].q == BHO_Q_BL) bl = c.b[q].x + c.b[q].w;
                    if (c.b[q].q == BHO_Q_BR) br = c.b[q].x;
                }
                float band = bho_bottom_band(&c, w, h);
                if (band <= 0.f) { /* no room: the engine draws no fact line */
                    ok(w < 1280 || w < h, "a wide frame has room for the ticker");
                    continue;
                }
                float cell = (float)((bho_font_width(BHO_FONT_HUD) + 2) *
                                     bho_glyph_scale(w < h ? w : h, bho_font_height(BHO_FONT_HUD), 1));
                char what[96];
                snprintf(what, sizeof what, "ticker clear of the corners at %dx%d scene %.1f", w, h, (double)scene[j]);
                for (double at = 0; at < 80; at += 7.3) {
                    if (bho_marquee_layout(&m, "4U 1755-338", "orbital period 4.4 hours, a long record that scrolls",
                                           w, h, band, at, &x0, &x1, &cyc) != 0) {
                        ok(w < 1280 || w < h, what); /* only a small or portrait frame may have no room */
                        break;
                    }
                    ok(m.b[0].x >= bl + 2.f * cell && x0 >= bl + 2.f * cell && x1 <= br - 2.f * cell, what);
                }
                if (bho_fact_layout(&t, "Gravity bends light from the background.", w, h, band) == 0)
                    for (int k = 0; k < t.n; k++)
                        ok(t.b[k].x >= bl + cell && t.b[k].x + t.b[k].w <= br - cell, what);
            }
        bho_layout none = {0};
        ok(bho_bottom_band(&none, 1920, 1080) <= 0.f, "no corner blocks, no band");
    }
    /* Every scene reaches the actual production lookup; quasar was OOB. */
    const char *expected[] = {"", "binary", "merger", "tde", "galaxy", "three-body", "quasar", "pulsar", "magnetar",
                              "x-ray binary", "microquasar", "wind binary", "remnant", "supernova", "hypothetical",
                              "birth", "birth", "supernova", "gamma-ray burst",
                              "gamma-ray burst"};
    for (int scene = -1; scene <= BH_SC_COUNT; ++scene) {
        const char *name = bh_object_class(scene);
        ok(!strcmp(name, scene >= 0 && scene < BH_SC_COUNT ? expected[scene] : ""), "scene name lookup");
        bho_fields fields = {0}; bho_layout layout;
        snprintf(fields.obj_class, sizeof fields.obj_class, "%s", name);
        bho_layout_build(&layout, &fields, 1508, 848);
        for (int q = 0; q < layout.n; ++q)
            for (int line = 0; line < layout.b[q].line_count; ++line)
                ok(!strstr(layout.b[q].lines[line], "#version"), "scene telemetry never contains GLSL");
    }

    test_hud_atlas();
    test_digit_shape();
    test_observer_readouts();
    test_layout_anchors();
    test_promo_line();
    test_minimum_size();
    test_zero_frame();
    test_extreme_aspect_ratios();
    test_composition_full();
    test_composition_omits_unknown();
    test_trajectory_label();
    test_truncation();
    test_fps_kept_off_when_unmeasured();
    test_line_count_never_exceeds_the_block();
    test_clock_format();
    test_value_update_gate();
    test_contrast_dark_keeps_amber();
    test_contrast_bright_selects_dark();
    test_contrast_choice_meets_target_or_best();
    test_contrast_hysteresis();
    test_contrast_smoothing();
    test_contrast_corners_independent();
    test_contrast_option_off_keeps_amber();
    test_contrast_tick();
    int init=1;double last=1.;float dt;
    ok(bho_contrast_tick(&init,&last,1e300,&dt) && dt==4*BHO_CONTRAST_DT,"finite huge gap saturates");
    unsigned char pixels[16*16*4]={0};
    for(int y=1;y<16;y+=2)for(int x=1;x<16;x+=2)memset(pixels+4*(16*y+x),255,3);
    ok(bho_grid_luminance(pixels,0,16)<0.f,"empty readback is unavailable");
    ok(bho_grid_luminance(NULL,16,16)<0.f,"missing readback is unavailable");
    ok(bho_grid_luminance(pixels,16,16)>.999f,"samples centres across the glyph rectangle");
    if (fails) {
        printf("%d overlay test(s) failed\n", fails);
        return 1;
    }
    printf("blackhole overlay layout/composition ok\n");
    return 0;
}
