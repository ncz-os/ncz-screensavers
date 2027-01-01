/* SPDX-License-Identifier: Apache-2.0 */
/* The galaxy zoom at true scale: one powers-of-ten dive from a whole galaxy to
 * its hole. Sagittarius A* is built in; data/blackhole-dive.tsv adds others. Every length is in meters and is measured, defined or
 * computed; docs/design/galaxy-truescale/DESIGN.md lists the sources. Shapes
 * of the galaxy and the placing of single stars are illustrative.
 *
 * The camera follows the width of the view (the shorter side of the screen,
 * measured at the black hole) on a logarithmic path. No layer ever sees the
 * full range in one coordinate: each one is drawn in units of its own size. */
#ifndef BH_TRUESCALE_H
#define BH_TRUESCALE_H
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define BHTS_AU 1.495978707e11            /* IAU 2012, exact */
#define BHTS_LY 9.4607304725808e15        /* Julian year x c */
#define BHTS_LIGHT_DAY (BHTS_LY / 365.25)
#define BHTS_PC (648000. / 3.14159265358979323846 * BHTS_AU)
/* Sagittarius A*: mass and distance, GRAVITY Collaboration 2022. */
#define BHTS_SGRA_MSUN 4.297e6
#define BHTS_SGRA_PC 8277.
#define BHTS_SGRA_RS_M (2953.250076 * BHTS_SGRA_MSUN) /* Schwarzschild radius */
#define BHTS_HORIZON_M (2. * BHTS_SGRA_RS_M)          /* horizon width, no spin */
/* Milky Way stellar disk width (NASA). */
#define BHTS_DISK_M (100000. * BHTS_LY)
/* Orbit of the star S2: 125.058 mas at 8277 pc (GRAVITY 2020, table E.1). */
#define BHTS_S2_A_M (.125058 * BHTS_SGRA_PC * BHTS_AU)
#define BHTS_S2_E .884649
#define BHTS_S2_YEARS 16.0455
#define BHTS_MERCURY_AU .387
#define BHTS_EARTH_AU 1.
#define BHTS_NEPTUNE_AU 30.07

typedef struct {
    double view_m;      /* width of the view at this step */
    double seconds;     /* pause, in seconds of a BHTS_CYCLE long dive */
    const char *title;  /* plain words */
    const char *note;   /* what is measured and what is drawn */
} BhtsStep;

/* One row of data/blackhole-dive.tsv; 0 means not measured. */
typedef struct {
    const char *id, *catalog_id, *label, *host, *companion;
    double host_width_ly, ra_deg, dec_deg, distance_pc, mass_msun, jet_ly;
    double companion_mass_msun, companion_radius_rsun, companion_teff_k;
    double period_days, semimajor_au, eccentricity;
    int stellar, disk;
} BhtsRow;
#include "bh_dive_targets.h"
#define BHTS_ROW_COUNT ((int)(sizeof BHTS_ROWS / sizeof BHTS_ROWS[0]))

#define BHTS_RSUN 6.957e8         /* IAU 2015 nominal solar radius */
#define BHTS_GM_SUN 1.3271244e20  /* IAU 2015 nominal solar mass parameter */
#define BHTS_EARTH_WIDTH_M 1.2756e7 /* NASA: Earth's equatorial diameter */
#define BHTS_STEP_MAX 7

/* A dive to one hole. Built once; the steps hold pointers into it. */
typedef struct BhtsTarget {
    const BhtsRow *row;  /* NULL: Sagittarius A* */
    double rs_m, disk_m; /* Schwarzschild radius; width of the host galaxy */
    double orbit_m;      /* companion's orbit, long half axis; 0 unknown */
    /* From the target to the galaxy's center and to the Sun, on a map seen
     * from above the Milky Way with the center upward from the Sun. */
    double center_u, center_v, sun_u, sun_v;
    int disk;            /* gas falls in: draw the glowing disk */
    int n;
    BhtsStep step[BHTS_STEP_MAX];
    char title[BHTS_STEP_MAX][40], note[BHTS_STEP_MAX][40];
} BhtsTarget;

