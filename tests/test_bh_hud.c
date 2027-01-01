/* SPDX-License-Identifier: Apache-2.0 */
/* Readout styles: formulas, clocks, readout selection and layout. No GL. */
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "bh_hud.h"

#define NEAR(a, b, tol) assert(fabs((double)(a) - (double)(b)) <= (tol))
static const double GM_SUN = 1.32712440018e20;
static double rs_m(double suns) { return 2. * GM_SUN * suns / (BHH_C * BHH_C); }

static void formulas(void)
{
    /* values from the design's PHYSICS.md tables */
    NEAR(bhh_lapse(6), .9129, 5e-5);
    NEAR(bhh_lapse(3.4), .8402, 5e-5);
    NEAR(600. * bhh_lapse(6), 547.7, .05);
    NEAR(600. * bhh_rate(bhh_lapse(6), .07), 546.4, .05);
    NEAR(600. * bhh_rate(bhh_lapse(3.4), .07), 502.9, .05);
    NEAR(bhh_redshift(bhh_lapse(4.2)), .146, 5e-4);
    NEAR(bhh_redshift(bhh_lapse(1.1)), 2.317, 5e-4);
    NEAR(bhh_v_circ(3), .5, 1e-12);
    NEAR(bhh_v_circ(1.5), 1., 1e-12);
    NEAR(bhh_rate_orbit(3), .707, 5e-4);
    NEAR(bhh_rate_orbit(1.5), 0., 1e-12);
    NEAR(2. * bhh_shadow_half(3) * 180. / BHH_PI, 90., .05);
    NEAR(2. * bhh_shadow_half(1.5) * 180. / BHH_PI, 180., .05);
    NEAR(2. * bhh_shadow_half(1.1) * 180. / BHH_PI, 269.2, .05);
    NEAR(bhh_sky(bhh_shadow_half(6)), .041, 5e-4);
    /* 10 suns and M87* at 3.4 r_s */
    NEAR(bhh_tide_g(3.4, rs_m(10)), 5.3e5, 5e3);
    NEAR(bhh_tide_g(3.4, rs_m(6.5e9)), 1.3e-12, 5e-14);
    NEAR(bhh_thrust_g(3.4, rs_m(6.5e9)), 24.6, .05);
    NEAR(bhh_thrust_g(3.4, rs_m(10)), 1.6e10, 2e8);
    NEAR(bhh_period(6, rs_m(4.3e6) / BHH_C), 92.2 * 60, 10);
    NEAR(bhh_light_delay(3, 6, rs_m(10) / BHH_C), 386e-6, 2e-6);
    double rate, v;
    assert(!bhh_kerr_orbit(6, .9, &rate, &v));
    NEAR(rate, .8718, 5e-5);
    NEAR(v, .297, 5e-4);
    assert(!bhh_kerr_orbit(3.4, .9, &rate, &v));
    NEAR(rate, .7734, 5e-5);
    NEAR(v, .393, 5e-4);
    /* spin 0 is Schwarzschild */
    assert(!bhh_kerr_orbit(6, 0, &rate, &v));
    NEAR(rate, bhh_rate_orbit(6), 1e-9);
    NEAR(v, bhh_v_circ(6), 1e-9);
}

static void limits(void)
{
    /* at and inside the horizon: nothing, never 0 or NaN */
    const double in[] = {1., .999, .5, 0., -1., NAN};
    for (unsigned i = 0; i < sizeof in / sizeof *in; i++) {
        double r = in[i];
        assert(bhh_lapse(r) == -1.);
        assert(bhh_rate(bhh_lapse(r), .1) == -1.);
        assert(bhh_redshift(bhh_lapse(r)) == -1.);
        assert(bhh_shadow_half(r) == -1.);
        assert(bhh_thrust_g(r, rs_m(10)) == -1.);
        assert(bhh_light_delay(3, r, 1) == -1.);
    }
    assert(bhh_v_circ(1.49) == -1.);
    assert(bhh_rate_orbit(1.49) == -1.);
    assert(bhh_period(1.49, 1) == -1.);
    assert(bhh_light_delay(1., 6, 1) == -1.);
    assert(isfinite(bhh_rate(bhh_lapse(1.0001), 1.5)) && bhh_rate(bhh_lapse(1.0001), 1.5) > 0.);
    double rate, v;
    assert(bhh_kerr_orbit(.5, .9, &rate, &v) == -1);
    assert(!bhh_kerr_orbit(6, -.1, &rate, &v));
    assert(bhh_kerr_lapse(1.01, .9, 0.) > bhh_lapse(1.01));
    assert(fabs(bhh_kerr_lapse(3., 0., .5) - bhh_lapse(3.)) < 1e-12);
}

