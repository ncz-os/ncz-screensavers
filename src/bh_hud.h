/* SPDX-License-Identifier: Apache-2.0 */
/* bh_hud.h - the selectable Black Hole readout styles (hud-style orbit, rail,
 * chrono, minimal; classic stays in blackhole_overlay.c).
 *
 * Header only, so every build list that compiles gles3_blackhole.c has it.
 * Formulas, readout selection, the clocks and the layout are plain C on
 * numbers and are unit tested without GL (tests/test_bh_hud.c). The layout is
 * a list of round-ended line segments in frame pixels, y down; the GL part at
 * the end draws them.
 *
 * Radii are in Schwarzschild radii. Honesty tags: VIEW is true of the drawn
 * camera, MODEL of an imagined ship at this radius, GUIDE is the Newtonian
 * guide path, WHAT IF a radius the camera is not at, ILLUSTR. an invented
 * object value. Tags can be shortened, never removed. */
#ifndef BH_HUD_H
#define BH_HUD_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "blackhole_overlay.h"

/* ---- formulas ----------------------------------------------------------
 * A negative result means "not defined here": the readout is left out. */
#define BHH_C 299792458.0
#define BHH_G0 9.80665
#define BHH_PI 3.14159265358979323846
#define BHH_PERSON_M 2.0

/* Static observer: clock rate against the far-away clock. */
static inline double bhh_lapse(double r) { return r > 1. ? sqrt(1. - 1. / r) : -1.; }
/* Observer moving at beta (measured by the static observer). */
static inline double bhh_rate(double lapse, double beta)
{
    if (!(lapse > 0.)) return -1.;
    double b = beta > 0. ? fmin(beta, .999999) : 0.;
    return lapse * sqrt(1. - b * b);
}
static inline double bhh_redshift(double lapse) { return lapse > 0. ? 1. / lapse - 1. : -1.; }
/* Circular orbit: locally measured speed over c. */
static inline double bhh_v_circ(double r) { return r >= 1.5 ? sqrt(1. / (2. * (r - 1.))) : -1.; }
static inline double bhh_rate_orbit(double r) { return r >= 1.5 ? sqrt(fmax(0., 1. - 1.5 / r)) : -1.; }
/* rs_s is r_s / c in seconds. */
static inline double bhh_period(double r, double rs_s) { return r >= 1.5 ? 2. * BHH_PI * sqrt(2. * r * r * r) * rs_s : -1.; }
/* Radial light from r_from out to r, far-away clock: dt/dr = r / (r - 1) / c
 * in r_s units, so t = (r - r_from) + ln((r - 1) / (r_from - 1)). */
static inline double bhh_light_delay(double r_from, double r, double rs_s)
{
    if (!(r_from > 1.) || !(r >= r_from) || !(rs_s > 0.)) return -1.;
    return rs_s * ((r - r_from) + log((r - 1.) / (r_from - 1.)));
}
/* Half angle of the shadow for a static observer, spin 0, radians. */
static inline double bhh_shadow_half(double r)
{
    if (!(r > 1.)) return -1.;
    double s = fmin(1., 2.598076211353316 * bhh_lapse(r) / r), a = asin(s);
    return r >= 1.5 ? a : BHH_PI - a;
}
static inline double bhh_sky(double half) { return half >= 0. ? .5 * (1. - cos(half)) : -1.; }
/* Head-to-foot stretch of a 2 m body in g; rs_m is r_s in metres. */
static inline double bhh_tide_g(double r, double rs_m)
{
    return r > 0. && rs_m > 0. ? BHH_C * BHH_C * BHH_PERSON_M / (r * r * r * rs_m * rs_m) / BHH_G0 : -1.;
}
/* Thrust needed to hover, in g: a = GM / (R^2 sqrt(1 - r_s / R)) with
 * GM = r_s c^2 / 2 and R = r r_s, hence the 2 below. */
static inline double bhh_thrust_g(double r, double rs_m)
{
    return r > 1. && rs_m > 0. ? BHH_C * BHH_C / (2. * r * r * rs_m * bhh_lapse(r)) / BHH_G0 : -1.;
}
static inline double bhh_kerr_lapse(double radius, double a, double mu)
{
    double r = 2. * radius, delta = r*r - 2.*r + a*a, sigma = r*r + a*a*mu*mu;
    double area = (r*r + a*a)*(r*r + a*a) - a*a*delta*(1. - mu*mu);
    return delta > 0. && area > 0. ? sqrt(sigma * delta / area) : 0.;
}
/* Equatorial circular orbit in Kerr (Bardeen, Press, Teukolsky 1972).
 * r_rs in r_s, a = signed spin relative to the orbit. Returns 0, or -1 where it is not defined.
 * The paper measures length in M = GM / c^2 = r_s / 2, so r = 2 r_rs. */
static inline int bhh_kerr_orbit(double r_rs, double a, double *rate, double *v)
{
    double r = 2. * r_rs, rt = sqrt(r), p = r * rt - 3. * rt + 2. * a;
    double delta = r * r - 2. * r + a * a, den = r * rt + a;
    if (!(fabs(a) < 1.) || !(r > 1.) || !(p > 0.) || !(delta > 0.)) return -1;
    if (rate) *rate = pow(r, .75) * sqrt(p) / den;
    if (v) *v = (r * r - 2. * a * rt + a * a) / (sqrt(delta) * den);
    return 0;
}

/* ---- formatting -------------------------------------------------------- */
static inline void bhh_fmt_num(char *o, size_t n, double v)
{
    double a = fabs(v);
    if (a != 0. && (a >= 1e4 || a < 1e-3)) {
        int e = (int)floor(log10(a));
        double m = v / pow(10., e);
        if (fabs(m) >= 9.95) { m /= 10.; e++; }
        snprintf(o, n, "%.1fE%d", m, e);
    } else if (a >= 100.) snprintf(o, n, "%.0f", v);
    else if (a >= 1.) snprintf(o, n, "%.1f", v);
    else snprintf(o, n, "%.3f", v);
}
/* "81 BILLION", "6.5 BILLION", "1.3 MILLION", "17700" */
static inline void bhh_fmt_words(char *o, size_t n, double v)
{
    static const struct { double k; const char *w; } t[] = {
        {1e12, "TRILLION"}, {1e9, "BILLION"}, {1e6, "MILLION"}};
    for (int i = 0; i < 3; i++)
        if (v >= t[i].k) {
            double x = v / t[i].k;
            if (x >= 1000.) { char m[24]; bhh_fmt_num(m, sizeof m, x); snprintf(o, n, "%s %s", m, t[i].w); }
            else snprintf(o, n, x >= 100. ? "%.0f %s" : "%.1f %s", x, t[i].w);
            return;
        }
    if (v >= 100.) snprintf(o, n, "%.0f", v);
    else bhh_fmt_num(o, n, v);
}
static inline void bhh_fmt_dur(char *o, size_t n, double s)
{
    if (s < 1e-3) snprintf(o, n, "%.0f US", s * 1e6);
    else if (s < 1.) snprintf(o, n, "%.1f MS", s * 1e3);
    else if (s < 120.) snprintf(o, n, "%.1f S", s);
    else if (s < 7200.) snprintf(o, n, "%.1f MIN", s / 60.);
    else if (s < 172800.) snprintf(o, n, "%.1f H", s / 3600.);
    else { char m[24]; bhh_fmt_words(m, sizeof m, s / 86400.); snprintf(o, n, "%s DAYS", m); }
}
static inline void bhh_fmt_clock(char *o, size_t n, double s)
{
    if (!(s > 0.)) s = 0.;
    long long t = (long long)floor(s * 10. + 1e-6);
    long long h = t / 36000, m = t / 600 % 60, sec = t / 10 % 60, d = t % 10;
    if (h) snprintf(o, n, "%lld:%02lld:%02lld.%lld", h, m, sec, d);
    else snprintf(o, n, "%02lld:%02lld.%lld", m, sec, d);
}

/* ---- configuration ----------------------------------------------------- */
enum { BHH_OFF, BHH_CLASSIC, BHH_ORBIT, BHH_RAIL, BHH_CHRONO, BHH_MINIMAL, BHH_STYLES };
#define BHH_STYLE_NAMES "off,classic,orbit,rail,chrono,minimal"
enum { BHH_R_OBJECT, BHH_R_MASS, BHH_R_DISTANCE, BHH_R_CLOCKS, BHH_R_RATE, BHH_R_REDSHIFT, BHH_R_ORBIT,
       BHH_R_PICTURE, BHH_R_LIGHT, BHH_R_SHADOW, BHH_R_SKY, BHH_R_TIDE, BHH_R_THRUST, BHH_R_ISCO,
       BHH_R_SPIN, BHH_R_GUIDE, BHH_R_DISKCLOCK, BHH_R_SEED, BHH_R_RENDER, BHH_R_SCENE, BHH_R_RECORD,
       BHH_R_COUNT };
#define BHH_READOUT_NAMES "object,mass,distance,clocks,rate,redshift,orbit,picture-speed,light-delay,shadow,sky,tide,thrust,isco,spin,guide,disk-clock,seed,render,scene,record"
enum { BHH_U_AUTO, BHH_U_METRIC, BHH_U_IMPERIAL, BHH_U_RS };
enum { BHH_P_AUTO, BHH_P_CORNERS, BHH_P_LEFT, BHH_P_RIGHT, BHH_P_TOP, BHH_P_BOTTOM };
enum { BHH_C_PALETTE, BHH_C_AMBER, BHH_C_ICE, BHH_C_WHITE };

typedef struct {
    int style, units, position, color, short_tags, clock_speed;
    unsigned mask;          /* bit BHH_R_* */
    float size, opacity;
    double what_if;         /* 0 = off, < 0 = tour, else a radius */
} bhh_cfg;

/* Index of `s` in a comma separated list, or `fallback`. */
static inline int bhh_index(const char *names, const char *s, size_t len, int fallback)
{
    int i = 0;
    for (const char *p = names; *p; i++) {
        const char *e = strchr(p, ',');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l == len && !strncmp(p, s, l)) return i;
        p += l + (e != NULL);
    }
    return fallback;
}
static inline int bhh_name(const char *names, const char *s, int fallback)
{
    return s ? bhh_index(names, s, strlen(s), fallback) : fallback;
}
static inline unsigned bhh_list_mask(const char *list)
{
    unsigned m = 0;
    for (const char *p = list ? list : ""; *p;) {
        const char *e = strchr(p, ',');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        int i = bhh_index(BHH_READOUT_NAMES, p, l, -1);
        if (i >= 0) m |= 1u << i;
        p += l + (e != NULL);
    }
    return m;
}
#define BHH_B(x) (1u << BHH_R_##x)
static inline unsigned bhh_preset(int style)
{
    switch (style) {
    case BHH_ORBIT: return BHH_B(SCENE) | BHH_B(RECORD) | BHH_B(OBJECT) | BHH_B(MASS) | BHH_B(DISTANCE) | BHH_B(CLOCKS) | BHH_B(RATE) | BHH_B(REDSHIFT) | BHH_B(ORBIT);
    case BHH_RAIL: return BHH_B(SCENE) | BHH_B(RECORD) | BHH_B(OBJECT) | BHH_B(MASS) | BHH_B(DISTANCE) | BHH_B(CLOCKS) | BHH_B(REDSHIFT) | BHH_B(SHADOW) | BHH_B(TIDE) | BHH_B(LIGHT);
    case BHH_CHRONO: return BHH_B(SCENE) | BHH_B(RECORD) | BHH_B(CLOCKS) | BHH_B(DISTANCE) | BHH_B(REDSHIFT) | BHH_B(ORBIT) | BHH_B(PICTURE) | BHH_B(TIDE) | BHH_B(LIGHT) | BHH_B(THRUST) | BHH_B(MASS);
    case BHH_MINIMAL: return BHH_B(DISTANCE) | BHH_B(CLOCKS);
    default: return 0;
    }
}
static inline unsigned bhh_mask(int style, const char *readouts, const char *hide)
{
    unsigned m = readouts && *readouts ? bhh_list_mask(readouts) : bhh_preset(style);
    return m & ~bhh_list_mask(hide);
}
/* "auto" units: miles for a US locale, else kilometres. */
static inline int bhh_locale_units(const char *locale)
{
    return locale && strstr(locale, "_US") ? BHH_U_IMPERIAL : BHH_U_METRIC;
}

