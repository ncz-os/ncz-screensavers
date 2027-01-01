/* SPDX-License-Identifier: Apache-2.0 */
/* bh_autotour_subject.h - what each scene's subject is, and the camera pose of a
 * tour view. One function, bha_resolve(), used by the ray marcher, the cells
 * and the tests, so the distance that is tested is the distance that is drawn.
 */
#ifndef BH_AUTOTOUR_SUBJECT_H
#define BH_AUTOTOUR_SUBJECT_H
#include "blackhole_scenes.h"
#include "bh_autotour.h"
#include "bh_exotic_collapse.h"

/* The cells' camera: tan of half its field of view, on the short side. */
#define BHA_CELLS_TAN 0.36
/* The share of the short side the scene's own authored camera gives its
 * subject; fill is applied against this. */
#define BHA_AUTHORED_FILL 0.80
/* radians to each side that the tour sways about a star with a wedge cut out */
#define BHA_CUT_SWAY 0.25

typedef struct { double az, el, dist; } BhTourPose; /* radians, radians, r_s */

/* Scenes whose own camera already keeps the event in frame (a dive, an
 * expanding shell, an orbiting pair): the tour turns around the subject and
 * scales that distance. */
static inline int bha_authored(int scene) {
    return scene == BH_SC_PULSAR || scene == BH_SC_MAGNETAR || scene == BH_SC_XRAY ||
           scene == BH_SC_JETS || scene == BH_SC_WINDS || scene == BH_SC_REMNANT ||
           scene == BH_SC_TYPE_IA || scene == BH_SC_BIRTH || scene == BH_SC_BIRTH_NS ||
           scene == BH_SC_COLLAPSE || scene == BH_SC_GRB || scene == BH_SC_GRB_FAR;
}

static inline int bha_keeps_out(int scene) {
    return scene == BH_SC_COLLAPSE || scene == BH_SC_GRB || scene == BH_SC_GRB_FAR || scene == BH_SC_BIRTH || scene == BH_SC_BIRTH_NS;
}

/* Scenes drawn as two bodies circling the same way all the time. The tour's
 * own turn would cancel that motion (BHA_COUNTER), so there it only counters. */
static inline int bha_circling(int scene) {
    return scene == BH_SC_BINARY || scene == BH_SC_MERGER || scene == BH_SC_JETS || scene == BH_SC_WINDS;
}

/* The distance from the centre of the farthest hole (with its own disk). */
static inline double bha_holes_extent(const BhSceneFrame *f, double *bare) {
    double r = 0, b = 0;
    for (int i = 0; i < 3; i++) {
        const float *h = f->holes + 4 * i;
        if (h[3] <= .025f) continue;
        double d = sqrt((double)h[0] * h[0] + (double)h[1] * h[1] + (double)h[2] * h[2]);
        double disk = f->scn[0] > 0 ? f->scn[0] * h[3] : 3. * h[3];
        if (d + disk > r) r = d + disk;
        if (d + 3.4 * h[3] > b) b = d + 3.4 * h[3];
    }
    if (bare) *bare = b;
    return r;
}

/* Radius (r_s) of what a viewer reads as the object, for the scenes framed from
 * first principles. disk_out: the configured outer disk radius (0: default). */
static inline double bha_subject(const BhSceneCfg *c, const BhSceneFrame *f, double disk_out) {
    double disk = disk_out > 0 ? disk_out : 12.;
    disk = fmax(6., fmin(14., .92 * disk));
    switch (c->scene) {
    case BH_SC_BINARY:
        return fmax(8., bha_holes_extent(f, NULL));
    case BH_SC_MERGER: {
        double r = fmax(10., bha_holes_extent(f, NULL));
        if (f->gw2[1] >= 0 && f->gw2[0] > f->gw2[1]) {
            /* after the merger: the remnant and the gas ring that feeds it,
             * grown in over two seconds so the camera does not jump */
            double k = bha_ease((f->gw2[0] - f->gw2[1]) / 2.);
            r += k * (fmax(10., .5 * (f->scn[1] + f->scn[2])) - r);
        }
        return r;
    }
    case BH_SC_THREE: /* the figure eight's size, not where the holes are now */
        return (c->sep > 0 ? c->sep : 11.) + 3.;
    case BH_SC_TDE: {
        double star = sqrt((double)f->tde[0] * f->tde[0] + (double)f->tde[1] * f->tde[1]);
        double in = fmax(10., fmin(22., star + 2.));
        double after = fmax(disk, fmin(18., (double)f->tde3[2] + 2.));
        return in + bha_ease((f->tde2[0] - 1.) / 8.) * (after - in);
    }
    case BH_SC_QUASAR:
        return fmax(disk, 13.);
    default:
        return disk;
    }
}