static void formats(void)
{
    char s[48];
    bhh_fmt_clock(s, sizeof s, 462); assert(!strcmp(s, "07:42.0"));
    bhh_fmt_clock(s, sizeof s, -1); assert(!strcmp(s, "00:00.0"));
    bhh_fmt_clock(s, sizeof s, 3723.45); assert(!strcmp(s, "1:02:03.4"));
    bhh_fmt_num(s, sizeof s, 9.7e4); assert(!strcmp(s, "9.7E4"));
    bhh_fmt_num(s, sizeof s, 1.3e-12); assert(!strcmp(s, "1.3E-12"));
    bhh_fmt_num(s, sizeof s, 0); assert(!strcmp(s, "0.000"));
    bhh_fmt_words(s, sizeof s, 6.5e9); assert(!strcmp(s, "6.5 BILLION"));
    bhh_fmt_words(s, sizeof s, 8.1e10); assert(!strcmp(s, "81.0 BILLION"));
    bhh_fmt_dur(s, sizeof s, 99e-6); assert(!strcmp(s, "99 US"));
    bhh_fmt_dur(s, sizeof s, 29.5 * 86400); assert(strstr(s, "DAYS"));
    assert(bhh_locale_units("en_US.UTF-8") == BHH_U_IMPERIAL);
    assert(bhh_locale_units("de_DE.UTF-8") == BHH_U_METRIC);
    assert(bhh_locale_units(NULL) == BHH_U_METRIC);
    /* every printable character has a glyph */
    for (int c = '!'; c < 127; c++) assert(*bhh_glyph(c));
    char line[256];
    const char *next = bhh_wrap_line("1234567890 km", line, 32.f, 9.f);
    assert(*line && *next && bhh_text_width(line, 9.f) <= 32.f && strlen(line) + strlen(next) == 13);
    static bhh_layout run;
    bhh_marquee_line(&run, -10.f, 0.f, ". A", 9.f, 10.f);
    float x = run.text[2].x;
    run.ntexts = run.n = 0;
    bhh_marquee_line(&run, 0.f, 0.f, " A", 9.f, 10.f);
    assert(run.text[1].x == x);
}

static void selection(void)
{
    assert(bhh_name(BHH_STYLE_NAMES, "orbit", 0) == BHH_ORBIT);
    assert(bhh_name(BHH_STYLE_NAMES, "minimal", 0) == BHH_MINIMAL);
    assert(bhh_name(BHH_STYLE_NAMES, "nope", BHH_ORBIT) == BHH_ORBIT);
    assert(bhh_list_mask("render") == BHH_B(RENDER));
    assert(bhh_list_mask("object,disk-clock") == (BHH_B(OBJECT) | BHH_B(DISKCLOCK)));
    assert(bhh_mask(BHH_MINIMAL, "", "") == (BHH_B(DISTANCE) | BHH_B(CLOCKS)));
    assert(bhh_mask(BHH_MINIMAL, "", "clocks") == BHH_B(DISTANCE));
    assert(bhh_mask(BHH_ORBIT, "tide,sky", "sky") == BHH_B(TIDE));
}

static void clocks(void)
{
    bhh_clock c = {0};
    bhh_clock_step(&c, 1, 10, .5, 0);
    assert(c.far_s == 0 && c.ship_s == 0);
    bhh_clock_step(&c, 1, 12, .5, 0);
    NEAR(c.far_s, 2, 1e-9); NEAR(c.ship_s, 1, 1e-9);
    bhh_clock_step(&c, 1, 14, -1, 0);   /* no camera: both stop */
    NEAR(c.far_s, 2, 1e-9);
    bhh_clock_step(&c, 1, 15, .5, 0);
    NEAR(c.far_s, 3, 1e-9);
    bhh_clock_step(&c, 1, 11, .5, 0);   /* time went back */
    NEAR(c.far_s, 3, 1e-9);
    bhh_clock_step(&c, 1, 1000, .5, 0); /* a long sleep counts as one step */
    NEAR(c.far_s, 3 + BHH_MAX_STEP, 1e-9);
    bhh_clock_step(&c, 2, 1001, .5, 0); /* new scene, seed or object */
    assert(c.far_s == 0 && c.ship_s == 0);
    bhh_clock_step(&c, 3, 0, .5, 100);
    NEAR(c.far_s, 100, 1e-9); NEAR(c.ship_s, 50, 1e-9);
}