/* ---- clocks ------------------------------------------------------------
 * The clock of a ship that hovered at each point of the path for as long as the
 * screen showed it, against a far-away clock running with the screen. */
typedef struct { double far_s, ship_s, last; unsigned long long key; int on; } bhh_clock;
#define BHH_MAX_STEP 5.0
/* t: presentation seconds. rate <= 0 (no camera readout on this frame) stops
 * both clocks. A new key (scene, seed, object) starts again, from t0 seconds. */
static inline void bhh_clock_step(bhh_clock *c, unsigned long long key, double t, double rate, double t0)
{
    if (!c->on || c->key != key) {
        c->on = 1; c->key = key; c->last = t;
        c->far_s = t0 > 0. && rate > 0. ? t0 : 0.;
        c->ship_s = c->far_s * (rate > 0. ? rate : 0.);
        return;
    }
    double dt = t - c->last;
    c->last = t;
    if (!(dt > 0.) || !(rate > 0.)) return;
    if (dt > BHH_MAX_STEP) dt = BHH_MAX_STEP;
    c->far_s += dt;
    c->ship_s += rate * dt;
}

/* ---- scenes without the camera readouts of one black hole ---------------
 * The same layout, filled with what the scene's own model holds: a distance
 * block, a dial for the scene's time, rows, and an arc along its cycle.
 * Every string is composed by bh_scene_hud.h from simulation state or from the
 * cited data sheets. */
typedef struct { char label[64], value[96]; const char *tag; int id; } bhh_row;
#define BHH_SCENE_ROWS 14
typedef struct {
    int on;
    char dist_label[32], dist[24], dist_sub[48];
    int shells_not_to_scale;
    const char *dist_tag;
    char clock_label[24], clock[24], clock_sub[32], clock_gap[32];
    char note[40], note_long[48];
    const char *note_tag;
    float progress;               /* 0..1 along the scene's cycle */
    char arc_from[16], arc_to[16];
    int nrows;
    bhh_row rows[BHH_SCENE_ROWS]; /* ids BHH_R_SCENE and BHH_R_RECORD */
} bhh_scene;

/* ---- what the engine resolved ------------------------------------------ */
typedef struct {
    const bho_fields *f;   /* names, mass, spin, ISCO, notes, render facts */
    int camera;            /* one hole and one eye: camera readouts allowed */
    double r;              /* camera radius in r_s */
    double beta;           /* drawn picture speed over c; < 0 = not drawn */
    int kerr;              /* the Kerr image is on */
    double kerr_spin, kerr_mu;
    double kerr_lapse;     /* its static-frame lapse when kerr */
    double far_s, ship_s;  /* the clocks */
    double t;              /* presentation seconds: tour and burn-in drift */
    float reserve;         /* pixels kept free above the bottom margin */
    const bhh_scene *sc;   /* NULL or .on = 0: the camera readouts stand */
} bhh_view;

/* ---- the drawing list -------------------------------------------------- */
enum { BHH_ACCENT, BHH_WHITE, BHH_VIOLET };
typedef struct { float x0, y0, x1, y1, w, a; int col; } bhh_seg;
#define BHH_MAX_SEGS 12000
#define BHH_MAX_BLOCKS 12
#define BHH_MAX_TEXTS 96
enum { BHH_TL, BHH_TR, BHH_BL, BHH_BR, BHH_TC, BHH_FIXED };
typedef struct { float x, y, w, h; int anchor, first, count, text_first, text_count; } bhh_block;
typedef struct { float x, y, w, h; int block, first, count, evidence; char s[64]; } bhh_text;
typedef struct {
    int n, nblocks, ntexts, dropped_rows;
    float u, ml, mr, mt, mb; /* margins: left, right, top, bottom */
    bhh_seg seg[BHH_MAX_SEGS];
    bhh_block block[BHH_MAX_BLOCKS];
    bhh_text text[BHH_MAX_TEXTS];
} bhh_layout;

/* ---- stroke font, 4 x 6 grid, y down ----------------------------------- */
static inline const char *bhh_glyph(int c)
{
    static const char *const g[] = {
        /* space ! " # $ % & ' */
        "", "2,0 2,4|2,5.6 2,6", "1,0 1,1.5|3,0 3,1.5", "1,1 1,5|3,1 3,5|0,2 4,2|0,4 4,4",
        "4,1 3,0.8 1,0.8 0,2 1,3 3,3 4,4 3,5.2 0,5|2,0 2,6", "4,0 0,6|0,0 1,0 1,1 0,1 0,0|3,5 4,5 4,6 3,6 3,5",
        "4,6 1,2 1,1 2,0 3,1 3,2 0,4 0,5 1,6 2,6 4,3.5", "2,0 2,1.5",
        /* ( ) * + , - . / */
        "3,0 2,1.5 2,4.5 3,6", "1,0 2,1.5 2,4.5 1,6", "2,0.8 2,4.2|0.6,1.6 3.4,3.4|3.4,1.6 0.6,3.4", "0.5,3 3.5,3|2,1.5 2,4.5",
        "0.6,5.6 0,6.6", "0.8,3 3.2,3", "0.2,6 0.6,6", "4,0 0,6",
        /* 0-9 */
        "1,0 3,0 4,1 4,5 3,6 1,6 0,5 0,1 1,0", "1,1 2,0 2,6", "0,1 1,0 3,0 4,1 4,2 0,6 4,6",
        "0,0 3,0 4,1 4,2 3,3 1,3|3,3 4,4 4,5 3,6 0,6", "3,6 3,0 0,4 4,4", "4,0 0,0 0,3 3,3 4,4 4,5 3,6 0,6",
        "3,0 1,0 0,1 0,5 1,6 3,6 4,5 4,4 3,3 0,3", "0,0 4,0 1.5,6",
        "1,0 3,0 4,1 4,2 3,3 1,3 0,2 0,1 1,0|1,3 0,4 0,5 1,6 3,6 4,5 4,4 3,3", "4,3 1,3 0,2 0,1 1,0 3,0 4,1 4,5 3,6 1,6",
        /* : ; < = > ? @ */
        "0.4,1.8 0.4,2.2|0.4,4.3 0.4,4.7", "0.6,1.8 0.6,2.2|0.6,4.6 0,5.6", "3.5,1 0.5,3 3.5,5", "0.5,2 3.5,2|0.5,4 3.5,4",
        "0.5,1 3.5,3 0.5,5", "0,1 1,0 3,0 4,1 4,2 2,3 2,4|2,5.6 2,6", "3,4 1,4 1,2 3,2 3,5 4,4 4,1 3,0 1,0 0,1 0,5 1,6 3,6",
        /* A-Z */
        "0,6 0,2 2,0 4,2 4,6|0,4 4,4", "0,6 0,0 3,0 4,1 4,2 3,3 0,3|3,3 4,4 4,5 3,6 0,6", "4,1 3,0 1,0 0,1 0,5 1,6 3,6 4,5",
        "0,0 2.5,0 4,1.5 4,4.5 2.5,6 0,6 0,0", "4,0 0,0 0,6 4,6|0,3 3,3", "4,0 0,0 0,6|0,3 3,3",
        "4,1 3,0 1,0 0,1 0,5 1,6 3,6 4,5 4,3 2,3", "0,0 0,6|4,0 4,6|0,3 4,3", "1,0 3,0|2,0 2,6|1,6 3,6", "4,0 4,5 3,6 1,6 0,5",
        "0,0 0,6|4,0 0,3 4,6", "0,0 0,6 4,6", "0,6 0,0 2,2.5 4,0 4,6", "0,6 0,0 4,6 4,0", "1,0 3,0 4,1 4,5 3,6 1,6 0,5 0,1 1,0",
        "0,6 0,0 3,0 4,1 4,2 3,3 0,3", "1,0 3,0 4,1 4,5 3,6 1,6 0,5 0,1 1,0|2.5,4.5 4,6", "0,6 0,0 3,0 4,1 4,2 3,3 0,3|2,3 4,6",
        "4,1 3,0 1,0 0,1 0,2 1,3 3,3 4,4 4,5 3,6 1,6 0,5", "0,0 4,0|2,0 2,6", "0,0 0,5 1,6 3,6 4,5 4,0", "0,0 2,6 4,0",
        "0,0 1,6 2,3 3,6 4,0", "0,0 4,6|4,0 0,6", "0,0 2,3 4,0|2,3 2,6", "0,0 4,0 0,6 4,6",
        /* [ \ ] ^ _ */
        "3,0 1,0 1,6 3,6", "0,0 4,6", "1,0 3,0 3,6 1,6", "0.5,2 2,0 3.5,2", "0,6 4,6",
    };
    if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    if (c == '{') c = '(';
    if (c == '}') c = ')';
    if (c == '|') return "2,0 2,6";
    if (c == '~') return "0,3.5 1,2.6 3,3.6 4,2.6";
    if (c == '`') c = '\'';
    if (c < ' ' || c > '_') return "";
    return g[c - ' '];
}
/* Grid units a character advances. */
static inline float bhh_advance(int c)
{
    if (c == ' ') return 4.2f;
    if (c == '.' || c == ':' || c == ';' || c == ',') return 2.4f;
    if (c == '\'' || c == '!' || c == '|') return c == '\'' ? 3.f : 5.6f;
    return 5.6f;
}
static inline float bhh_text_width(const char *s, float cap)
{
    float w = 0.f;
    for (; *s; s++) w += bhh_advance((unsigned char)*s);
    return w > 1.6f ? (w - 1.6f) * cap / 6.f : 0.f;
}

