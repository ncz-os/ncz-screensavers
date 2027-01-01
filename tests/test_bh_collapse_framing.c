/* SPDX-License-Identifier: Apache-2.0 */
/* The collapse scenes: the whole star, cut or not, is in the picture for as
 * long as there is one. Every second of the timeline, without a tour, with the
 * views and with every named flight, on upright and wide screens. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../src/bh_autotour_subject.h"
#include "../src/bh_exotic_bursts.h"
#include "../src/bh_voxel_bursts.h"
#include "../src/bh_birth.h"

/* The star reaches at most this far from the middle to the nearer edge: the
 * rest is the margin the readouts have. */
#define EDGE .86

static const struct { const char *name; int w, h; } screens[] = {
    {"phone upright", 1179, 2556}, {"phone wide", 2556, 1179}, {"iPad upright", 2064, 2752},
    {"iPad wide", 2752, 2064}, {"TV", 3840, 2160}, {"Mac", 3024, 1964},
};

/* How far a ball about the middle reaches, 1 = the nearer edge. */
static double reach(const float *pos, const float *view, const float *proj, int w, int h, double radius) {
    double d2 = 0., z = 0., x = 0., y = 0.;
    for (int i = 0; i < 3; i++) {
        d2 += (double)pos[i] * pos[i];
        x -= (double)pos[i] * view[i]; y -= (double)pos[i] * view[3 + i]; z -= (double)pos[i] * view[6 + i];
    }
    assert(d2 > radius * radius && z > 0.);
    assert(fabs(x) < 1e-3 * z && fabs(y) < 1e-3 * z); /* looking at it */
    double tangent = radius / sqrt(d2 - radius * radius);
    return w < h ? tangent * proj[0] : tangent * proj[1];
}

/* The star's radius in the scene's units; 0: there is none to hold. */
static double star(const BhSceneCfg *c, double time) {
    double t = bhcl_clock(c, time);
    if (c->scene == BH_SC_COLLAPSE) {
        BhcStar s;
        bhcl_star(bhcl_type(c), t, &s);
        return s.star > .05 ? s.swell : 0.;
    }
    BhcBurst s;
    bhcl_burst(c, t, 0, &s);
    return bhcl_kind(c) == BHCL_LONG && s.star > .05 ? s.swell : 0.;
}

/* tour: 0 none, 1 the views, 2.. named flight tour - 2 */
static double worst(const BhSceneCfg *c, int tour, int w, int h) {
    BhTour t;
    double most = 0., at = 0., T = c->cycle;
    bha_init(&t, 1, 0, 0, 1);
    if (tour >= 2) { bha_fly_start(&t, 77u); bha_fly_choose(&t, tour - 2); }
    /* two cycles: the second one arrives from where the first ended */
    for (double now = 0.; now < 2. * T; now += .1) {
        double time = fmod(now, T), r;
        BhTourCamera cam;
        if (tour) assert(bha_step(&t, c->scene, now, time, T, &cam));
        if (c->scene == BH_SC_COLLAPSE || c->scene == BH_SC_GRB) {
            float pos[3], view[9], proj[4];
            if (!(r = star(c, time))) continue;
            bvb_camera(c, time, w, h, 0.f, 0.f, tour ? &cam : NULL, pos, view, proj);
            r = reach(pos, view, proj, w, h, r);
        } else { /* birth, in cells: bh_voxel_points.c camera(), tangent .36 */
            double u = time * BH_BIRTH_CYCLE / T;
            BhBirth b;
            BhSceneFrame frame;
            BhTourPose base = {.6, .4, 0.}, pose;
            bh_birth(BH_BIRTH_COLLAPSE, time, T, BH_BIRTH_FLASH_ON, 0., &b);
            if (b.star_r <= 0. || u > T) continue;
            memset(&frame, 0, sizeof frame);
            base.dist = 1.05 * bh_birth_camera(BH_BIRTH_COLLAPSE, time, T);
            pose = base;
            if (tour) bha_resolve(&cam, c, &frame, 0., 0., (double)w / h, &base, &pose);
            r = b.star_r / sqrt(pose.dist * pose.dist - b.star_r * b.star_r) / .36;
        }
        if (r > most) { most = r; at = time; }
        BhbMark mark;
        memset(&mark, 0, sizeof mark);
        if (!tour && bhcl_scene(c->scene) && star(c, time) && bhb_mark(c, time, 0, 1.f, &mark) && !mark.bare)
            assert(mark.radius <= BHCL_RING_OVER_STAR); /* no wide ring across the cut */
    }
    if (most > EDGE)
        fprintf(stderr, "scene %d type %d kind %d tour %d %dx%d: %.2f at %.1f s\n", c->scene, c->sn_type,
                c->grb_kind, tour, w, h, most, at);
    return most;
}

int main(void) {
    static const struct { int scene, type, kind, view; } shows[] = {
        {BH_SC_COLLAPSE, BHCL_II, 0, 0}, {BH_SC_COLLAPSE, BHCL_IB, 0, 0}, {BH_SC_COLLAPSE, BHCL_IC, 0, 0},
        {BH_SC_GRB, 0, BHCL_LONG, BHCL_RANDOM_VIEW}, {BH_SC_GRB, 0, BHCL_LONG, BHCL_AIMED},
        {BH_SC_BIRTH, 0, 0, 0},
    };
    int bad = 0;
    for (size_t i = 0; i < sizeof shows / sizeof *shows; i++) {
        BhSceneCfg c;
        memset(&c, 0, sizeof c);
        c.scene = shows[i].scene; c.seed = 12345; c.cycle = BH_SC_CYCLE[c.scene];
        c.sn_type = shows[i].type; c.grb_kind = shows[i].kind; c.grb_view = shows[i].view;
        for (int tour = 0; tour < 2 + bha_flights[c.scene].count; tour++)
            for (size_t s = 0; s < sizeof screens / sizeof *screens; s++)
                bad += worst(&c, tour, screens[s].w, screens[s].h) > EDGE;
        printf("scene %d type %d kind %d: %d tours, %zu screens\n", c.scene, c.sn_type, c.grb_kind,
               2 + bha_flights[c.scene].count, sizeof screens / sizeof *screens);
    }
    assert(!bad);
    return 0;
}