static bho_fields sample(void)
{
    bho_fields f;
    memset(&f, 0, sizeof f);
    snprintf(f.obj_name, sizeof f.obj_name, "M87*");
    snprintf(f.mass_basis, sizeof f.mass_basis, "illustrative");
    snprintf(f.spin_basis, sizeof f.spin_basis, "drawn");
    f.mass = 6.5e9; f.rs_km = rs_m(6.5e9) / 1e3; f.has_disk = 1; f.disk_edge_rs = f.isco_rs = 3.f;
    f.has_spin = 1; f.spin = 0; f.traj_e = 1.2f; f.sim_s = 1e5;
    f.seed = 42; f.seed_set = 1; f.render_w = 1920; f.render_h = 1080; f.has_fps = 1; f.fps = 60;
    return f;
}
static bhh_cfg config(int style)
{
    bhh_cfg c = {0};
    c.style = style; c.mask = bhh_preset(style); c.units = BHH_U_METRIC;
    c.size = 1; c.opacity = .85f;
    return c;
}
static int said(const bhh_layout *l, const char *s)
{
    for (int i = 0; i < l->ntexts; i++)
        if (strstr(l->text[i].s, s)) return 1;
    return 0;
}

/* Everything inside the frame's margins, no two texts on each other. */
static void sane(const bhh_layout *l, int w, int h, const char *what)
{
    for (int i = 0; i < l->ntexts; i++) {
        const bhh_text *a = &l->text[i];
        if (!(a->x >= 0 && a->y >= 0 && a->x + a->w <= w && a->y + a->h <= h)) {
            fprintf(stderr, "%s %dx%d: off frame: %s (%.0f,%.0f %.0fx%.0f)\n", what, w, h, a->s, a->x, a->y, a->w, a->h);
            assert(0);
        }
        for (int j = i + 1; j < l->ntexts; j++) {
            const bhh_text *b = &l->text[j];
            if (a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h) {
                fprintf(stderr, "%s %dx%d: overlap: '%s' and '%s'\n", what, w, h, a->s, b->s);
                assert(0);
            }
        }
    }
}

/* With the website line on the picture, no readout, word or line, stands on it.
 * Every scene fills the same rows, so the fullest sheet stands for them all. */
static void marked(bhh_layout *l, const bhh_cfg *c, bhh_view *v, int w, int h, int mode)
{
    bho_layout mark;
    memset(&mark, 0, sizeof mark);
    if (bho_mark_place(&mark, w, h, 0.f, mode, 1)) return;
    v->reserve = bho_mark_reserve(w, h, 0.f, mode);
    bhh_build(l, c, v, w, h);
    const bho_block *m = &mark.b[0];
    float x1 = m->x + m->w, y1 = m->y + m->h;
    for (int i = 0; i < l->ntexts; i++) {
        const bhh_text *a = &l->text[i];
        if (a->x < x1 && m->x < a->x + a->w && a->y < y1 && m->y < a->y + a->h) {
            fprintf(stderr, "style %d pos %d %dx%d mode %d: %s on the website line\n",
                    c->style, c->position, w, h, mode, a->s);
            assert(0);
        }
    }
    for (int i = 0; i < l->n; i++) {
        const bhh_seg *s = &l->seg[i];
        assert(!(s->x0 > m->x && s->x0 < x1 && s->y0 > m->y && s->y0 < y1));
        assert(!(s->x1 > m->x && s->x1 < x1 && s->y1 > m->y && s->y1 < y1));
    }
}