/* The tour camera of this frame. base: the scene's own camera (used by the
 * authored scenes, the galaxy dive and the fly-throughs). lens: the ray
 * marcher's u_radius; 0 for the cells. aspect: width / height. */
static inline void bha_resolve(const BhTourCamera *t, const BhSceneCfg *c, const BhSceneFrame *f,
                               double disk_out, double lens, double aspect,
                               const BhTourPose *base, BhTourPose *out) {
    if (bha_authored(c->scene)) {
        /* its own turn plus the tour's */
        out->az = base->az + (bha_circling(c->scene) ? t->counter : t->off);
        /* The cut in the collapsing star faces the scene's own camera: there
         * the tour only sways. A user's drag (pass gone) still turns freely. */
        if (c->scene == BH_SC_COLLAPSE)
            out->az = base->az + (1. - t->pass) * t->off + t->pass * BHA_CUT_SWAY * sin(t->off);
        out->el = t->el + (base->el - t->el) * t->keep_el;
        /* The long burst is watched down its jet: no tour or drag tips the
         * camera off it; turning about the jet only rolls the picture. */
        if (c->scene == BH_SC_GRB && c->grb_kind != BHCL_SHORT) out->el = base->el;
        out->dist = base->dist * BHA_AUTHORED_FILL / t->fill;
        /* The collapse scenes' own cameras keep the whole star and what comes
         * out of it in the picture: a tour may draw back, never come closer.
         * A viewer's own zoom still does. */
        if (bha_keeps_out(c->scene))
            out->dist = fmax(out->dist, base->dist / (t->zoom > 0 ? t->zoom : 1.));
    } else if (c->scene == BH_SC_GALAXY) {
        out->az = base->az + t->off;
        out->el = t->el;
        out->dist = base->dist; /* the dive owns the distance */
    } else {
        double R = bha_subject(c, f, disk_out);
        double tan_half = lens > 0 ? 1. / lens : BHA_CELLS_TAN;
        double d = bha_distance(R, t->fill, tan_half, lens > 0 ? aspect : 1.);
        double bare = 0;
        bha_holes_extent(f, &bare);
        double least = fmax(c->scene == BH_SC_BINARY || c->scene == BH_SC_MERGER ||
                            c->scene == BH_SC_THREE ? bare + 2. : 0., .8 * R);
        least = fmax(least, 6.);
        if (lens > 0) {
            /* the ray marcher's own size clamp: stay inside it, so it does not move the eye */
            double M = f->holes[3] > 0 ? f->holes[3] : 1.;
            d = fmin(d, 26. * M * lens);
            d = fmax(d, 5.2 * M * lens);
            /* and its pull-back from the gas while two holes coalesce */
            if (c->scene == BH_SC_MERGER) d = fmax(d, 15. * f->fx[3] * bha_ease((f->gw2[0] - f->gw2[1] + 4.) / 8.));
        }
        out->az = bha_circling(c->scene) ? t->counter : t->az;
        out->el = t->el;
        /* never inside the star that is being torn apart */
        if (c->scene == BH_SC_TDE && f->tde[3] > 0) {
            double star = sqrt((double)f->tde[0] * f->tde[0] + (double)f->tde[1] * f->tde[1]);
            least = fmax(least, star + f->tde[3] + 2.);
        }
        out->dist = fmax(d, least);
    }
    if (t->pass > 0) {
        double w = t->pass;
        if (!bha_authored(c->scene) && c->scene != BH_SC_GALAXY) out->az += remainder(base->az - out->az, 6.283185307179586) * w;
        out->el += (base->el - out->el) * w;
        out->dist = exp(log(out->dist) + (log(base->dist) - log(out->dist)) * w);
    }
}
#endif