static const BhtsStep BHTS_SGRA_STEPS[] = {
    {130000. * BHTS_LY, 0., "THE MILKY WAY", "PICTURE IS ILLUSTRATIVE"},
    {35000. * BHTS_LY, 5., "CENTRAL BAR AND BULGE", "BAR ABOUT 33,000 LY LONG"},
    {1600. * BHTS_LY, 5., "THE CENTRAL GAS CLOUDS", "ABOUT 1,300 LY ACROSS"},
    {60. * BHTS_LY, 5., "THE CENTRAL STAR CLUSTER", "STAR PLACES ILLUSTRATIVE"},
    {20. * BHTS_LIGHT_DAY, 6., "A STAR CIRCLING THE HOLE", "STAR S2: A 16-YEAR ORBIT"},
    {100. * BHTS_AU, 6., "OUR SOLAR SYSTEM, FOR SIZE", "ORBITS DRAWN TO SCALE"},
    {8. * BHTS_HORIZON_M, 19., "THE BLACK HOLE SGR A*", "GLOWING GAS ILLUSTRATIVE"},
};

/* A whole number with thousands separators. */
static inline void bhts_group(char *out, size_t n, long long v) {
    if (v >= 1000000) snprintf(out, n, "%lld,%03lld,%03lld", v / 1000000, v / 1000 % 1000, v % 1000);
    else if (v >= 1000) snprintf(out, n, "%lld,%03lld", v / 1000, v % 1000);
    else snprintf(out, n, "%lld", v);
}
/* A measured number at two significant figures. */
static inline void bhts_number(char *out, size_t n, double v) {
    if (v < 1.) snprintf(out, n, "%.2g", v);
    else if (v < 10.) snprintf(out, n, "%.1f", v);
    else {
        double p = pow(10., floor(log10(v)) - 1.);
        bhts_group(out, n, llround(llround(v / p) * p));
    }
}
#define BHTS_CYCLE 100. /* seconds */
/* The camera distance at which the engines still march the hole; farther out
 * its shadow is under half a pixel and they stay here. In r_s. */
#define BHTS_HOLE_FAR 26000.
/* Nor closer than this, where the hot flow's picture was made to be seen from:
 * for a narrower view the lens lengthens instead (bhts_tele). */
#define BHTS_HOLE_NEAR 30.

static inline void bhts_add(BhtsTarget *d, double view_m, double seconds, const char *title, const char *note) {
    if (d->n >= BHTS_STEP_MAX) return;
    int i = d->n++;
    snprintf(d->title[i], sizeof d->title[i], "%s", title);
    snprintf(d->note[i], sizeof d->note[i], "%s", note);
    d->step[i] = (BhtsStep){view_m, seconds, d->title[i], d->note[i]};
}
static inline const BhtsRow *bhts_row(const char *name) {
    for (int i = 0; name && i < BHTS_ROW_COUNT; i++)
        if (!strcmp(name, BHTS_ROWS[i].id) || !strcmp(name, BHTS_ROWS[i].catalog_id)) return &BHTS_ROWS[i];
    return NULL;
}
/* ICRS position to galactic longitude and latitude, in radians (the pole and
 * node of the Hipparcos catalogue, volume 1, section 1.5.3). */
static inline void bhts_galactic(double ra_deg, double dec_deg, double *l, double *b) {
    const double d = 3.14159265358979323846 / 180.;
    double ra = ra_deg * d, dec = dec_deg * d, pra = 192.85948 * d, pdec = 27.12825 * d;
    double s = sin(dec) * sin(pdec) + cos(dec) * cos(pdec) * cos(ra - pra);
    *b = asin(fmax(-1., fmin(1., s)));
    *l = 122.93192 * d - atan2(cos(dec) * sin(ra - pra), sin(dec) * cos(pdec) - cos(dec) * sin(pdec) * cos(ra - pra));
}
/* The dive for a row of the table, or for Sagittarius A* if r is NULL. A step
 * without measurements behind it is left out. */