/* The classic corners, upright, against the app's line. */
static void classic_marked(void)
{
    static const int size[][2] = {{2064, 2752}, {1179, 2556}, {750, 1334}, {786, 1704}};
    bho_fields f = sample();
    f.has_camera = 1; f.camera_rs = 12.f;
    int low = 0;
    for (unsigned s = 0; s < sizeof size / sizeof *size; s++)
        for (int mode = 1; mode <= 2; mode++) {
            int w = size[s][0], h = size[s][1];
            bho_layout mark, l;
            assert(!bho_mark_place(&mark, w, h, 0.f, mode, 1));
            bho_foot_reserve(bho_mark_reserve(w, h, 0.f, mode));
            assert(!bho_layout_build(&l, &f, w, h));
            bho_foot_reserve(0.f);
            const bho_block *m = &mark.b[0];
            for (int i = 0; i < l.n; i++) {
                const bho_block *b = &l.b[i];
                low += b->q == BHO_Q_BL || b->q == BHO_Q_BR;
                assert(!(b->x < m->x + m->w && m->x < b->x + b->w && b->y < m->y + m->h && m->y < b->y + b->h));
            }
        }
    assert(low > 0);
}

static void layouts(void)
{
    static bhh_layout l;
    static const int size[][2] = {{1920, 1080}, {3840, 2160}, {2560, 1080}, {1179, 2556}, {2556, 1179}, {1280, 720}, {1024, 1366}, {640, 360}};
    bho_fields f = sample();
    for (unsigned s = 0; s < sizeof size / sizeof *size; s++)
        for (int style = BHH_ORBIT; style <= BHH_MINIMAL; style++)
            for (int pos = BHH_P_AUTO; pos <= BHH_P_BOTTOM; pos++)
                for (int all = 0; all < 2; all++)
                    for (int big = 0; big < 2; big++) {
                        int w = size[s][0], h = size[s][1];
                        bhh_cfg c = config(style);
                        c.position = pos;
                        if (all) { c.mask = (1u << BHH_R_COUNT) - 1u; c.what_if = -1; }
                        if (big) c.size = 2;
                        bhh_view v = {0};
                        v.f = &f; v.camera = 1; v.r = 4.2; v.beta = .06; v.far_s = 3725; v.ship_s = 3300; v.t = 100;
                        for (int mode = 1; mode <= 2; mode++) marked(&l, &c, &v, w, h, mode);
                        /* a phone's insets: the top one far the larger */
                        bho_safe_edges(0.f, .16f * (w < h ? w : h), 0.f, .085f * (w < h ? w : h));
                        for (int mode = 1; mode <= 2; mode++) marked(&l, &c, &v, w, h, mode);
                        bho_safe_edges(0.f, 0.f, 0.f, 0.f);
                        v.reserve = 0;
                        bhh_build(&l, &c, &v, w, h);
                        char what[64];
                        snprintf(what, sizeof what, "style %d pos %d all %d big %d", style, pos, all, big);
                        assert(l.n > 0 && l.n < BHH_MAX_SEGS);
                        sane(&l, w, h, what);
                    }
}

/* A host's controls over most of the picture: the readouts move clear of them,
 * or are left out; never under. */
static void host_controls_are_not_crossed(void)
{
    static bhh_layout l;
    bho_fields f = sample();
    static const int size[][2] = {{1179, 2556}, {2556, 1179}, {1668, 2420}};
    int left_out = 0;
    for (unsigned s = 0; s < 3; s++)
        for (int style = BHH_ORBIT; style <= BHH_MINIMAL; style++)
            for (int part = 3; part <= 9; part++) {
                int w = size[s][0], h = size[s][1];
                float top = .1f * part * h;
                bhh_cfg c = config(style);
                bhh_view v = {0};
                v.f = &f; v.camera = 1; v.r = 4.2; v.beta = .06; v.far_s = 3725; v.ship_s = 3300; v.t = 100;
                bho_safe_edges(0.f, top, 0.f, 0.f);
                bho_host_cover(1);
                bhh_build(&l, &c, &v, w, h);
                for (int i = 0; i < l.nblocks; i++)
                    if (l.block[i].anchor != BHH_FIXED) assert(l.block[i].y >= top - 4.f);
                left_out += !l.n;
                bho_host_cover(0);
                bho_safe_edges(0.f, 0.f, 0.f, 0.f);
            }
    assert(left_out > 0);
}