/* ---- layout building blocks -------------------------------------------- */
static inline void bhh_line(bhh_layout *l, float x0, float y0, float x1, float y1, float w, int col, float a)
{
    if (l->n >= BHH_MAX_SEGS) return;
    l->seg[l->n++] = (bhh_seg){x0, y0, x1, y1, w, a, col};
}
/* (x, y) is the top left (align 0), top right (1) or top centre (2). */
static inline float bhh_text_at(bhh_layout *l, float x, float y, const char *s, float cap, int col, float a, int align)
{
    float w = bhh_text_width(s, cap), k = cap / 6.f, wt = fmaxf(1.1f, cap * .09f);
    if (align == 1) x -= w;
    else if (align == 2) x -= .5f * w;
    bhh_text *t = NULL;
    if (l->ntexts < BHH_MAX_TEXTS && *s) {
        t = &l->text[l->ntexts++];
        t->first = l->n;
        t->evidence = -1;
        t->x = x; t->y = y; t->w = w; t->h = cap; t->block = l->nblocks - 1;
        snprintf(t->s, sizeof t->s, "%s", s);
    }
    float cx = x;
    for (; *s; s++) {
        const char *p = bhh_glyph((unsigned char)*s);
        float px = 0.f, py = 0.f; int have = 0;
        while (*p) {
            if (*p == '|') { have = 0; p++; continue; }
            if (*p == ' ') { p++; continue; }
            char *end;
            float gx = strtof(p, &end), gy;
            if (end == p) break;
            p = *end == ',' ? end + 1 : end;
            gy = strtof(p, &end);
            p = end;
            float nx = cx + gx * k, ny = y + gy * k;
            if (have) bhh_line(l, px, py, nx, ny, wt, col, a);
            px = nx; py = ny; have = 1;
        }
        cx += bhh_advance((unsigned char)*s) * k;
    }
    if (t) t->count = l->n - t->first;
    return w;
}
/* Consume one line. A word wider than the column continues on the next. */
static inline const char *bhh_wrap_line(const char *s, char line[256], float width, float cap)
{
    size_t n = 0, space = 0;
    while (*s == ' ') s++;
    float advance = 0.f;
    while (n < 255 && s[n] && s[n] != '\n') {
        if (s[n] == ' ') space = n;
        advance += bhh_advance((unsigned char)s[n]) * cap / 6.f;
        if (advance > width && n) {
            if (space) n = space;
            break;
        }
        n++;
    }
    memcpy(line, s, n);
    line[n] = 0;
    s += n;
    while (*s == ' ') s++;
    return *s == '\n' ? s + 1 : s;
}
/* A marquee is advanced and clipped in fixed cells. */
static inline void bhh_marquee_line(bhh_layout *l, float x, float y, const char *text, float cap, float cell)
{
    char glyph[2] = {0, 0};
    for (int k = 0; text[k]; k++) {
        glyph[0] = text[k];
        bhh_text_at(l, x + (k + .5f) * cell, y, glyph, cap, BHH_ACCENT, .92f, 2);
    }
}

static const char *const bhh_brief_tags[] = {"V", "M", "G", "ILL.", "IF"};
static inline int bhh_tag_id(const char *tag)
{
    static const char *const full[] = {"VIEW", "MODEL", "GUIDE", "ILLUSTR.", "WHAT IF"};
    for (int i = 0; i < 5; i++)
        if (tag && (!strcmp(tag, full[i]) || !strcmp(tag, bhh_brief_tags[i]))) return i;
    return -1;
}
static inline const char *bhh_tag_name(const bhh_cfg *c, const char *tag)
{
    int id = c->short_tags ? bhh_tag_id(tag) : -1;
    return id >= 0 ? bhh_brief_tags[id] : tag;
}
/* A boxed tag; returns its width. align as for text, y is the glyph top. */
static inline float bhh_tag_at(bhh_layout *l, float x, float y, const char *s, float cap, int col, int align)
{
    float pad = cap * .55f, w = bhh_text_width(s, cap) + 2.f * pad;
    if (align == 1) x -= w;
    else if (align == 2) x -= .5f * w;
    float wt = fmaxf(1.f, cap * .09f);
    bhh_line(l, x, y - pad, x + w, y - pad, wt, col, .55f);
    bhh_line(l, x + w, y - pad, x + w, y + cap + pad, wt, col, .55f);
    bhh_line(l, x + w, y + cap + pad, x, y + cap + pad, wt, col, .55f);
    bhh_line(l, x, y + cap + pad, x, y - pad, wt, col, .55f);
    int index = l->ntexts;
    bhh_text_at(l, x + pad, y, s, cap, col, .8f, 0);
    if (index < l->ntexts) l->text[index].evidence = bhh_tag_id(s);
    return w;
}
static inline void bhh_arc(bhh_layout *l, float cx, float cy, float rad, float a0, float a1, float w, int col, float a)
{
    int n = (int)(fabsf(a1 - a0) / 5.f) + 2;
    float px = 0, py = 0;
    for (int i = 0; i <= n; i++) {
        float t = (a0 + (a1 - a0) * (float)i / n) * (float)(BHH_PI / 180.);
        float x = cx + rad * cosf(t), y = cy + rad * sinf(t);
        if (i) bhh_line(l, px, py, x, y, w, col, a);
        px = x; py = y;
    }
}
static inline void bhh_begin(bhh_layout *l, int anchor)
{
    if (l->nblocks >= BHH_MAX_BLOCKS) return;
    l->block[l->nblocks++] = (bhh_block){0, 0, 0, 0, anchor, l->n, 0, l->ntexts, 0};
}
/* Close the block and measure it. An empty block is discarded. */
static inline bhh_block *bhh_end(bhh_layout *l)
{
    if (!l->nblocks) return NULL;
    bhh_block *b = &l->block[l->nblocks - 1];
    b->count = l->n - b->first;
    b->text_count = l->ntexts - b->text_first;
    if (!b->count) { l->nblocks--; return NULL; }
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int i = b->first; i < l->n; i++) {
        const bhh_seg *s = &l->seg[i];
        float h = .5f * s->w;
        x0 = fminf(x0, fminf(s->x0, s->x1) - h); x1 = fmaxf(x1, fmaxf(s->x0, s->x1) + h);
        y0 = fminf(y0, fminf(s->y0, s->y1) - h); y1 = fmaxf(y1, fmaxf(s->y0, s->y1) + h);
    }
    b->x = x0; b->y = y0; b->w = x1 - x0; b->h = y1 - y0;
    return b;
}
static inline void bhh_move(bhh_layout *l, bhh_block *b, float x, float y)
{
    float dx = x - b->x, dy = y - b->y;
    for (int i = b->first; i < b->first + b->count; i++) {
        l->seg[i].x0 += dx; l->seg[i].x1 += dx; l->seg[i].y0 += dy; l->seg[i].y1 += dy;
    }
    for (int i = b->text_first; i < b->text_first + b->text_count; i++) { l->text[i].x += dx; l->text[i].y += dy; }
    b->x = x; b->y = y;
}

/* ---- composing the readouts -------------------------------------------- */
#define BHH_MAX_ROWS (BHH_R_COUNT + BHH_SCENE_ROWS)
typedef struct { bhh_row r[BHH_MAX_ROWS]; int n; } bhh_rows;
static inline const bhh_scene *bhh_sc(const bhh_view *v) { return v->sc && v->sc->on ? v->sc : NULL; }

static inline int bhh_has(const bhh_cfg *c, int id) { return (c->mask >> id) & 1u; }
/* The rate of the ship clock for this view; <= 0 when there is none. */
static inline double bhh_ship_rate(const bhh_cfg *c, const bhh_view *v)
{
    if (!v->camera || !(v->r > 1.)) return -1.;
    double lapse = v->kerr && v->kerr_lapse > 0. ? v->kerr_lapse : bhh_lapse(v->r);
    return bhh_rate(lapse, c->clock_speed ? v->beta : 0.);
}
static inline void bhh_row_add(bhh_rows *rows, int id, const char *label, const char *value, const char *tag)
{
    if (rows->n >= BHH_MAX_ROWS) return;
    bhh_row *r = &rows->r[rows->n++];
    r->id = id; r->tag = tag;
    snprintf(r->label, sizeof r->label, "%s", label);
    snprintf(r->value, sizeof r->value, "%s", value);
}
static inline void bhh_distance_words(char *o, size_t n, const bhh_cfg *c, const bhh_view *v)
{
    o[0] = 0;
    if (c->units == BHH_U_RS || !(v->f->rs_km > 0.)) return;
    double d = v->r * v->f->rs_km * (c->units == BHH_U_IMPERIAL ? .621371192 : 1.);
    char w[32];
    bhh_fmt_words(w, sizeof w, d);
    snprintf(o, n, "%s %s", w, c->units == BHH_U_IMPERIAL ? "MILES" : "KM");
}
/* The hole's width, 2 r_s, in the selected units. Empty where
 * there is no horizon. With several holes it is the heaviest one's. */
static inline void bhh_width_words(char *o, size_t n, const bhh_cfg *c, const bhh_view *v)
{
    o[0] = 0;
    const bho_fields *f = v->f;
    if (f->no_horizon || f->notes || !(f->rs_km > 0.)) return;
    if (c->units == BHH_U_RS) { snprintf(o, n, "2 RS"); return; }
    char words[32];
    int miles = c->units == BHH_U_IMPERIAL;
    bhh_fmt_words(words, sizeof words, 2. * f->rs_km * (miles ? .621371192 : 1.));
    snprintf(o, n, "%s %s", words, miles ? "MILES" : "KM");
}
static inline const char *bhh_width_label(const bhh_view *v)
{
    return v->f->holes < 2 ? "HORIZON WIDTH" : v->f->holes_equal ? "HORIZON WIDTH, EACH" : "HORIZON WIDTH, LARGEST";
}
/* The value rows, in priority order: a row that does not fit is dropped from
 * the end. Distance, clocks, object and mass are placed by the styles. */