static inline void bhts_build(BhtsTarget *d, const BhtsRow *r) {
    memset(d, 0, sizeof *d);
    d->row = r;
    if (!r) {
        d->rs_m = BHTS_SGRA_RS_M;
        d->disk_m = BHTS_DISK_M;
        d->disk = 1;
        for (int i = 0; i < (int)(sizeof BHTS_SGRA_STEPS / sizeof BHTS_SGRA_STEPS[0]); i++)
            bhts_add(d, BHTS_SGRA_STEPS[i].view_m, BHTS_SGRA_STEPS[i].seconds, BHTS_SGRA_STEPS[i].title,
                     BHTS_SGRA_STEPS[i].note);
        return;
    }
    char num[24], text[64];
    d->rs_m = 2953.250076 * r->mass_msun;
    d->disk_m = r->host_width_ly * BHTS_LY;
    d->disk = r->disk;
    double hole = 8. * 2. * d->rs_m;
    snprintf(text, sizeof text, "THE BLACK HOLE %s", r->label);
    const char *gas = r->disk ? "GLOWING GAS ILLUSTRATIVE" : "NO GAS FALLING IN: IT IS DARK";
    if (!r->stellar) {
        snprintf(d->title[0], sizeof d->title[0], "THE %s", r->host);
        d->n = 1;
        bhts_number(num, sizeof num, r->host_width_ly);
        snprintf(d->note[0], sizeof d->note[0], "ABOUT %s LY ACROSS", num);
        d->step[0] = (BhtsStep){1.3 * d->disk_m, 3., d->title[0], d->note[0]};
        if (r->jet_ly > 0.) {
            bhts_number(num, sizeof num, r->jet_ly);
            char note[48];
            snprintf(note, sizeof note, "JET ABOUT %s LY LONG", num);
            bhts_add(d, 2.5 * r->jet_ly * BHTS_LY, 8., "THE CORE AND ITS JET", note);
        }
        bhts_add(d, 100. * BHTS_LY, 4., "THE CENTRAL STARS", "STAR PLACES ILLUSTRATIVE");
        bhts_add(d, hole, 24., text, "PLANET ORBITS SHOWN FOR SIZE");
        return;
    }
    double l, b, r0 = BHTS_SGRA_PC * BHTS_PC, far_m = r->distance_pc * BHTS_PC;
    bhts_galactic(r->ra_deg, r->dec_deg, &l, &b);
    double x = -r0 + far_m * cos(b) * cos(l), y = far_m * cos(b) * sin(l); /* from the center */
    d->center_u = y;
    d->center_v = -x;
    d->sun_u = y;
    d->sun_v = -r0 - x;
    bhts_add(d, 130000. * BHTS_LY, 0., "THE MILKY WAY", "PICTURE IS ILLUSTRATIVE");
    bhts_number(num, sizeof num, far_m / BHTS_LY);
    char note[48];
    snprintf(note, sizeof note, "%s LY FROM THE SUN", num);
    bhts_add(d, 3. * far_m, 8., "WHERE IT IS", note);
    bhts_add(d, 100. * BHTS_LY, 4., "ITS NEIGHBORHOOD", "STAR PLACES ILLUSTRATIVE");
    if (r->period_days > 0.) {
        double t = r->period_days * 86400. / 6.283185307179586;
        d->orbit_m = r->semimajor_au > 0. ? r->semimajor_au * BHTS_AU
                     : r->companion_mass_msun > 0.
                         ? cbrt(BHTS_GM_SUN * (r->mass_msun + r->companion_mass_msun) * t * t)
                         : 0.;
    }
    if (d->orbit_m > 0.) {
        bhts_number(num, sizeof num, r->period_days);
        snprintf(note, sizeof note, "ONE ORBIT TAKES %s DAYS", num);
        bhts_add(d, 3.4 * d->orbit_m * (1. + r->eccentricity), 14., "THE STAR AND THE HOLE", note);
    }
    bhts_add(d, 4. * BHTS_EARTH_WIDTH_M, 5., "THE EARTH, FOR SIZE", "DRAWN TO SCALE");
    bhts_add(d, hole, 19., text, gas);
}

/* The view at u, in cycles of the dive. It moves from the first second (no
 * pause on the opening view), pauses at every later step, and between steps takes the
 * same number of seconds per power of ten, eased at both ends. */