/* The dial's lower lines stay within its circle. */
static void dial_words_stay_inside(void)
{
    static bhh_layout l;
    static bhh_scene sc;
    bho_fields f = sample();
    memset(&sc, 0, sizeof sc);
    sc.on = 1;
    sc.note_tag = sc.dist_tag = "ILLUSTR.";
    snprintf(sc.clock, sizeof sc.clock, "42%%");
    snprintf(sc.clock_label, sizeof sc.clock_label, "DIVE");
    snprintf(sc.clock_sub, sizeof sc.clock_sub, "888 S INTO THE DIVE");
    bhh_cfg c = config(BHH_ORBIT);
    bhh_view v = {0};
    v.f = &f; v.camera = 1; v.r = 4.2; v.sc = &sc;
    bhh_build(&l, &c, &v, 1920, 1080);
    int found = 0;
    for (int i = 0; i < l.ntexts; i++)
        if (!strcmp(l.text[i].s, "888 S INTO THE DIVE")) {
            found = 1;
            assert(l.text[i].w <= 1.45f * 150.f * l.u);
        }
    assert(found);
}

/* The box of the dial's face: the faint full circle. */
static void dial_face(const bhh_layout *l, float box[4])
{
    box[0] = box[1] = 1e9f; box[2] = box[3] = -1e9f;
    for (int i = 0; i < l->n; i++) {
        const bhh_seg *s = &l->seg[i];
        if (s->a != .25f || s->col != BHH_ACCENT) continue;
        box[0] = fminf(box[0], fminf(s->x0, s->x1)); box[2] = fmaxf(box[2], fmaxf(s->x0, s->x1));
        box[1] = fminf(box[1], fminf(s->y0, s->y1)); box[3] = fmaxf(box[3], fmaxf(s->y0, s->y1));
    }
    assert(box[2] > box[0]);
}

/* The dial stays where it is while its hands sweep and its figures and words
 * change: far-hover clocks, then a scene's own, frame after frame. */
static void dial_holds_still(void)
{
    static bhh_layout l;
    static bhh_scene sc;
    bho_fields f = sample();
    static const int size[][2] = {{3840, 2160}, {1920, 1080}, {2622, 1206}, {1206, 2622}, {2752, 2064}, {2064, 2752}};
    static const char *what[] = {"A", "HOVERING ALONG THE PATH", "GALAXY SHRUNK TO FIT:\nA REAL ONE IS FAR BIGGER"};
    float worst = 0.f;
    for (unsigned z = 0; z < sizeof size / sizeof *size; z++)
        for (int kind = 0; kind < 4; kind++) {
            float first[4], now[4];
            bhh_cfg c = config(BHH_ORBIT);
            for (int step = 0; step <= 240; step++) {
                bhh_view v = {0};
                v.f = &f; v.camera = 1; v.r = 4.2;
                v.far_s = step * .5; v.ship_s = step * .41;
                if (kind) {
                    memset(&sc, 0, sizeof sc);
                    sc.on = 1;
                    sc.note_tag = sc.dist_tag = "ILLUSTR.";
                    sc.progress = step / 240.f;
                    snprintf(sc.clock_label, sizeof sc.clock_label, "DIVE");
                    snprintf(sc.clock, sizeof sc.clock, "%d%%", step * 100 / 240);
                    snprintf(sc.clock_sub, sizeof sc.clock_sub, "%d S INTO THE DIVE", step / 2);
                    snprintf(sc.note, sizeof sc.note, "%d S ON SCREEN", step * step);
                    snprintf(sc.note_long, sizeof sc.note_long, "%s", what[kind - 1]);
                    v.sc = &sc;
                }
                bhh_build(&l, &c, &v, size[z][0], size[z][1]);
                dial_face(&l, now);
                if (!step) memcpy(first, now, sizeof first);
                for (int i = 0; i < 4; i++) worst = fmaxf(worst, fabsf(now[i] - first[i]));
            }
        }
    if (worst > .01f) fprintf(stderr, "dial moved by %.1f px\n", worst);
    assert(worst <= .01f);
}

/* The words of a scale reference stand at the left margin, a quarter down the
 * frame; readouts forced to the top reach there. */