static inline void bhh_compose_rows(bhh_rows *rows, const bhh_cfg *c, const bhh_view *v)
{
    const bho_fields *f = v->f;
    char t[48], a[24];
    rows->n = 0;
    double r = v->r, rs_m = f->rs_km * 1e3, rs_s = rs_m / BHH_C;
    int cam = v->camera && r > 1.;
    const bhh_scene *sc = bhh_sc(v);
    for (int i = 0; sc && i < sc->nrows; i++)
        if (bhh_has(c, sc->rows[i].id))
            bhh_row_add(rows, sc->rows[i].id, sc->rows[i].label, sc->rows[i].value, sc->rows[i].tag);
    double lapse = cam ? (v->kerr && v->kerr_lapse > 0. ? v->kerr_lapse : bhh_lapse(r)) : -1.;
    double isco = f->isco_rs > 0.f ? f->isco_rs : 3.;
    if (cam && bhh_has(c, BHH_R_RATE)) {
        snprintf(t, sizeof t, "%.3f", bhh_rate(lapse, c->clock_speed ? v->beta : 0.));
        bhh_row_add(rows, BHH_R_RATE, c->clock_speed && v->beta > 0. ? "TIME RATE WITH SPEED" : "TIME RATE", t, "VIEW");
    }
    if (cam && bhh_has(c, BHH_R_REDSHIFT)) {
        snprintf(t, sizeof t, "%.3f", bhh_redshift(lapse));
        bhh_row_add(rows, BHH_R_REDSHIFT, "REDSHIFT Z", t, "VIEW");
    }
    if (cam && bhh_has(c, BHH_R_ORBIT)) {
        double rate, vc = -1.;
        if (r < isco) {
            bhh_row_add(rows, BHH_R_ORBIT, "ORBIT HERE", "NONE STABLE", "MODEL");
        } else if (f->has_spin && f->spin != 0.f) {
            if (!bhh_kerr_orbit(r, f->spin, &rate, &vc)) {
                snprintf(t, sizeof t, "%.2f C", vc);
                bhh_row_add(rows, BHH_R_ORBIT, "ORBIT HERE", t, "MODEL");
            }
        } else if ((vc = bhh_v_circ(r)) > 0.) {
            snprintf(t, sizeof t, "%.2f C", vc);
            bhh_row_add(rows, BHH_R_ORBIT, "ORBIT HERE", t, "MODEL");
        }
    }
    if (v->camera && bhh_has(c, BHH_R_PICTURE)) {
        if (v->beta >= 0.) snprintf(t, sizeof t, "%.2f C", v->beta);
        else snprintf(t, sizeof t, "NOT DRAWN");
        bhh_row_add(rows, BHH_R_PICTURE, "PICTURE SPEED", t, "VIEW");
    }
    if (cam && bhh_has(c, BHH_R_TIDE) && rs_m > 0.) {
        bhh_fmt_num(a, sizeof a, bhh_tide_g(r, rs_m));
        snprintf(t, sizeof t, "%s G", a);
        bhh_row_add(rows, BHH_R_TIDE, "TIDE ON 2 M", t, "MODEL");
    }
    if (cam && f->has_disk && bhh_has(c, BHH_R_LIGHT)) {
        double d = bhh_light_delay(f->disk_edge_rs, r, rs_s);
        if (d >= 0.) {
            bhh_fmt_dur(t, sizeof t, d);
            bhh_row_add(rows, BHH_R_LIGHT, "LIGHT FROM DISK EDGE", t, "MODEL");
        }
    }
    if (cam && bhh_has(c, BHH_R_THRUST) && rs_m > 0.) {
        bhh_fmt_num(a, sizeof a, bhh_thrust_g(r, rs_m));
        snprintf(t, sizeof t, "%s G", a);
        bhh_row_add(rows, BHH_R_THRUST, "THRUST TO HOVER", t, "MODEL");
    }
    if (cam && !v->kerr && bhh_has(c, BHH_R_SHADOW)) {
        snprintf(t, sizeof t, "%.0f DEG", 2. * bhh_shadow_half(r) * 180. / BHH_PI);
        bhh_row_add(rows, BHH_R_SHADOW, "SHADOW WIDTH", t, "VIEW");
    }
    if (cam && !v->kerr && bhh_has(c, BHH_R_SKY)) {
        snprintf(t, sizeof t, "%.1f%%", 100. * bhh_sky(bhh_shadow_half(r)));
        bhh_row_add(rows, BHH_R_SKY, "SKY COVERED", t, "VIEW");
    }
    if (v->camera && bhh_has(c, BHH_R_ISCO) && f->isco_rs > 0.f) {
        snprintf(t, sizeof t, "%.2f RS", f->isco_rs);
        bhh_row_add(rows, BHH_R_ISCO, "INNERMOST STABLE ORBIT", t, "MODEL");
    }
    if (bhh_has(c, BHH_R_SPIN) && f->has_spin) {
        int drawn = !strcmp(f->spin_basis, "drawn") || !strcmp(f->spin_basis, "model");
        snprintf(t, sizeof t, fabsf(f->spin) >= .995f ? "%.3f" : "%.2f", fabsf(f->spin));
        bhh_row_add(rows, BHH_R_SPIN, "SPIN", t, drawn ? "ILLUSTR." : "MODEL");
    }
    if (bhh_has(c, BHH_R_GUIDE) && f->traj_e > 0.f) {
        snprintf(t, sizeof t, "E %.2f", f->traj_e);
        bhh_row_add(rows, BHH_R_GUIDE, "GUIDE PATH", t, "GUIDE");
    }
    if (bhh_has(c, BHH_R_DISKCLOCK) && f->has_disk && f->sim_s >= 0.) {
        bhh_fmt_dur(t, sizeof t, f->sim_s);
        bhh_row_add(rows, BHH_R_DISKCLOCK, "DISK MODEL TIME", t, "MODEL");
    }
    if (bhh_has(c, BHH_R_SEED) && f->seed_set) {
        snprintf(t, sizeof t, "%08lX", f->seed & 0xfffffffful);
        bhh_row_add(rows, BHH_R_SEED, "SEED", t, NULL);
    }
    if (bhh_has(c, BHH_R_RENDER) && f->render_w > 0) {
        if (f->has_fps) snprintf(t, sizeof t, "%dX%d  %.0f FPS", f->render_w, f->render_h, f->fps);
        else snprintf(t, sizeof t, "%dX%d", f->render_w, f->render_h);
        bhh_row_add(rows, BHH_R_RENDER, "RENDER", t, NULL);
    }
}

/* Sizes in units of u (1 at a 1080 frame), with a floor for small frames. */
static inline float bhh_px(const bhh_layout *l, float units, float floor_px)
{
    return roundf(fmaxf(units * l->u, floor_px));
}
/* The catalog's confidence of a mass as the readouts word it. */
static inline const char *bhh_mass_basis(const char *basis)
{
    if (!strcmp(basis, "measured")) return "MEASURED";
    if (!strcmp(basis, "disputed")) return "DISPUTED";
    if (!strcmp(basis, "illustrative")) return "ILLUSTRATIVE";
    if (!strcmp(basis, "interpolated")) return "INTERPOLATED";
    return "ESTIMATE";
}

/* Object name, mass and what the scene says about itself. */
static inline void bhh_title_block(bhh_layout *l, const bhh_cfg *c, const bhh_view *v, float maxw)
{
    const bho_fields *f = v->f;
    float big = bhh_px(l, 20, 9), small = bhh_px(l, 13, 7), y = 0;
    char t[64], m[32];
    /* the chronograph shows the mass as a data cell */
    int mass = bhh_has(c, BHH_R_MASS) && f->mass > 0. && !(c->style == BHH_CHRONO && v->camera);
    bhh_begin(l, BHH_TL);
    if (bhh_has(c, BHH_R_OBJECT) || mass) {
        t[0] = 0;
        if (bhh_has(c, BHH_R_OBJECT))
            snprintf(t, sizeof t, "%s", f->obj_name[0] ? f->obj_name : f->obj_class);
        if (mass) {
            bhh_fmt_words(m, sizeof m, f->mass);
            size_t n = strlen(t);
            snprintf(t + n, sizeof t - n, "%s%s SUNS", n ? "  " : "", m);
        }
        float cap = big;
        if (t[0]) {
        while (cap > 7 && bhh_text_width(t, cap) > maxw) cap -= 1;
        bhh_text_at(l, 0, y, t, cap, BHH_ACCENT, .95f, 0);
        y += cap * 1.7f;
        }
        if (bhh_has(c, BHH_R_MASS) && f->mass_note[0]) {
            bhh_text_at(l, 0, y, f->mass_note, small, BHH_WHITE, .65f, 0);
            y += small * 1.9f;
            if (f->mass_estimate[0]) {
                bhh_text_at(l, 0, y, f->mass_estimate, small, BHH_WHITE, .65f, 0);
                y += small * 1.9f;
            }
        }
        /* How the printed mass is known: measured, estimate, illustrative. */
        if (mass && f->mass_basis[0]) {
            char basis[32];
            snprintf(basis, sizeof basis, "MASS %s", bhh_mass_basis(f->mass_basis));
            if (c->short_tags && !strcmp(f->mass_basis, "illustrative")) snprintf(basis, sizeof basis, "MASS ILL.");
            bhh_text_at(l, 0, y, basis, small, BHH_WHITE, .65f, 0);
            y += small * 1.9f;
        }
    }
    /* Honest labels that do not depend on a readout being chosen. */
    const char *lines[2] = {f->phase, strcmp(f->render_style, "voxel") ? f->render_style : ""};
    for (int i = 0; i < 2; i++)
        if (lines[i][0] && (!v->camera || i == 1 || strstr(lines[i], "model"))) {
            bhh_text_at(l, 0, y, lines[i], small, BHH_WHITE, .65f, 0);
            y += small * 1.9f;
        }
    bhh_end(l);
}
static inline void bhh_notes_block(bhh_layout *l, const bhh_view *v, int which)
{
    if (!v->f->notes) return;
    float cap = bhh_px(l, 13, 7), y = 0;
    bhh_begin(l, which ? BHH_BR : BHH_TR);
    for (int i = 0; i < 4; i++) {
        const char *s = v->f->notes[which][i];
        if (!s || !*s) continue;
        bhh_text_at(l, 0, y, s, cap, BHH_WHITE, .75f, which || 1);
        y += cap * 1.9f;
    }
    bhh_end(l);
}
static inline const char *bhh_clock_label(const bhh_cfg *c, const bhh_view *v)
{
    if (c->clock_speed && v->beta > 0.) return "HOVERING ON THIS PATH, WITH PICTURE SPEED";
    return v->kerr ? "HOVERING ON THIS PATH, KERR FRAME" : "HOVERING ALONG THE PATH";
}
/* The cap height at which a line is no wider than `room`; 0 room is no limit. */
static inline float bhh_fit(const char *s, float cap, float room)
{
    while (room > 0.f && cap > 7 && bhh_text_width(s, cap) > room) cap -= 1;
    return cap;
}
/* The lines every clock style carries. Returns the y below them. */
static inline float bhh_clock_notes(bhh_layout *l, const bhh_cfg *c, const bhh_view *v, float x, float y, int align,
                                    float room)
{
    float cap = bhh_px(l, 11, 7);
    const bhh_scene *sc = bhh_sc(v);
    const char *first = sc ? sc->note : "1 S ON SCREEN = 1 S FAR AWAY";
    const char *what = sc ? sc->note_long : bhh_clock_label(c, v);
    y += cap * .8f;
    if (*first) bhh_tag_at(l, x, y, first, bhh_fit(first, cap, room - 1.1f * cap), BHH_WHITE, align);
    y += cap * 2.6f;
    float tw = bhh_tag_at(l, x, y, bhh_tag_name(c, sc ? sc->note_tag : "MODEL"), cap, BHH_WHITE, align);
    float gap = cap * .8f;
    float wx = align == 0 ? x + tw + gap : align == 1 ? x - tw - gap : x, wy = align == 2 ? y + cap * 2.f : y;
    /* A note too long for one line says where it breaks. */
    const char *rest = strchr(what, '\n');
    char line[48];
    snprintf(line, sizeof line, "%.*s", rest ? (int)(rest - what) : (int)strlen(what), what);
    bhh_text_at(l, wx, wy, line, bhh_fit(line, cap, room), BHH_WHITE, .65f, align);
    if (rest) bhh_text_at(l, wx, wy + cap * 1.6f, rest + 1, bhh_fit(rest + 1, cap, room), BHH_WHITE, .65f, align);
    return y + cap * (align == 2 ? 3.2f : 1.4f) + (rest ? cap * 1.6f : 0.f);
}
static inline void bhh_dial_block(bhh_layout *l, const bhh_cfg *c, const bhh_view *v)
{
    char ship[24], far_t[32], far_s[24], gap[24];
    float rad = bhh_px(l, 150, 62), k = rad / 150.f;
    const bhh_scene *sc = bhh_sc(v);
    float outer = (float)fmod(v->far_s, 60.) * 6.f, inner = (float)fmod(v->ship_s, 60.) * 6.f;
    if (sc) {
        snprintf(ship, sizeof ship, "%s", sc->clock);
        snprintf(far_t, sizeof far_t, "%s", sc->clock_sub);
        snprintf(gap, sizeof gap, "%s", sc->clock_gap);
        outer = inner = sc->progress > 0.f ? 360.f * sc->progress : 0.f;
    } else {
        bhh_fmt_clock(ship, sizeof ship, v->ship_s);
        bhh_fmt_clock(far_s, sizeof far_s, v->far_s);
        snprintf(far_t, sizeof far_t, "FAR  %s", far_s);
        double lag = round(fmax(0., v->far_s - v->ship_s) * 10.) / 10.;
        snprintf(gap, sizeof gap, "%.1f S", lag > 0. ? -lag : 0.);
    }
    bhh_begin(l, BHH_BL);
    bhh_arc(l, 0, 0, rad, 0, 360, fmaxf(1.f, 1.5f * k), BHH_ACCENT, .25f);
    for (int i = 0; i < 60; i++) {
        float a = (float)((i * 6 - 90) * BHH_PI / 180.), r0 = rad - (i % 5 ? 5.f : 10.f) * k;
        bhh_line(l, r0 * cosf(a), r0 * sinf(a), rad * cosf(a), rad * sinf(a), fmaxf(1.f, 1.3f * k), BHH_ACCENT, .45f);
    }
    bhh_arc(l, 0, 0, rad + 11 * k, -90, -90 + outer, 2 * k, BHH_WHITE, .7f);
    bhh_arc(l, 0, 0, rad - 20 * k, -90, -90 + inner, 4 * k, BHH_ACCENT, 1.f);
    bhh_text_at(l, 0, -58 * k, sc ? sc->clock_label : "SHIP CLOCK", fmaxf(7.f, 12 * k), BHH_ACCENT, .7f, 2);
    float cap = 36 * k;
    while (cap > 7 && bhh_text_width(ship, cap) > 1.6f * rad) cap -= 1;
    bhh_text_at(l, 0, -32 * k, ship, cap, BHH_ACCENT, .98f, 2);
    /* Lower in the circle the room narrows: the words shrink to stay inside. */
    float far_cap = fmaxf(7.f, 17 * k), gap_cap = fmaxf(7.f, 15 * k);
    while (far_cap > 7 && bhh_text_width(far_t, far_cap) > 1.4f * rad) far_cap -= 1;
    while (gap_cap > 7 && bhh_text_width(gap, gap_cap) > 1.2f * rad) gap_cap -= 1;
    bhh_text_at(l, 0, 20 * k, far_t, far_cap, BHH_WHITE, .8f, 2);
    bhh_text_at(l, 0, 52 * k, gap, gap_cap, BHH_ACCENT, .9f, 2);
    float side = 1.4f * rad, note = bhh_px(l, 11, 7);
    bhh_clock_notes(l, c, v, 0, rad + 16 * k, 2, 2.f * side);
    /* The dial is placed by its face, not by what is drawn this frame: the
     * sweeping arc, the figures and the words must not move it. Room for two
     * lines of the long note is always kept. */
    bhh_block *b = bhh_end(l);
    if (b) {
        b->x = -side; b->w = 2.f * side;
        b->y = -(rad + 12 * k);
        b->h = rad + 16 * k + note * 8.2f - b->y;
    }
}
static inline void bhh_clock_stack(bhh_layout *l, const bhh_cfg *c, const bhh_view *v, float big_u, int anchor)
{
    char ship[24], far_s[24], gap[48];
    float big = bhh_px(l, big_u, 11), mid = bhh_px(l, big_u * .62f, 9), lab = bhh_px(l, 16, 7);
    const bhh_scene *sc = bhh_sc(v);
    bhh_begin(l, anchor);
    float x = lab * 7.f;
    if (sc) {
        float yy = lab * 1.8f + big * 1.35f;
        bhh_text_at(l, 0, 0, sc->clock_label, lab, BHH_ACCENT, .75f, 0);
        bhh_text_at(l, 0, lab * 1.8f, sc->clock, big, BHH_ACCENT, .98f, 0);
        bhh_text_at(l, 0, yy, sc->clock_sub, mid, BHH_WHITE, .8f, 0);
        yy += mid * 1.45f;
        bhh_text_at(l, 0, yy, sc->clock_gap, lab, BHH_ACCENT, .95f, 0);
        bhh_clock_notes(l, c, v, 0, yy + lab * 1.4f, 0, 0.f);
        bhh_end(l);
        return;
    }
    bhh_fmt_clock(ship, sizeof ship, v->ship_s);
    bhh_fmt_clock(far_s, sizeof far_s, v->far_s);
    snprintf(gap, sizeof gap, "SHIP IS %.1f S BEHIND", fmax(0., v->far_s - v->ship_s));
    bhh_text_at(l, 0, big - lab, "SHIP", lab, BHH_ACCENT, .75f, 0);
    bhh_text_at(l, x, 0, ship, big, BHH_ACCENT, .98f, 0);
    float y = big * 1.35f;
    bhh_text_at(l, 0, y + mid - lab, "FAR", lab, BHH_WHITE, .65f, 0);
    bhh_text_at(l, x, y, far_s, mid, BHH_WHITE, .8f, 0);
    y += mid * 1.45f;
    bhh_text_at(l, 0, y, gap, lab, BHH_ACCENT, .95f, 0);
    bhh_clock_notes(l, c, v, 0, y + lab * 1.4f, 0, 0.f);
    bhh_end(l);
}
/* The first two marks describe a nonrotating hole. For spin, use only
 * the signed orbit's ISCO when it falls inside the ruler. */