static inline double bhts_view(const BhtsTarget *d, double u) {
    double hold = 0., decades = 0.;
    for (int i = 0; i < d->n; i++) hold += i ? d->step[i].seconds : 0.;
    for (int i = 1; i < d->n; i++) decades += log10(d->step[i - 1].view_m / d->step[i].view_m);
    double per = (BHTS_CYCLE - hold) / decades;
    double t = fmax(0., fmin(1., u)) * BHTS_CYCLE;
    for (int i = 0; i < d->n; i++) {
        double wait = i ? d->step[i].seconds : 0.;
        if (t <= wait || i == d->n - 1) return d->step[i].view_m;
        t -= wait;
        double dec = log10(d->step[i].view_m / d->step[i + 1].view_m), span = dec * per;
        if (t < span) {
            double x = t / span, e = x * x * (3. - 2. * x);
            return d->step[i].view_m * pow(10., -dec * (.3 * x + .7 * e));
        }
        t -= span;
    }
    return d->step[d->n - 1].view_m;
}
/* The view at scene time t of a dive cycle long. */
static inline double bhts_view_at(const BhtsTarget *d, double t, double cycle) {
    if (!(cycle > 0.)) cycle = BHTS_CYCLE;
    return bhts_view(d, fmod(fmax(0., t), cycle) / cycle);
}
/* 0 at and below `from`, 1 at and above `to`, smooth in powers of ten. */
static inline double bhts_fade(double view_m, double from, double to) {
    double x = fmax(0., fmin(1., log(view_m / from) / log(to / from)));
    return x * x * (3. - 2. * x);
}
/* Camera distance of the hole in r_s, and how much the lens is lengthened so
 * that the view stays exactly as wide as the path says. */
static inline double bhts_hole_distance(const BhtsTarget *d, double view_m, double focal) {
    return fmax(BHTS_HOLE_NEAR, fmin(BHTS_HOLE_FAR, view_m * focal / d->rs_m));
}
static inline double bhts_tele(const BhtsTarget *d, double view_m, double focal) {
    return fmax(1., BHTS_HOLE_NEAR * d->rs_m / (view_m * focal));
}
/* Camera distance of the galaxy layer in the units of a galaxy drawn `width`
 * across instead of disk_m: the same similar triangles with small numbers.
 * focal: focal length over the whole shorter side of the picture (not half of
 * it), the same meaning as in bhts_hole_distance: view = distance / focal. */
static inline double bhts_galaxy_distance(const BhtsTarget *d, double view_m, double focal, double width) {
    return view_m * focal * width / d->disk_m;
}
/* The step a view belongs to: the nearest in powers of ten. */
static inline int bhts_step(const BhtsTarget *d, double view_m) {
    int best = 0;
    double gap = 1e300;
    for (int i = 0; i < d->n; i++) {
        double g = fabs(log(view_m / d->step[i].view_m));
        if (g < gap) { gap = g; best = i; }
    }
    return best;
}
/* 0 at the whole galaxy, 1 at the hole, by powers of ten. */
static inline double bhts_progress(const BhtsTarget *d, double view_m) {
    double a = log(d->step[0].view_m), b = log(d->step[d->n - 1].view_m);
    return fmax(0., fmin(1., (a - log(view_m)) / (a - b)));
}
/* The width in the plainest unit that keeps the number small: light-years,
 * then light-days, then Earth-Sun distances, then horizon widths; kilometers
 * where a small hole leaves a long way between the last two. Two significant
 * figures: the view is moving. */
static inline void bhts_words(const BhtsTarget *d, char *out, size_t n, double view_m) {
    const char *unit;
    double v, horizon = 2. * d->rs_m;
    if (view_m < 20. * horizon) { v = view_m / horizon; unit = "HORIZON WIDTHS"; }
    else if (view_m >= BHTS_LY) { v = view_m / BHTS_LY; unit = "LIGHT-YEARS"; }
    else if (view_m >= 2. * BHTS_LIGHT_DAY) { v = view_m / BHTS_LIGHT_DAY; unit = "LIGHT-DAYS"; }
    else if (view_m >= .05 * BHTS_AU) { v = view_m / BHTS_AU; unit = "X EARTH-SUN"; }
    else { v = view_m / 1000.; unit = "KILOMETERS"; }
    char num[32];
    if (v < 10.) snprintf(num, sizeof num, "%.1f", v);
    else bhts_number(num, sizeof num, v);
    snprintf(out, n, "%s %s", num, unit);
}
#endif