static void scale_words_stay_clear(void)
{
    static bhh_layout l;
    bho_fields f = sample();
    static const int size[][2] = {{1920, 1080}, {3840, 2160}, {1280, 720}};
    int crossed = 0;
    for (unsigned s = 0; s < 3; s++)
        for (int style = BHH_ORBIT; style <= BHH_MINIMAL; style++)
            for (int pos = BHH_P_AUTO; pos <= BHH_P_BOTTOM; pos++) {
                int w = size[s][0], h = size[s][1];
                bhh_cfg c = config(style);
                c.position = pos;
                c.mask = (1u << BHH_R_COUNT) - 1u;
                c.size = 2;
                bhh_view v = {0};
                v.f = &f; v.camera = 1; v.r = 4.2; v.beta = .06; v.far_s = 3725; v.ship_s = 3300; v.t = 100;
                bhh_build(&l, &c, &v, w, h);
                bhh_block words = {0};
                words.x = l.ml; words.y = .27f * h; words.w = .25f * w; words.h = .1f * h;
                float y = bhh_clear_y(&l, words.x, words.y, words.w, words.h, 8.f);
                assert(y >= words.y);
                for (int i = 0; i < l.nblocks; i++)
                    if (l.block[i].anchor != BHH_FIXED) crossed += bhh_overlap(&words, &l.block[i], 8.f);
                words.y = y;
                for (int i = 0; i < l.nblocks; i++)
                    if (l.block[i].anchor != BHH_FIXED) assert(!bhh_overlap(&words, &l.block[i], 0));
            }
    assert(crossed > 0); /* the case is real: without the move they would cross */
}

static void nothing_dropped(void)
{
    static bhh_layout l;
    bho_fields f = sample();
    static const int size[][2] = {{1920, 1080}, {1179, 2556}, {1280, 720}};
    for (unsigned s = 0; s < 3; s++)
        for (int style = BHH_ORBIT; style <= BHH_MINIMAL; style++) {
            bhh_cfg c = config(style);
            bhh_view v = {0};
            v.f = &f; v.camera = 1; v.r = 4.2; v.beta = .06; v.far_s = 462; v.ship_s = 418;
            bhh_build(&l, &c, &v, size[s][0], size[s][1]);
            int scale = 0; /* the rail or the range arc */
            for (int i = 0; i < l.nblocks; i++) scale += l.block[i].anchor == BHH_FIXED;
            if ((style == BHH_ORBIT || style == BHH_RAIL) && scale != 1) {
                fprintf(stderr, "style %d %dx%d has no distance scale\n", style, size[s][0], size[s][1]);
                assert(0);
            }
            if (l.dropped_rows) {
                fprintf(stderr, "style %d %dx%d drops %d rows\n", style, size[s][0], size[s][1], l.dropped_rows);
                assert(0);
            }
        }
}