static inline int bhh_landmark(const bho_fields *f, int i, double *radius, const char **name)
{
    if (!f->has_spin || f->spin == 0.f || i > 2) return 1;
    if (i < 2 || f->isco_rs <= 1.f) return 0;
    *radius = f->isco_rs;
    *name = "ISCO";
    return 1;
}
/* Log scale of the range arc and rail: 0 at 1 r_s, 1 at 50 r_s. */
static inline float bhh_range(double r)
{
    double t = log(fmax(r, 1.)) / log(50.);
    return (float)(t > 1. ? 1. : t);
}
static inline void bhh_distance_block(bhh_layout *l, const bhh_cfg *c, const bhh_view *v, int anchor, int align)
{
    char rs[24], far_d[48];
    float lab = bhh_px(l, 13, 7), big = bhh_px(l, 40, 14), mid = bhh_px(l, 15, 8);
    const bhh_scene *sc = bhh_sc(v);
    if (sc) {
        snprintf(rs, sizeof rs, "%s", sc->dist);
        snprintf(far_d, sizeof far_d, "%s", sc->dist_sub);
    } else {
        snprintf(rs, sizeof rs, v->r < 100. ? "%.2f RS" : "%.0f RS", v->r);
        bhh_distance_words(far_d, sizeof far_d, c, v);
    }
    bhh_begin(l, anchor);
    bhh_text_at(l, 0, 0, sc ? sc->dist_label : "DISTANCE FROM CENTER", lab, BHH_WHITE, .65f, align);
    float y = lab * 1.8f;
    bhh_text_at(l, 0, y, rs, big, BHH_ACCENT, .98f, align);
    y += big * 1.3f;
    if (far_d[0]) {
        bhh_text_at(l, 0, y, far_d, mid, BHH_ACCENT, .8f, align);
        y += mid * 2.f;
    }
    char wide[72];
    bhh_width_words(wide, sizeof wide, c, v);
    if (wide[0]) {
        bhh_text_at(l, 0, y, bhh_width_label(v), lab, BHH_WHITE, .65f, align);
        y += lab * 1.8f;
        bhh_text_at(l, 0, y, wide, mid, BHH_ACCENT, .8f, align);
        y += mid * 2.f;
    }
    float tc = bhh_px(l, 11, 7);
    char tag[24];
    snprintf(tag, sizeof tag, "%s POSITION", bhh_tag_name(c, sc ? sc->dist_tag : "VIEW"));
    bhh_tag_at(l, 0, y + tc * .3f, tag, tc, BHH_WHITE, align);
    bhh_end(l);
}
/* Label and value rows. align 1: right aligned, the value at the right edge. */
static inline void bhh_rows_block(bhh_layout *l, const bhh_cfg *c, const bhh_row *r, int n, int anchor, int align,
                                  float maxw)
{
    float val = bhh_px(l, 26, 10), lab = bhh_px(l, 13, 7), tc = bhh_px(l, 10, 7), y = 0;
    float gap = lab * 1.2f, vw = 0, lw = 0, tw = 0;
    for (int i = 0; i < n; i++) {
        vw = fmaxf(vw, bhh_text_width(r[i].value, val));
        lw = fmaxf(lw, bhh_text_width(r[i].label, lab));
        if (r[i].tag) tw = fmaxf(tw, bhh_text_width(bhh_tag_name(c, r[i].tag), tc) + 1.1f * tc);
    }
    /* Too wide for one line: label and tag above the value. */
    int stacked = tw + lw + vw + 2.f * gap > maxw;
    bhh_begin(l, anchor);
    for (int i = 0; i < n; i++) {
        const char *tag = bhh_tag_name(c, r[i].tag);
        if (stacked) {
            float x = 0;
            if (align == 0) {
                if (tag) x = bhh_tag_at(l, 0, y + tc * .6f, tag, tc, BHH_WHITE, 0) + gap * .6f;
                bhh_text_at(l, x, y + tc * .6f, r[i].label, lab, BHH_WHITE, .65f, 0);
            } else {
                if (tag) x = bhh_tag_at(l, 0, y + tc * .6f, tag, tc, BHH_WHITE, 1) + gap * .6f;
                bhh_text_at(l, -x, y + tc * .6f, r[i].label, lab, BHH_WHITE, .65f, 1);
            }
            y += tc * .6f + lab * 1.6f;
            bhh_text_at(l, 0, y, r[i].value, val, BHH_ACCENT, .98f, align);
            y += val * 1.45f;
        } else {
            float mid = y + .5f * (val - lab);
            if (align == 1) {
                bhh_text_at(l, 0, y, r[i].value, val, BHH_ACCENT, .98f, 1);
                bhh_text_at(l, -vw - gap, mid, r[i].label, lab, BHH_WHITE, .65f, 1);
                if (tag) bhh_tag_at(l, -vw - lw - 2.f * gap, mid, tag, tc, BHH_WHITE, 1);
            } else {
                if (tag) bhh_tag_at(l, 0, mid, tag, tc, BHH_WHITE, 0);
                bhh_text_at(l, tw + (tw > 0 ? gap : 0), mid, r[i].label, lab, BHH_WHITE, .65f, 0);
                bhh_text_at(l, tw + (tw > 0 ? gap : 0) + lw + gap, y, r[i].value, val, BHH_ACCENT, .98f, 0);
            }
            y += val * 1.75f;
        }
    }
    bhh_end(l);
}
/* Chronograph data cells: two columns of label over value. */
static inline void bhh_cells_block(bhh_layout *l, const bhh_cfg *c, const bhh_row *r, int n, int anchor, int cols,
                                   float maxw)
{
    float val = bhh_px(l, 36, 11), lab = bhh_px(l, 15, 7);
    float cw = fmaxf(bhh_px(l, 260, 90), 0);
    for (int i = 0; i < n; i++) {
        char s[96];
        snprintf(s, sizeof s, "%s [%s]", r[i].label, r[i].tag ? bhh_tag_name(c, r[i].tag) : "");
        cw = fmaxf(cw, fmaxf(bhh_text_width(r[i].value, val), bhh_text_width(s, lab)) + lab * 1.5f);
    }
    if (cols > 1 && cw * cols > maxw) cols = 1;
    if (cw > maxw) { /* long values shrink rather than meet the other column */
        val *= maxw / cw; lab *= maxw / cw; cw = maxw;
    }
    float ch = lab * 1.7f + val * 1.6f;
    bhh_begin(l, anchor);
    for (int i = 0; i < n; i++) {
        int right = anchor == BHH_BR || anchor == BHH_TR;
        float x = (float)(i % cols) * cw * (right ? -1.f : 1.f), y = (float)(i / cols) * ch;
        char s[96];
        if (r[i].tag) snprintf(s, sizeof s, "%s (%s)", r[i].label, bhh_tag_name(c, r[i].tag));
        else snprintf(s, sizeof s, "%s", r[i].label);
        float lw = cw - lab * 1.5f;
        bhh_line(l, x, y, x + (right ? -lw : lw), y, fmaxf(1.f, 1.2f * l->u), BHH_ACCENT, .45f);
        bhh_text_at(l, x, y + lab * .6f, s, lab, BHH_WHITE, .65f, right);
        bhh_text_at(l, x, y + lab * 2.2f, r[i].value, val, BHH_ACCENT, .98f, right);
    }
    bhh_end(l);
}
static inline double bhh_what_if_radius(const bhh_cfg *c, double t)
{
    static const double tour[3] = {1.5, 1.1, 1.01};
    if (c->what_if < 0.) return tour[(long long)floor(fmax(0., t) / 8.) % 3];
    return c->what_if;
}
/* Selected values before layout drops rows to fit the screen. */
static inline void bhh_snapshot(char *out, size_t size, const bhh_cfg *c, const bhh_view *v)
{
    const bho_fields *f = v->f;
    const bhh_scene *sc = bhh_sc(v);
    bhh_rows rows;
    bhh_compose_rows(&rows, c, v);
    size_t at = 0;
    int index = 0;
    char value[160];
    if (!size) return;
    out[0] = 0;
#define BHH_SAY(label, text, basis) do { \
    if (at < size && *(text)) at += (size_t)snprintf(out + at, size - at, "hud%d\t%s|%s|%s\n", \
        index++, label, text, basis); \
} while (0)
    if (bhh_has(c, BHH_R_OBJECT)) BHH_SAY("OBJECT", f->obj_name, "");
    if (bhh_has(c, BHH_R_MASS)) {
        if (f->mass > 0.) {
            snprintf(value, sizeof value, "%.9g", f->mass);
            BHH_SAY("MASS", value, f->mass_basis);
        } else {
            BHH_SAY("MASS", f->mass_note, "");
            if (f->mass_estimate[0]) {
                snprintf(value, sizeof value, "%s SUNS", f->mass_estimate);
                BHH_SAY("MASS", value, "est");
            }
        }
    }
    if (bhh_has(c, BHH_R_CLOCKS)) {
        if (sc && sc->clock[0]) {
            snprintf(value, sizeof value, "%s %s %s %s", sc->clock, sc->clock_sub, sc->clock_gap, sc->note_long);
            BHH_SAY(sc->clock_label, value, sc->note_tag ? sc->note_tag : "");
        } else if (!sc && v->camera && v->r > 1.) {
            snprintf(value, sizeof value, "%.1f", v->ship_s);
            BHH_SAY("SHIP CLOCK", value, bhh_clock_label(c, v));
            snprintf(value, sizeof value, "%.1f", v->far_s);
            BHH_SAY("FAR CLOCK", value, "VIEW");
        }
    }
    if (bhh_has(c, BHH_R_DISTANCE) && (sc ? sc->dist[0] : v->camera && v->r > 0.)) {
        if (sc) snprintf(value, sizeof value, "%s %s", sc->dist, sc->dist_sub);
        else {
            char distance[48];
            bhh_distance_words(distance, sizeof distance, c, v);
            snprintf(value, sizeof value, "%.2f RS %s", v->r, distance);
        }
        BHH_SAY(sc ? sc->dist_label : "DISTANCE FROM CENTER", value, sc && sc->dist_tag ? sc->dist_tag : "VIEW");
        bhh_width_words(value, sizeof value, c, v);
        BHH_SAY(bhh_width_label(v), value, "CALCULATED");
    }
    for (int i = 0; i < rows.n; i++) {
        const bhh_row *r = &rows.r[i];
        BHH_SAY(r->label, r->value, r->id == BHH_R_SPIN && f->spin_basis[0] ? f->spin_basis : r->tag ? r->tag : "");
    }
    double r = bhh_what_if_radius(c, v->t);
    if (!sc && v->camera && v->r > 1. && r > 1.) {
        double lapse = v->kerr ? bhh_kerr_lapse(r, v->kerr_spin, v->kerr_mu) : bhh_lapse(r);
        snprintf(value, sizeof value, "%.3f AT %.2f RS", lapse, r);
        BHH_SAY("HOVERING CLOCK RATE", value, "WHAT IF");
    }
