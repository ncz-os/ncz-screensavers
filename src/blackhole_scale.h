/* SPDX-License-Identifier: Apache-2.0 */
/* The scale reference: something familiar drawn at its true size against the
 * black hole. One fixed ladder of sizes serves every mass; the reference is the
 * largest entry that still fits across the event horizon.
 *
 * Two widths are in play and the label names both:
 *  - The count is taken across the event horizon, 2 r_s wide. Spin does not
 *    change that width round the equator: the equatorial circumference of a
 *    Kerr horizon is 2 pi r_s at every spin (only the poles draw in), so the
 *    count holds for a spinning hole too.
 *  - The dark disk on screen is not the horizon but its shadow, the lensed
 *    outline of the photon orbit: 3 sqrt(3) r_s across for a hole without spin,
 *    2.6 times the horizon. The reference is drawn at the scale of that
 *    outline, so 2.6 times as many fit across the dark disk as the count says.
 *    A spinning hole's shadow is a little smaller (bh_scale_kerr_shadow).
 *
 * Every reference is drawn as a thin ring of its true size with a dimension
 * line across it. One too small for that stays a speck, and an arrow points at
 * it; it is never enlarged. */
#ifndef BLACKHOLE_SCALE_H
#define BLACKHOLE_SCALE_H
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include "blackhole_mass.h"

typedef struct {
    double km;          /* diameter */
    const char *title;  /* first label line */
    const char *what;   /* second label line: the diameter */
} BhScaleRef;

/* Diameters: San Francisco is about 7 miles across; Ceres, Moon, Earth and Sun
 * are mean diameters (NASA fact sheets); orbits are twice the semi-major axis
 * (0.387 and 30.07 au). */
static const BhScaleRef BH_SCALE_REFS[] = {
    {11.3, "SAN FRANCISCO TO SCALE", "11 km / 7 mi across"},
    {939., "CERES TO SCALE", "939 km / 584 mi across"},
    {3475., "THE MOON TO SCALE", "3,475 km / 2,159 mi"},
    {12742., "THE EARTH TO SCALE", "12,742 km / 7,918 mi"},
    {1.3914e6, "THE SUN TO SCALE", "1.39 million km / 865,000 mi"},
    {1.158e8, "MERCURY'S ORBIT TO SCALE", "116 million km / 72 million mi"},
    {2. * BH_NEPTUNE_KM, "NEPTUNE'S ORBIT TO SCALE", "9.0 billion km / 5.6 billion mi"},
};
#define BH_SCALE_REF_COUNT (sizeof BH_SCALE_REFS / sizeof BH_SCALE_REFS[0])

/* The reference for a hole of m solar masses, or NULL when even the smallest
 * is wider than the horizon (or there is no mass). */
static inline const BhScaleRef *bh_scale_ref(double m) {
    const BhScaleRef *best = NULL;
    double horizon = 2. * bh_mass_rs(m);
    if (!(m > 0.)) return NULL;
    for (size_t i = 0; i < BH_SCALE_REF_COUNT; i++)
        if (BH_SCALE_REFS[i].km <= horizon) best = &BH_SCALE_REFS[i];
    return best;
}
/* How many of them fit side by side across the horizon. */
static inline double bh_scale_count(const BhScaleRef *r, double m) {
    return 2. * bh_mass_rs(m) / r->km;
}
/* Width of the shadow of a hole without spin in horizon widths: 3 sqrt(3) / 2. */
#define BH_SCALE_SHADOW_PER_HORIZON 2.598076211353316
/* The same ratio for a drawn Kerr shadow: width and height are its full
 * extents in tangent units for an observer at cam_rs Schwarzschild radii
 * (bhk_shadow_shape). Falls back to the ratio without spin on bad input. */
static inline double bh_scale_kerr_shadow(double width, double height, double cam_rs) {
    if (!(width > 0.) || !(height > 0.) || !(cam_rs > 1.5)) return BH_SCALE_SHADOW_PER_HORIZON;
    double sine = fmin(BH_SCALE_SHADOW_PER_HORIZON * sqrt(1. - 1. / cam_rs) / cam_rs, .999999);
    double tangent = sine / sqrt(1. - sine * sine);
    return BH_SCALE_SHADOW_PER_HORIZON * .25 * (width + height) / tangent;
}
/* The label: what is drawn, how many fit across the horizon, which hole when
 * there are several, and how the dark disk on screen relates to the horizon.
 * Every line fits the 26 characters of an overlay line. Returns the line count. */
#define BH_SCALE_LABEL_LINES 7
#define BH_SCALE_LABEL_CHARS 26
static inline int bh_scale_label(const BhScaleRef *r, double m, int holes, int equal,
                                 double shadow_per_horizon,
                                 char lines[BH_SCALE_LABEL_LINES][BH_SCALE_LABEL_CHARS + 1]) {
    double fit = bh_scale_count(r, m);
    int n = 0;
    if (!(shadow_per_horizon > 0.)) shadow_per_horizon = BH_SCALE_SHADOW_PER_HORIZON;
    snprintf(lines[n++], BH_SCALE_LABEL_CHARS + 1, "%s", r->title);
    const char *split = strlen(r->what) > BH_SCALE_LABEL_CHARS ? strstr(r->what, " / ") : NULL;
    if (split) {
        snprintf(lines[n++], BH_SCALE_LABEL_CHARS + 1, "%.*s", (int)(split - r->what), r->what);
        snprintf(lines[n++], BH_SCALE_LABEL_CHARS + 1, "%s", split + 3);
    } else snprintf(lines[n++], BH_SCALE_LABEL_CHARS + 1, "%s", r->what);
    snprintf(lines[n++], BH_SCALE_LABEL_CHARS + 1,
             fit >= 9.95 ? "%.0f fit across the horizon" : "%.1f fit across the horizon", fit);
    if (holes > 1)
        snprintf(lines[n++], BH_SCALE_LABEL_CHARS + 1, "%s",
                 equal ? "of the marked black hole" : "of the heavier black hole");
    snprintf(lines[n++], BH_SCALE_LABEL_CHARS + 1, "shadow is %.1fx the horizon", shadow_per_horizon);
    /* The ring is drawn flat, over a shadow that light bending has shaped. */
    snprintf(lines[n++], BH_SCALE_LABEL_CHARS + 1, "ring size is not lensed");
    return n;
}
#endif