static void labels(void)
{
    static bhh_layout l;
    bho_fields f = sample();
    bhh_view v = {0};
    v.f = &f; v.camera = 1; v.r = 4.2; v.beta = .06; v.far_s = 462; v.ship_s = 418.4;
    {
        char snapshot[4096], width[72];
        bhh_cfg c = config(BHH_ORBIT);
        bhh_view start = v;
        start.ship_s = 0.;
        start.far_s = .049;
        bhh_build(&l, &c, &start, 1920, 1080);
        assert(said(&l, "0.0 S") && !said(&l, "-0.0 S"));
        start.far_s = .05;
        bhh_build(&l, &c, &start, 1920, 1080);
        assert(said(&l, "-0.1 S"));
        bhh_width_words(width, sizeof width, &c, &v);
        assert(strstr(width, " KM") && !strstr(width, "MILES"));
        c.units = BHH_U_IMPERIAL;
        bhh_width_words(width, sizeof width, &c, &v);
        assert(strstr(width, "MILES") && !strstr(width, " KM"));
        c.units = BHH_U_RS;
        bhh_width_words(width, sizeof width, &c, &v);
        assert(!strcmp(width, "2 RS"));
        bhh_snapshot(snapshot, sizeof snapshot, &c, &v);
        assert(strstr(snapshot, "SHIP CLOCK|418.4") && strstr(snapshot, "FAR CLOCK|462.0"));
        assert(strstr(snapshot, "TIME RATE|") && strstr(snapshot, "REDSHIFT Z|"));
        c.mask = BHH_B(RATE);
        bhh_snapshot(snapshot, sizeof snapshot, &c, &v);
        assert(strstr(snapshot, "TIME RATE|") && !strstr(snapshot, "REDSHIFT") && !strstr(snapshot, "CLOCK"));
    }
    for (int style = BHH_ORBIT; style <= BHH_MINIMAL; style++)
        for (int brief = 0; brief < 2; brief++) {
            bhh_cfg c = config(style);
            c.short_tags = brief;
            bhh_build(&l, &c, &v, 1920, 1080);
            /* every style says what its clocks are and how distances are true */
            assert(said(&l, "1 S ON SCREEN = 1 S FAR AWAY"));
            assert(said(&l, "HOVERING"));
            assert(said(&l, brief ? "M" : "MODEL"));
            assert(said(&l, "VIEW") || said(&l, "V"));
            assert(said(&l, "4.20 RS"));
            assert(f.rs_km > 0. && said(&l, "HORIZON WIDTH"));
            if (style != BHH_MINIMAL) assert(said(&l, "DISTANCE FROM CENTER"));
            else assert(said(&l, "RS FROM CENTER"));
            assert(!said(&l, "WHAT IF") && !said(&l, "CLOSER"));
            if (style != BHH_MINIMAL) assert(said(&l, brief ? "ILL" : "ILLUSTR"));
            c.what_if = 1.1;
            bhh_build(&l, &c, &v, 1920, 1080);
            assert(said(&l, "NOT THIS VIEW") && said(&l, "CLOSER") && said(&l, "0.302"));
        }
    {
        bhh_cfg c = config(BHH_RAIL);
        c.mask = BHH_B(SPIN) | BHH_B(LIGHT) | BHH_B(DISKCLOCK) | BHH_B(ISCO);
        double radius = 3.;
        const char *name = "ISCO 3";
        f.spin = .9f; f.isco_rs = 1.16f;
        assert(bhh_landmark(&f, 2, &radius, &name) && radius == f.isco_rs && !strcmp(name, "ISCO"));
        f.spin = .998f; f.isco_rs = .62f; f.has_disk = 0;
        assert(!bhh_landmark(&f, 2, &radius, &name));
        bhh_build(&l, &c, &v, 1920, 1080);
        assert(said(&l, "0.998") && said(&l, "0.62 RS"));
        assert(!said(&l, "DISK") && !said(&l, "ISCO 3") && !said(&l, "PHOTON"));
        f = sample();
    }
    /* no camera readouts: no distance, no clocks, no figures from it */
    v.camera = 0;
    for (int style = BHH_ORBIT; style <= BHH_MINIMAL; style++) {
        bhh_cfg c = config(style);
        c.mask = (1u << BHH_R_COUNT) - 1u; c.what_if = 1.5;
        bhh_build(&l, &c, &v, 1920, 1080);
        assert(!said(&l, "RS") || said(&l, "GUIDE"));
        assert(!said(&l, "SHIP") && !said(&l, "CLOSER") && !said(&l, "TIDE"));
    }
    v.camera = 1;
    /* inside the innermost stable orbit, and at the horizon */
    bhh_cfg c = config(BHH_ORBIT);
    v.r = 2.5;
    bhh_build(&l, &c, &v, 1920, 1080);
    assert(said(&l, "NONE STABLE"));
    v.r = 1.0;
    bhh_build(&l, &c, &v, 1920, 1080);
    assert(!said(&l, "NAN") && !said(&l, "INF") && !said(&l, "TIME RATE") && !said(&l, "SHIP CLOCK"));
    /* scene notes survive every style */
    static const char *const notes[2][4] = {{"MODEL OF A SUPERNOVA", NULL}, {"NOT TO SCALE", NULL}};
    f.notes = notes; v.camera = 0;
    bhh_build(&l, &c, &v, 1920, 1080);
    assert(said(&l, "MODEL OF A SUPERNOVA") && said(&l, "NOT TO SCALE"));
    c.style = BHH_OFF;
    bhh_build(&l, &c, &v, 1920, 1080);
    assert(l.n == 0);
}

static void contrast(void)
{
    assert(bhh_plate_alpha(.55f, .02f) == 0.f);
    float a = bhh_plate_alpha(.55f, .9f);
    assert(a > .3f && a <= .7f);
    /* the plate is enough for 4.5:1 */
    float bg = .5f, ink = .55f, k = bhh_plate_alpha(ink, bg);
    float left = bg * powf(1.f - k, 2.2f);
    assert((ink + .05f) / (left + .05f) >= 4.49f);
    float dark[3] = {.3f, .05f, .5f};
    bhh_readable(dark);
    assert(bho_rel_luminance(dark[0], dark[1], dark[2]) >= .42f);
}