#undef BHH_SAY
}
static inline void bhh_what_if_block(bhh_layout *l, const bhh_cfg *c, const bhh_view *v, int anchor, int align)
{
    double r = bhh_what_if_radius(c, v->t);
    if (!(r > 1.) || !v->camera) return;
    float cap = bhh_px(l, 16, 8), tc = bhh_px(l, 11, 7);
    char t[64], tag[32];
    snprintf(tag, sizeof tag, "%s - NOT THIS VIEW", bhh_tag_name(c, "WHAT IF"));
    bhh_begin(l, anchor);
    bhh_tag_at(l, 0, 0, tag, tc, BHH_VIOLET, align);
    snprintf(t, sizeof t, "IF YOU WERE CLOSER, AT %.2f RS", r);
    bhh_text_at(l, 0, tc * 2.6f, t, bhh_px(l, 13, 7), BHH_VIOLET, .9f, align);
    double lapse = v->kerr ? bhh_kerr_lapse(r, v->kerr_spin, v->kerr_mu) : bhh_lapse(r);
    snprintf(t, sizeof t, "A HOVERING CLOCK RUNS AT %.3f", lapse);
    bhh_text_at(l, 0, tc * 2.6f + cap * 1.6f, t, cap, BHH_VIOLET, 1.f, align);
    bhh_end(l);
}

static inline int bhh_overlap(const bhh_block *a, const bhh_block *b, float gap)
{
    return a->x < b->x + b->w + gap && b->x < a->x + a->w + gap &&
           a->y < b->y + b->h + gap && b->y < a->y + a->h + gap;
}
/* Place the anchored blocks: top anchors grow downward, bottom anchors upward.
 * A block that would cross one already placed moves past it. Returns the
 * number of blocks that still do not fit inside the safe area. */
static inline int bhh_place(bhh_layout *l, float w, float h, float reserve)
{
    int bad = 0;
    float gap = 14.f * l->u;
    int placed[BHH_MAX_BLOCKS] = {0};
    for (int i = 0; i < l->nblocks; i++)
        if (l->block[i].anchor == BHH_FIXED) placed[i] = 1;
    /* top blocks first, then bottom ones, so the bottom moves clear of the top */
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < l->nblocks; i++) {
            bhh_block *b = &l->block[i];
            int bottom = b->anchor == BHH_BL || b->anchor == BHH_BR;
            if (placed[i] || bottom != pass) continue;
            float x = b->anchor == BHH_TL || b->anchor == BHH_BL ? l->ml
                    : b->anchor == BHH_TC ? l->ml + .5f * (w - l->ml - l->mr - b->w) : w - l->mr - b->w;
            float y = bottom ? h - l->mb - reserve - b->h : l->mt;
            bhh_move(l, b, x, y);
            for (int tries = 0; tries < BHH_MAX_BLOCKS; tries++) {
                int hit = -1;
                for (int j = 0; j < l->nblocks; j++)
                    if (j != i && placed[j] && l->block[j].anchor != BHH_FIXED && bhh_overlap(b, &l->block[j], gap * .5f)) { hit = j; break; }
                if (hit < 0) break;
                const bhh_block *o = &l->block[hit];
                bhh_move(l, b, b->x, bottom ? o->y - gap - b->h : o->y + o->h + gap);
            }
            placed[i] = 1;
            if (b->x < l->ml - 1.f || b->y < l->mt - 1.f || b->x + b->w > w - l->mr + 1.f || b->y + b->h > h - l->mb + 1.f) bad++;
            for (int j = 0; j < l->nblocks; j++)
                if (j != i && placed[j] && l->block[j].anchor != BHH_FIXED && bhh_overlap(b, &l->block[j], 0)) { bad++; break; }
        }
    return bad;
}
/* The top edge, at y or below, where a box at x of bw x bh crosses no readout
 * block. The scale reference draws its words apart from this layout. y only
 * grows, so each block is passed once at most and the result crosses none. */
static inline float bhh_clear_y(const bhh_layout *l, float x, float y, float bw, float bh, float gap)
{
    for (int tries = 0; tries <= BHH_MAX_BLOCKS; tries++) {
        int hit = -1;
        bhh_block box = {0};
        box.x = x; box.y = y; box.w = bw; box.h = bh;
        for (int i = 0; i < l->nblocks && hit < 0; i++)
            if (l->block[i].anchor != BHH_FIXED && bhh_overlap(&box, &l->block[i], gap)) hit = i;
        if (hit < 0) break;
        y = l->block[hit].y + l->block[hit].h + gap;
    }
    return y;
}
static inline int bhh_hits(const bhh_layout *l, const bhh_block *d)
{
    for (int i = 0; i < l->nblocks; i++)
        if (&l->block[i] != d && l->block[i].anchor != BHH_FIXED && bhh_overlap(d, &l->block[i], 4.f * l->u)) return 1;
    return 0;
}
/* Decorations go where the text leaves room, or not at all. */
static inline void bhh_discard(bhh_layout *l)
{
    bhh_block *b = &l->block[l->nblocks - 1];
    l->n = b->first; l->ntexts = b->text_first; l->nblocks--;
}
/* One arc of `a0` degrees either side of level; 0 when it would cross text. */
static inline int bhh_range_arc_at(bhh_layout *l, const bhh_view *v, float w, float h, float a0)
{
    int tall = h > w;
    float rad = tall ? .44f * w : .36f * h, k = rad / 390.f;
    float cx = tall ? w - l->mr - rad - 130.f * k : w - l->mr - rad - 90.f * l->u - 20.f * k;
    float cy = .5f * h, a1 = -a0;
    static const struct { double r; const char *n; } mark[] = {
        {1.0, "HORIZON"}, {1.5, "PHOTON"}, {3.0, "ISCO"}, {10., "10"}, {50., "50 RS"}};
    const bhh_scene *sc = bhh_sc(v);
    bhh_begin(l, BHH_FIXED);
    bhh_arc(l, cx, cy, rad, a0, a1, fmaxf(1.f, 1.5f * l->u), BHH_ACCENT, .4f);
    float at = a0 + (a1 - a0) * (sc ? sc->progress : bhh_range(v->r));
    bhh_arc(l, cx, cy, rad, a0, at, fmaxf(2.f, 4.f * l->u), BHH_ACCENT, 1.f);
    for (int i = 0; i < (sc ? 2 : 5); i++) {
        double radius = mark[i].r;
        const char *name = sc ? (i ? sc->arc_to : sc->arc_from) : mark[i].n;
        if (!sc && !bhh_landmark(v->f, i, &radius, &name)) continue;
        float a = (a0 + (a1 - a0) * (sc ? (float)i : bhh_range(radius))) * (float)(BHH_PI / 180.), cs = cosf(a), sn = sinf(a);
        float d = 9.f * l->u, cap = bhh_px(l, 11, 7);
        bhh_line(l, cx + (rad - d) * cs, cy + (rad - d) * sn, cx + (rad + d) * cs, cy + (rad + d) * sn,
                 fmaxf(1.f, 2.f * l->u), BHH_WHITE, .6f);
        bhh_text_at(l, cx + (rad + 2.2f * d) * cs, cy + (rad + 2.2f * d) * sn - .5f * cap, name, cap, BHH_WHITE, .6f, 0);
    }
    float a = at * (float)(BHH_PI / 180.), px = cx + rad * cosf(a), py = cy + rad * sinf(a);
    bhh_line(l, px, py, px + .01f, py, 18.f * l->u, BHH_ACCENT, 1.f);
    bhh_arc(l, px, py, 17.f * l->u, 0, 360, fmaxf(1.f, 2.f * l->u), BHH_ACCENT, .7f);
    bhh_block *b = bhh_end(l);
    if (b && (bhh_hits(l, b) || b->x + b->w > w - l->mr + 1.f)) {
        bhh_discard(l);
        return 0;
    }
    return 1;
}
/* The arc gets shorter before it is given up: the distance block above it grows
 * with the hole's width. */
static inline void bhh_range_arc(bhh_layout *l, const bhh_view *v, float w, float h)
{
    for (float a0 = h > w ? 40.f : 52.f; a0 >= 28.f; a0 -= 6.f)
        if (bhh_range_arc_at(l, v, w, h, a0)) return;
}
/* The rail: vertical at the right on wide frames, horizontal above the bottom
 * blocks on tall ones. */
static inline void bhh_rail(bhh_layout *l, const bhh_cfg *c, const bhh_view *v, float w, float h)
{
    int tall = h > w;
    static const struct { double r; const char *n; } mark[] = {
        {1.0, "HORIZON 1"}, {1.5, "PHOTON 1.5"}, {3.0, "ISCO 3"}, {10., "10 RS"}, {50., "50 RS"}};
    float cap = bhh_px(l, 11, 7), wt = fmaxf(1.f, 1.5f * l->u);
    double what = bhh_what_if_radius(c, v->t);
    float top = l->mt + 20.f * l->u, bot = h - l->mb - 20.f * l->u;
    float lo = l->ml, hi = w - l->mr, y = h - l->mb;
    if (tall)
        for (int i = 0; i < l->nblocks; i++)
            if (l->block[i].anchor == BHH_BL || l->block[i].anchor == BHH_BR) y = fminf(y, l->block[i].y);
    y -= 60.f * l->u;
    float x = w - l->mr - 24.f * l->u;
    if (!tall) {
        /* between whatever sits at the top right and the bottom right */
        for (int i = 0; i < l->nblocks; i++) {
            const bhh_block *o = &l->block[i];
            if (o->anchor == BHH_TR) top = fmaxf(top, o->y + o->h + 30.f * l->u);
            if (o->anchor == BHH_BR) bot = fminf(bot, o->y - 30.f * l->u);
        }
        if (bot - top < 300.f * l->u) return;
    }
    bhh_begin(l, BHH_FIXED);
#define BHH_RX(t) (tall ? lo + (hi - lo) * (t) : x)
#define BHH_RY(t) (tall ? y : bot - (bot - top) * (t))
    bhh_line(l, BHH_RX(0), BHH_RY(0), BHH_RX(1), BHH_RY(1), wt, BHH_ACCENT, .45f);
    const bhh_scene *sc = bhh_sc(v);
    float at = sc ? sc->progress : bhh_range(v->r);
    bhh_line(l, BHH_RX(0), BHH_RY(0), BHH_RX(at), BHH_RY(at), fmaxf(2.f, 5.f * l->u), BHH_ACCENT, 1.f);
    for (int i = 0; i < (sc ? 2 : 5); i++) {
        double radius = mark[i].r;
        const char *name = sc ? (i ? sc->arc_to : sc->arc_from) : mark[i].n;
        if (!sc && !bhh_landmark(v->f, i, &radius, &name)) continue;
        float t = sc ? (float)i : bhh_range(radius), d = 14.f * l->u, px = BHH_RX(t), py = BHH_RY(t);
        if (tall) {
            /* the two inner marks are close: stagger their names */
            bhh_line(l, px, py - d, px, py + d, wt, BHH_WHITE, .7f);
            bhh_text_at(l, px, py + d + cap * (i == 1 ? 2.2f : .6f), name, cap, BHH_WHITE, .65f, sc ? i : i <= 1 ? 0 : i == 4 ? 1 : 2);
        } else {
            bhh_line(l, px - d, py, px + d, py, wt, BHH_WHITE, .7f);
            bhh_text_at(l, px - 2.f * d, py - .5f * cap, name, cap, BHH_WHITE, .65f, 1);
        }
    }
    float px = BHH_RX(at), py = BHH_RY(at), d = 10.f * l->u;
    if (tall) {
        bhh_line(l, px, py - 3 * l->u, px - d, py - 2 * d, wt * 1.6f, BHH_ACCENT, 1.f);
        bhh_line(l, px - d, py - 2 * d, px + d, py - 2 * d, wt * 1.6f, BHH_ACCENT, 1.f);
        bhh_line(l, px + d, py - 2 * d, px, py - 3 * l->u, wt * 1.6f, BHH_ACCENT, 1.f);
    } else {
        bhh_line(l, px - 3 * l->u, py, px - 2 * d, py - d, wt * 1.6f, BHH_ACCENT, 1.f);
        bhh_line(l, px - 2 * d, py - d, px - 2 * d, py + d, wt * 1.6f, BHH_ACCENT, 1.f);
        bhh_line(l, px - 2 * d, py + d, px - 3 * l->u, py, wt * 1.6f, BHH_ACCENT, 1.f);
    }
    if (what > 1.) {
        float t = bhh_range(what);
        bhh_arc(l, BHH_RX(t), BHH_RY(t), 9.f * l->u, 0, 360, wt * 1.4f, BHH_VIOLET, 1.f);
    }
#undef BHH_RX
#undef BHH_RY
    bhh_block *b = bhh_end(l);
    if (b && bhh_hits(l, b)) bhh_discard(l);
}