/* A scene without the camera readouts fills the same layout from .sc. */
static void scene_layouts(void)
{
    static bhh_layout l;
    static bhh_scene sc;
    static const int size[][2] = {{1920, 1080}, {3840, 2160}, {1179, 2556}, {786, 1704}, {2556, 1179}, {1024, 1366}, {1280, 720},
                                  {2064, 2752}, {2752, 2064}, {750, 1334}, {1334, 750}, {1280, 800}, {2560, 1440}};
    bho_fields f = sample();
    memset(&sc, 0, sizeof sc);
    sc.on = 1; sc.dist_tag = "VIEW"; sc.note_tag = "MODEL"; sc.progress = .4f;
    strcpy(sc.dist_label, "CAMERA DISTANCE"); strcpy(sc.dist, "36639 AU"); strcpy(sc.dist_sub, "BY THE SCALE OF THE DUST");
    strcpy(sc.clock_label, "SINCE DETONATION"); strcpy(sc.clock, "12.0 MIN"); strcpy(sc.clock_sub, "PERIOD 5.6 DAYS");
    strcpy(sc.note_long, "PACED FOR VIEWING"); strcpy(sc.arc_from, "START"); strcpy(sc.arc_to, "ONE ORBIT");
    for (int i = 0; i < BHH_SCENE_ROWS; i++) {
        bhh_row *r = &sc.rows[sc.nrows++];
        r->id = i < 6 ? BHH_R_SCENE : BHH_R_RECORD; r->tag = "MEASURED";
        snprintf(r->label, sizeof r->label, "SILICON BURNING (15 SOLAR MASS STAR)");
        snprintf(r->value, sizeof r->value, "ABOUT 75 (75 TO 500)");
    }
    for (unsigned s = 0; s < sizeof size / sizeof *size; s++)
        for (int style = BHH_ORBIT; style <= BHH_MINIMAL; style++)
            for (int pos = BHH_P_AUTO; pos <= BHH_P_BOTTOM; pos++) {
                int w = size[s][0], h = size[s][1];
                bhh_cfg c = config(style);
                c.position = pos;
                bhh_view v = {0};
                v.f = &f; v.sc = &sc; v.t = 100;
                for (int mode = 1; mode <= 2; mode++) marked(&l, &c, &v, w, h, mode);
                v.reserve = 0;
                bhh_build(&l, &c, &v, w, h);
                char what[64];
                snprintf(what, sizeof what, "scene style %d pos %d", style, pos);
                assert(l.n > 0 && l.n < BHH_MAX_SEGS);
                sane(&l, w, h, what);
                for (int j = 0; j < l.ntexts; j++) {
                    const bhh_text *text = &l.text[j];
                    if (text->evidence >= 0) assert(text->evidence == bhh_tag_id(text->s));
                    assert(text->first >= 0 && text->count >= 0 && text->first + text->count <= l.n);
                }
                assert(!said(&l, "SHIP CLOCK") && !said(&l, "DISTANCE FROM CENTER"));
                if (pos == BHH_P_AUTO && (style == BHH_MINIMAL || style == BHH_CHRONO))
                    assert(said(&l, "BY THE SCALE OF THE DUST"));
                if (style == BHH_ORBIT && pos == BHH_P_AUTO)
                    assert(said(&l, "CAMERA DISTANCE") && said(&l, "SINCE DETONATION") && said(&l, "SILICON BURNING"));
            }
    bhh_cfg c = config(BHH_ORBIT);
    c.mask &= ~((1u << BHH_R_SCENE) | (1u << BHH_R_RECORD));
    bhh_view v = {0};
    v.f = &f; v.sc = &sc;
    bhh_build(&l, &c, &v, 1920, 1080);
    assert(!said(&l, "SILICON BURNING")); /* hud-hide=scene,record */
}

int main(void)
{
    assert(!strcmp(bhh_mass_basis("measured"), "MEASURED"));
    assert(!strcmp(bhh_mass_basis("disputed"), "DISPUTED"));
    assert(!strcmp(bhh_mass_basis("model-dependent"), "ESTIMATE"));
    assert(!strcmp(bhh_mass_basis("candidate"), "ESTIMATE"));
    assert(!strcmp(bhh_mass_basis("illustrative"), "ILLUSTRATIVE"));
    formulas();
    limits();
    formats();
    selection();
    clocks();
    layouts();
    classic_marked();
    scale_words_stay_clear();
    nothing_dropped();
    host_controls_are_not_crossed();
    dial_words_stay_inside();
    dial_holds_still();
    labels();
    contrast();
    scene_layouts();
    puts("bh_hud: ok");
    return 0;
}