/* One composition with `nrows` value rows. Returns blocks that do not fit. */
static inline int bhh_compose(bhh_layout *l, const bhh_cfg *c, const bhh_view *v, const bhh_rows *rows,
                              int nrows, int drop, int w, int h)
{
    int tall = h > w;
    l->n = l->nblocks = l->ntexts = 0;
    float half = (float)w - l->ml - l->mr, third = tall ? half : .36f * w;
    int cam = v->camera && v->r > 1.;
    const bhh_scene *sc = bhh_sc(v);
    int clocks = (sc ? sc->clock[0] != 0 : cam) && bhh_has(c, BHH_R_CLOCKS);
    int dist = (sc ? sc->dist[0] != 0 : v->camera && v->r > 0.) && bhh_has(c, BHH_R_DISTANCE);
    int pos = c->position;
    int moved = pos >= BHH_P_LEFT;
    bhh_title_block(l, c, v, third);
    int top_a = pos == BHH_P_RIGHT ? BHH_TR : BHH_TL, bot_a = pos == BHH_P_RIGHT ? BHH_BR : BHH_BL;

    if (c->style == BHH_MINIMAL) {
        float cap = bhh_px(l, 22, 9), tc = bhh_px(l, 11, 7), y = 0;
        char t[96], s[24], fr[24], wide[72];
        int anchor = moved ? (pos == BHH_P_TOP ? BHH_TL : bot_a) : BHH_BL;
        bhh_begin(l, anchor);
        if (dist) {
            if (sc) snprintf(t, sizeof t, "%s %s  (%s)", sc->dist_label, sc->dist, bhh_tag_name(c, sc->dist_tag));
            else snprintf(t, sizeof t, "%.2f RS FROM CENTER  (%s)", v->r, bhh_tag_name(c, "VIEW"));
            bhh_text_at(l, 0, y, t, cap, BHH_ACCENT, .95f, 0);
            y += cap * 1.6f;
            if (sc && sc->dist_sub[0]) {
                bhh_text_at(l, 0, y, sc->dist_sub, tc, BHH_WHITE, .85f, 0);
                y += tc * 1.8f;
            }
            bhh_width_words(wide, sizeof wide, c, v);
            if (wide[0]) {
                snprintf(t, sizeof t, "%s %s", bhh_width_label(v), wide);
                bhh_text_at(l, 0, y, t, tc, BHH_WHITE, .65f, 0);
                y += tc * 1.8f;
            }
        }
        if (clocks && sc) {
            snprintf(t, sizeof t, "%s %s", sc->clock_label, sc->clock);
            bhh_text_at(l, 0, y, t, cap, BHH_ACCENT, .95f, 0);
            y += cap * 1.6f;
            const char *rest = strchr(sc->note_long, '\n');
            if (rest) {
                snprintf(t, sizeof t, "%.*s", (int)(rest - sc->note_long), sc->note_long);
                bhh_text_at(l, 0, y, t, tc, BHH_WHITE, .65f, 0);
                y += tc * 1.6f;
            }
            snprintf(t, sizeof t, "%s (%s)", rest ? rest + 1 : sc->note_long, bhh_tag_name(c, sc->note_tag));
            bhh_text_at(l, 0, y, t, tc, BHH_WHITE, .65f, 0);
        } else if (clocks) {
            bhh_fmt_clock(s, sizeof s, v->ship_s);
            bhh_fmt_clock(fr, sizeof fr, v->far_s);
            snprintf(t, sizeof t, "SHIP %s  FAR %s", s, fr);
            bhh_text_at(l, 0, y, t, cap, BHH_ACCENT, .95f, 0);
            y += cap * 1.6f;
            snprintf(t, sizeof t, "1 S ON SCREEN = 1 S FAR AWAY");
            bhh_text_at(l, 0, y, t, tc, BHH_WHITE, .65f, 0);
            y += tc * 1.8f;
            snprintf(t, sizeof t, "%s (%s)", bhh_clock_label(c, v), bhh_tag_name(c, "MODEL"));
            bhh_text_at(l, 0, y, t, tc, BHH_WHITE, .65f, 0);
        }
        bhh_end(l);
        if (nrows) bhh_rows_block(l, c, rows->r, nrows, anchor, anchor == BHH_BR, third);
    } else if (c->style == BHH_ORBIT) {
        if (dist) bhh_distance_block(l, c, v, moved ? (pos == BHH_P_BOTTOM ? BHH_BR : top_a) : BHH_TR, moved && pos == BHH_P_LEFT ? 0 : 1);
        if (clocks) bhh_dial_block(l, c, v);
        if (clocks && moved) l->block[l->nblocks - 1].anchor = pos == BHH_P_TOP ? BHH_TR : bot_a;
        if (nrows) {
            int a = moved ? (pos == BHH_P_TOP ? BHH_TL : pos == BHH_P_LEFT ? BHH_BL : BHH_BR) : BHH_BR;
            static bhh_row live[BHH_MAX_ROWS], cited[BHH_MAX_ROWS];
            int nl = 0, nc = 0;
            for (int i = 0; i < nrows; i++)
                if (rows->r[i].id == BHH_R_RECORD && !moved) cited[nc++] = rows->r[i];
                else live[nl++] = rows->r[i];
            if (nc) bhh_rows_block(l, c, cited, nc, BHH_TL, 0, third);
            if (nl) bhh_rows_block(l, c, live, nl, a, a == BHH_BR || a == BHH_TR, third);
        }
    } else if (c->style == BHH_RAIL) {
        int ta = moved && pos == BHH_P_RIGHT ? BHH_TR : BHH_TL;
        if (moved && l->nblocks) l->block[0].anchor = pos == BHH_P_BOTTOM ? BHH_BL : ta;
        if (clocks) bhh_clock_stack(l, c, v, tall ? 74.f : 64.f, moved ? (pos == BHH_P_TOP ? BHH_TR : bot_a) : BHH_BL);
        if (dist) bhh_distance_block(l, c, v, moved ? (pos == BHH_P_BOTTOM ? BHH_BR : top_a) : BHH_TR, moved && pos == BHH_P_LEFT ? 0 : 1);
        /* Figures about the object sit under its name, figures about the view
         * under the distance. */
        static bhh_row near_title[BHH_MAX_ROWS], near_range[BHH_MAX_ROWS];
        int nt = 0, nr = 0;
        for (int i = 0; i < nrows; i++) {
            int id = rows->r[i].id;
            if (id == BHH_R_RECORD || id == BHH_R_TIDE || id == BHH_R_LIGHT || id == BHH_R_THRUST || id == BHH_R_SPIN || id == BHH_R_DISKCLOCK)
                near_title[nt++] = rows->r[i];
            else near_range[nr++] = rows->r[i];
        }
        int title_a = moved && pos == BHH_P_BOTTOM ? BHH_BR : ta;
        int range_a = moved ? (pos == BHH_P_BOTTOM ? BHH_BR : top_a) : BHH_TR;
        if (nt) bhh_rows_block(l, c, near_title, nt, title_a, title_a == BHH_TR || title_a == BHH_BR, third);
        if (nr) bhh_rows_block(l, c, near_range, nr, range_a, range_a == BHH_TR || range_a == BHH_BR, third);
    } else { /* chronograph */
        int na = nrows, left_n;
        bhh_row cell[BHH_MAX_ROWS + 4]; /* two distance rows, the rows, the mass */
        int m = 0;
        if (dist) {
            bhh_row *r = &cell[m++];
            r->id = BHH_R_DISTANCE; r->tag = sc ? sc->dist_tag : "VIEW";
            if (sc && sc->dist_sub[0])
                snprintf(r->label, sizeof r->label, "%.24s, %.36s", sc->dist_label, sc->dist_sub);
            else snprintf(r->label, sizeof r->label, "%s", sc ? sc->dist_label : "DISTANCE FROM CENTER");
            if (sc) snprintf(r->value, sizeof r->value, "%s", sc->dist);
            else snprintf(r->value, sizeof r->value, "%.2f RS", v->r);
            char wide[72];
            bhh_width_words(wide, sizeof wide, c, v);
            if (wide[0]) {
                r = &cell[m++];
                r->id = BHH_R_DISTANCE; r->tag = NULL;
                snprintf(r->label, sizeof r->label, "%s", bhh_width_label(v));
                snprintf(r->value, sizeof r->value, "%s", wide);
            }
        }
        for (int i = 0; i < na; i++) cell[m++] = rows->r[i];
        if (bhh_has(c, BHH_R_MASS) && v->f->mass > 0. && v->camera && !sc) {
            bhh_row *r = &cell[m++];
            char words[32];
            r->id = BHH_R_MASS;
            r->tag = !strcmp(v->f->mass_basis, "illustrative") ? "ILLUSTR." :
                     v->f->mass_basis[0] ? bhh_mass_basis(v->f->mass_basis) : NULL;
            snprintf(r->label, sizeof r->label, "MASS");
            bhh_fmt_words(words, sizeof words, v->f->mass);
            snprintf(r->value, sizeof r->value, "%s SUNS", words);
        }
        if (clocks && !tall && !moved && !sc) {
            char s[24], fr[24], t[64];
            float big = bhh_px(l, 76, 16), lab = bhh_px(l, 18, 8);
            bhh_fmt_clock(s, sizeof s, v->ship_s);
            bhh_fmt_clock(fr, sizeof fr, v->far_s);
            bhh_begin(l, BHH_TL);
            bhh_text_at(l, 0, 0, "SHIP", lab, BHH_ACCENT, .8f, 0);
            bhh_text_at(l, 0, lab * 1.8f, s, big, BHH_ACCENT, .98f, 0);
            bhh_end(l);
            bhh_begin(l, BHH_TR);
            bhh_text_at(l, 0, 0, "FAR AWAY", lab, BHH_WHITE, .65f, 1);
            bhh_text_at(l, 0, lab * 1.8f, fr, big, BHH_WHITE, .75f, 1);
            bhh_end(l);
            bhh_begin(l, BHH_TC);
            float bw = .28f * w, frac = v->far_s > 0. ? (float)(v->ship_s / v->far_s) : 1.f;
            bhh_line(l, -.5f * bw, 0, .5f * bw, 0, 4.f * l->u, BHH_WHITE, .55f);
            bhh_line(l, -.5f * bw, 18.f * l->u, -.5f * bw + bw * frac, 18.f * l->u, 4.f * l->u, BHH_ACCENT, 1.f);
            snprintf(t, sizeof t, "GAP %.1f S    RATE %.3f", fmax(0., v->far_s - v->ship_s), bhh_ship_rate(c, v));
            bhh_text_at(l, 0, 40.f * l->u, t, bhh_px(l, 17, 8), BHH_ACCENT, .95f, 2);
            bhh_clock_notes(l, c, v, 0, 40.f * l->u + bhh_px(l, 17, 8) * 1.6f, 2, 0.f);
            bhh_end(l);
        } else if (clocks) {
            bhh_clock_stack(l, c, v, tall ? 100.f : 76.f, moved ? (pos == BHH_P_BOTTOM ? BHH_BL : top_a) : BHH_TC);
        }
        left_n = (m + 1) / 2;
        int cols = tall ? 1 : 2;
        float cell_w = tall ? .5f * ((float)w - l->ml - l->mr) - 24.f * l->u : .42f * w;
        int la = moved ? (pos == BHH_P_TOP ? BHH_TL : bot_a) : BHH_BL;
        int ra = moved ? (pos == BHH_P_TOP ? BHH_TR : pos == BHH_P_LEFT ? BHH_BL : BHH_BR) : BHH_BR;
        if (left_n) bhh_cells_block(l, c, cell, left_n, la, cols, cell_w);
        if (m - left_n) bhh_cells_block(l, c, cell + left_n, m - left_n, ra, cols, cell_w);
    }
    if (sc) {
        /* the scene rows and the dial's note already say what the notes say */
    } else if (!drop) {
        bhh_notes_block(l, v, 0);
        bhh_notes_block(l, v, 1);
    } else if (drop < 2) {
        bhh_notes_block(l, v, 0);
    }
    int what = cam && bhh_what_if_radius(c, v->t) > 1. && drop < 1;
    if (what) {
        int a = pos == BHH_P_LEFT ? BHH_BL : pos == BHH_P_TOP ? BHH_TR : BHH_BR;
        bhh_what_if_block(l, c, v, a, a == BHH_BL ? 0 : 1);
    }
#ifdef _WIN32
    /* A wide dock at one side pushes that corner toward the middle, where the
     * caption and the mark are, so the bottom rows stand above them. */
    int docked = fmaxf(l->ml, l->mr) > .09f * (float)w;
    int bad = bhh_place(l, (float)w, (float)h, tall || docked ? v->reserve : 0.f);
#else
    int bad = bhh_place(l, (float)w, (float)h, 0.f);
#endif
    /* A chosen edge keeps the readouts off the other half of the picture. */
    for (int i = 0; i < l->nblocks; i++) {
        const bhh_block *b = &l->block[i];
        if ((pos == BHH_P_BOTTOM && b->y < .45f * h) || (pos == BHH_P_TOP && b->y + b->h > .55f * h)) bad++;
    }
    if (dist && pos == BHH_P_AUTO) {
        if (c->style == BHH_ORBIT) bhh_range_arc(l, v, (float)w, (float)h);
        else if (c->style == BHH_RAIL) bhh_rail(l, c, v, (float)w, (float)h);
    }
    return bad;
}

/* Lay out the readouts for a frame of w x h pixels. */
static inline void bhh_build(bhh_layout *l, const bhh_cfg *c, const bhh_view *v, int w, int h)
{
    l->n = l->nblocks = l->ntexts = l->dropped_rows = 0;
    if (c->style <= BHH_CLASSIC || c->style >= BHH_STYLES || w < 64 || h < 64) return;
    int tall = h > w, lo = w < h ? w : h;
    float size = c->size > 0.f ? fminf(2.f, fmaxf(.75f, c->size)) : 1.f;
    l->u = (tall ? (float)w / 874.f : (float)h / 1080.f) * size;
    /* TV and desktop overscan, and whatever the platform reports on top. */
    l->ml = fmaxf(bho_margin_edge(lo, BHO_LEFT), roundf(.042f * lo));
    l->mr = fmaxf(bho_margin_edge(lo, BHO_RIGHT), roundf(.042f * lo));
    l->mt = fmaxf(bho_margin_edge(lo, BHO_TOP), roundf(.056f * lo));
    l->mb = fmaxf(bho_margin_edge(lo, BHO_BOTTOM), roundf(.056f * lo));
    /* Everything, the rail and the arc too, ends above what stands at the foot. */
    l->mb = fmaxf(l->mb, bho_margin_edge(lo, BHO_BOTTOM) + fmaxf(0.f, v->reserve));
    static bhh_rows rows;
    bhh_compose_rows(&rows, c, v);
    int n = rows.n;
    /* Drop from the end of the list, then the what-if and notes; if a large
     * size still does not fit, shrink toward the standard size. */
    for (;;) {
        for (int drop = 0; drop <= 2; drop++) {
            for (int k = n; k >= 0; k--) {
                if (drop && k > 0) continue;
                if (!bhh_compose(l, c, v, &rows, k, drop, w, h)) { l->dropped_rows = n - k; goto placed; }
            }
        }
        if (l->u <= 0.34f) break;
        l->u *= .9f;
    }
    if (bhh_compose(l, c, v, &rows, 0, 2, w, h) && bho_host_covered())
        l->n = l->nblocks = l->ntexts = 0; /* yield to the host's controls */
    l->dropped_rows = n;
placed:;
    /* A few pixels of slow drift against burn-in. */
    float dx = roundf(3.f * l->u * (float)sin(v->t / 41.)), dy = roundf(3.f * l->u * (float)cos(v->t / 53.));
    for (int i = 0; i < l->n; i++) {
        l->seg[i].x0 += dx; l->seg[i].x1 += dx; l->seg[i].y0 += dy; l->seg[i].y1 += dy;
    }
    for (int i = 0; i < l->nblocks; i++) { l->block[i].x += dx; l->block[i].y += dy; }
    for (int i = 0; i < l->ntexts; i++) { l->text[i].x += dx; l->text[i].y += dy; }
}

/* ---- color and contrast ------------------------------------------------ */
/* Lift an accent that is too dark to be read on any plate. */
static inline void bhh_readable(float rgb[3])
{
    for (int i = 0; i < 12 && bho_rel_luminance(rgb[0], rgb[1], rgb[2]) < .42f; i++)
        for (int k = 0; k < 3; k++) rgb[k] += (1.f - rgb[k]) * .15f;
}
/* Opacity of the dark backing needed for ink of luminance `ink` to reach 4.5:1
 * over a background of relative luminance `bg` (the brightest part behind the
 * text). Blending happens on encoded values, hence the gamma. */
static inline float bhh_plate_alpha(float ink, float bg)
{
    float limit = (ink + .05f) / 4.5f - .05f;
    if (bg <= limit || bg <= 0.f) return 0.f;
    float a = 1.f - powf(fmaxf(limit, 0.f) / bg, 1.f / 2.2f);
    return a > .7f ? .7f : a;
}
#endif /* BH_HUD_H */
