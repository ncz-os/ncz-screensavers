/* SPDX-License-Identifier: Apache-2.0 */
/* Supernova remnant, Type Ia supernova and wormhole: the part that needs no
 * GPU. Timelines, cameras, the status line and the scale reference. The gas is
 * drawn by bh_voxel_bursts.c, the wormhole by bh_wormhole_glsl.h.
 *
 * What is taken from measurements or theory, and what is not:
 *
 * supernova-remnant, after Cassiopeia A. About 340 years old and 3.4 kpc away
 *   (Reed et al. 1995, doi:10.1086/175308), outer shock 2.5 pc and reverse
 *   shock 1.7 pc from the center (Gotthelf et al. 2001,
 *   doi:10.1086/320250). The bright ejecta sit in broken rings, the edges of
 *   large bubbles (Milisavljevic and Fesen 2015, doi:10.1126/science.1261949),
 *   fly apart freely, light up for some decades when the reverse shock meets
 *   them, and are sorted by element, with iron outside silicon in places
 *   (Hughes et al. 2000, doi:10.1086/312438). Two opposite fans of faster
 *   knots are the "jets". ARTISTIC: one color stands for each element, X-ray
 *   light is shown as visible color, the gas is far brighter than to the eye,
 *   one second is one year and the camera outruns light. The neutron star in
 *   the middle is not drawn.
 * type-ia, the single-degenerate model: a white dwarf near 1.4 Msun takes gas
 *   from a star that fills its Roche lobe (Whelan and Iben 1973,
 *   doi:10.1086/152565), burning starts off center and turns into a
 *   detonation (Khokhlov 1991; Seitenzahl et al. 2013,
 *   doi:10.1093/mnras/sts402). The ejecta expand freely at up to 20,000 km/s,
 *   layered iron, silicon, oxygen; the companion strips a cone out of them,
 *   loses part of its envelope and survives (Marietta et al. 2000,
 *   doi:10.1086/313392; Kasen 2010, doi:10.1088/0004-637X/708/2/1025). Light
 *   comes from nickel-56 and cobalt-56 and peaks near day 18. Whether most
 *   real events have such a companion or two white dwarfs is not settled.
 *   ARTISTIC: the white dwarf is drawn about 12 times too large, time runs
 *   slowly at first and then ever faster, and colors stand for layers.
 * wormhole, the Ellis (1973, doi:10.1063/1.1666161) and Morris-Thorne (1988,
 *   doi:10.1119/1.15620) geometry ds2 = -dt2 + dl2 + (l2 + b2) dOmega2. It
 *   needs matter with negative energy density. HYPOTHETICAL: none has ever
 *   been observed. Light paths follow the metric; the two skies are invented
 *   and the slow camera's own aberration is left out.
 * Varied from visit to visit, all of it presentation: the camera's path in all
 * three, and for the wormhole which invented sky lies on the far side (a
 * star-forming cloud, a globular cluster, a ringed gas giant or a field of
 * galaxies). None of those places is a claim about where a wormhole leads. */
#ifndef BH_EXOTIC_BURSTS_H
#define BH_EXOTIC_BURSTS_H
#include "blackhole_scenes.h"
#include <stdio.h>

#define BHB_IA_SEPARATION 5.f    /* solar radii */
#define BHB_IA_DONOR 1.83f       /* Roche radius for 1.37 and 1.2 Msun */
#define BHB_IA_IGNITION 36.
#define BHB_IA_ORBIT 46.         /* seconds on screen for one orbit */
#define BHB_IA_KM_S 20000.       /* fastest ejecta */
#define BHB_RSUN_KM 695700.
#define BHB_LY_KM 9.4607e12
#define BHB_REMNANT_AGE 350.
#define BHB_REMNANT_LY 8.15      /* outer shock radius, 2.5 pc */
#define BHB_WORMHOLE_START 9.
#define BHB_WORMHOLE_KM 1.       /* throat radius of the model */
#define BHB_TANGENT .5f          /* half height of the voxel field of view */

static inline int bhb_voxel(int scene) {
    return scene == BH_SC_REMNANT || scene == BH_SC_TYPE_IA || scene == BH_SC_COLLAPSE || scene == BH_SC_GRB ||
           scene == BH_SC_GRB_FAR;
}
static inline int bhb_scene(int scene) { return bhb_voxel(scene) || scene == BH_SC_WORMHOLE; }

typedef struct {
    float pos[3], view[9]; /* rows: right, up, forward */
    float tangent;
} BhbCamera;

static inline void bhb_look(BhbCamera *c, const float at[3]) {
    float f[3], r[3], n = 0.f, m;
    for (int i = 0; i < 3; i++) { f[i] = at[i] - c->pos[i]; n += f[i] * f[i]; }
    n = sqrtf(n) > 1e-6f ? sqrtf(n) : 1.f;
    for (int i = 0; i < 3; i++) f[i] /= n;
    r[0] = f[1]; r[1] = -f[0]; r[2] = 0.f;            /* forward x (0,0,1) */
    m = hypotf(r[0], r[1]);
    if (m < 1e-4f) { r[0] = 1.f; r[1] = 0.f; m = 1.f; }
    r[0] /= m; r[1] /= m;
    float u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    memcpy(c->view, r, sizeof r); memcpy(c->view + 3, u, sizeof u); memcpy(c->view + 6, f, sizeof f);
    c->tangent = BHB_TANGENT;
}

/* ---- supernova remnant. Unit length: the outer shock at the start. ---- */

/* The ejecta fly freely (r = v t). */
static inline double bhb_remnant_grow(double ts) { return 1. + ts / BHB_REMNANT_AGE; }

static inline void bhb_remnant_camera(uint32_t seed, double ts, double cycle, BhbCamera *c) {
    float u = (float)(cycle > 0. ? ts / cycle : 0.), a = 6.2831853f * bhs_u(seed, 0, 701);
    float along = 2.35f - 2.95f * u - .10f * sinf(6.2831853f * u);
    float side = .20f * sinf(3.14159f * u + .4f), high = .34f * (1.f - u) - .06f + .10f * sinf(5.f * u);
    /* 0 straight through the shell, 1 in from high above, 2 out from inside. */
    int path = bhv_look(seed, BHV_PATH, 3);
    if (path == 2) along = .55f + 1.85f * u * u * (3.f - 2.f * u);
    a += .09f * (float)ts; /* and circle it, or flying straight in looks like standing still */
    float cs = cosf(a), sn = sinf(a);
    c->pos[0] = cs * along - sn * side; c->pos[1] = sn * along + cs * side; c->pos[2] = high;
    /* Look at the center from outside, then ahead and slowly around. */
    float in = (float)bhs_sstep(1.5, .3, along), pan = .55f * sinf(.045f * (float)ts);
    float ahead = along - 1.6f, aside = side + 1.5f * in * pan;
    float at[3] = {(1.f - in) * 0.f + in * (cs * ahead - sn * aside), in * (sn * ahead + cs * aside),
                   in * (.12f * sinf(.031f * (float)ts))};
    if (path == 1) { /* the same run, on a line 55 degrees above the plane */
        c->pos[0] = cs * along * .57f - sn * side; c->pos[1] = sn * along * .57f + cs * side;
        c->pos[2] = along * .82f + high;
        at[0] *= .57f; at[1] *= .57f; at[2] = -.82f * 1.6f * in;
    } else if (path == 2) {
        at[0] = at[1] = at[2] = 0.f;
    }
    bhb_look(c, at);
}

/* ---- Type Ia. Unit length: the solar radius; the white dwarf is at -a/2 x. ---- */
typedef struct {
    double since;      /* scene seconds since ignition */
    float radius;      /* of the fastest ejecta, 0 before */
    double age_s;      /* real seconds since the explosion */
    float simmer;      /* 0..1 brightening of the white dwarf before it goes */
    float distance;    /* camera to the center */
    float orbit;       /* angle of the binary */
} BhbIa;

static inline void bhb_ia(double ts, double cycle, BhbIa *s) {
    memset(s, 0, sizeof *s);
    double tau = ts - BHB_IA_IGNITION;
    s->since = tau;
    s->simmer = (float)bhs_sstep(-7., 0., tau);
    double turn = ts < BHB_IA_IGNITION ? ts : BHB_IA_IGNITION; /* nothing left to orbit afterwards */
    s->orbit = (float)(2. * M_PI * turn / BHB_IA_ORBIT);
    double near_part = 12.5 - 3.5 * bhs_sstep(0., 30., ts) + 4.5 * bhs_sstep(-5., 6., tau);
    double wide = 0.;
    if (tau > 0.) {
        /* In step with real time (35 s a second) at first, then exponentially
         * faster up to day 120. The radius and its growth join smoothly. */
        double r1 = 15., r = 1. * tau;
        if (tau > r1) {
            double end = cycle - BHB_IA_IGNITION - r1, z = (tau - r1) / (end > 1. ? end : 1.);
            double gain = log(120. * 86400. * BHB_IA_KM_S / BHB_RSUN_KM / r1);
            double s0 = end / r1 / gain, s1 = .15;
            z = z > 1. ? 1. : z;
            r = r1 * exp(gain * (z * (1. - z) * (1. - z) * s0 + z * z * (3. - 2. * z) + z * z * (z - 1.) * s1));
        }
        s->radius = (float)r;
        s->age_s = r * BHB_RSUN_KM / BHB_IA_KM_S;
        wide = r * (2.05 - 1.35 * bhs_sstep(18., cycle - BHB_IA_IGNITION, tau));
    }
    s->distance = (float)pow(pow(near_part, 4.) + pow(wide, 4.), .25);
}

static inline void bhb_ia_camera(uint32_t seed, double ts, double cycle, BhbCamera *c) {
    BhbIa s;
    bhb_ia(ts, cycle, &s);
    float az = -1.15f + .5f * (bhs_u(seed, 0, 702) - .5f) + (float)(2. * M_PI * BHB_IA_IGNITION / BHB_IA_ORBIT) + .011f * (float)ts;
    float el = .36f + .10f * sinf(.05f * (float)ts);
    /* 0 as before, 1 down onto the orbit, 2 edge-on from the companion's side. */
    int path = bhv_look(seed, BHV_PATH, 3);
    if (path == 1) el = 1.18f + .08f * sinf(.05f * (float)ts);
    if (path == 2) { el = .07f + .05f * sinf(.05f * (float)ts); az += 2.4f; }
    c->pos[0] = s.distance * cosf(el) * cosf(az); c->pos[1] = s.distance * cosf(el) * sinf(az);
    c->pos[2] = s.distance * sinf(el);
    float at[3] = {0.f, 0.f, 0.f};
    bhb_look(c, at);
}

/* ---- wormhole. l in throat radii: positive on our side. ---- */
static inline double bhb_wormhole_l(double ts, double cycle) {
    double x = 1. - 2. * (cycle > 0. ? ts / cycle : 0.);
    return BHB_WORMHOLE_START * (.32 * x + .68 * x * x * x);
}

/* The viewer's turn: ahead into the throat, and once through it about to look
 * back, soon enough that the throat is seen behind while the far sky fills the
 * rest. Late or slow, the far side looks like more of the throat. */
static inline double bhb_wormhole_yaw(double l) { return M_PI * bhs_sstep(-.35, -1.5, l); }

/* 0 straight in and look back, 1 circling while closing, 2 lingering in the
 * throat and turning there. */
static inline double bhb_wormhole_l_at(const BhSceneCfg *c, double ts) {
    if (bhv_look(c->seed, BHV_PATH, 3) != 2) return bhb_wormhole_l(ts, c->cycle);
    double x = 1. - 2. * (c->cycle > 0. ? ts / c->cycle : 0.);
    return BHB_WORMHOLE_START * (.08 * x + .92 * x * x * x);
}
static inline double bhb_wormhole_yaw_at(const BhSceneCfg *c, double l) {
    return bhv_look(c->seed, BHV_PATH, 3) == 2 ? M_PI * bhs_sstep(.9, -1.7, l) : bhb_wormhole_yaw(l);
}

/* The whole turn of the viewer, the circling path's look aside included. */
static inline double bhb_wormhole_heading(const BhSceneCfg *c, double ts) {
    double aside = bhv_look(c->seed, BHV_PATH, 3) == 1 ? .50 * sin(.085 * ts) : 0.;
    return bhb_wormhole_yaw_at(c, bhb_wormhole_l_at(c, ts)) + aside;
}

static inline void bhb_wormhole_frame(const BhSceneCfg *c, double ts, BhSceneFrame *f) {
    double l = bhb_wormhole_l_at(c, ts);
    f->scn[0] = (float)l;
    /* Look into the throat, and turn to look back once through it. */
    f->scn[1] = (float)bhb_wormhole_heading(c, ts);
    f->scn[2] = 6.2831853f * bhs_u(c->seed, 0, 703) + .010f * (float)ts;
    f->scn[3] = .22f + .10f * sinf(.041f * (float)ts);
    f->fx[0] = .10f * sinf(.033f * (float)ts);      /* bank */
    f->fx[1] = (float)bhv_look(c->seed, BHV_COLOR, 4); /* the far side's sky */
    if (bhv_look(c->seed, BHV_PATH, 3) == 1) {
        f->scn[2] += .060f * (float)ts;
        f->scn[3] = .05f + .55f * sinf(.055f * (float)ts);
        f->fx[0] = .22f * sinf(.047f * (float)ts);
    }
}

/* Something familiar at its true size, at the distance of the subject. */
typedef struct {
    float x, y, radius; /* on screen, in half frame heights */
    int orbit;          /* 1 = a ring */
    int bare;           /* 1 = words only */
    char lines[4][27];
    int count;
} BhbMark;

#include "bh_exotic_collapse.h"

/* ---- what the overlays say ---- */

/* The status line of the telemetry: what the picture shows now. */
static inline const char *bhb_status(const BhSceneCfg *c, double ts, long k, char *out, size_t n, double *value) {
    out[0] = 0;
    *value = 0.;
    if (bhcl_scene(c->scene)) return bhcl_status(c, ts, k, out, n, value);
    if (c->scene == BH_SC_REMNANT) {
        *value = BHB_REMNANT_AGE + floor(ts);
        snprintf(out, n, "year %.0f", *value);
        return "remnant-year";
    } else if (c->scene == BH_SC_WORMHOLE) {
        double l = bhb_wormhole_l_at(c, ts);
        snprintf(out, n, fabs(l) < .3 ? "in the throat" : l > 0. ? "throat ahead %.1f km" :
                 bhb_wormhole_heading(c, ts) < M_PI / 2. ? "far side: out, %.1f km" : "far side: looking back",
                 fabs(l) * BHB_WORMHOLE_KM);
        *value = fabs(l) * BHB_WORMHOLE_KM;
        return fabs(l) < .3 ? "throat" : l > 0. ? "throat-ahead" :
               bhb_wormhole_heading(c, ts) < M_PI / 2. ? "far-out" : "far-back";
    } else if (c->scene == BH_SC_TYPE_IA) {
        BhbIa s;
        bhb_ia(ts, c->cycle, &s);
        if (s.since < -7.) snprintf(out, n, "gas falls on white dwarf");
        else if (s.since < 0.) snprintf(out, n, "carbon starts to burn");
        else if (s.age_s < 120.) snprintf(out, n, "%.0f s after detonation", s.age_s);
        else if (s.age_s < 3600.) snprintf(out, n, "%.0f min after detonation", s.age_s / 60.);
        else if (s.age_s < 172800.) snprintf(out, n, "%.0f h after detonation", s.age_s / 3600.);
        else snprintf(out, n, "day %.0f after detonation", s.age_s / 86400.);
        *value = s.age_s;
        return s.since < -7. ? "accretion" : s.since < 0. ? "ignition" : "detonation";
    }
    return "";
}

/* Returns 0 when nothing fits. lens is the focal factor of the ray marcher. */
static inline int bhb_mark(const BhSceneCfg *c, double ts, long k, float lens, BhbMark *m) {
    memset(m, 0, sizeof *m);
    m->x = -.34f; m->y = .30f;
    if (bhcl_scene(c->scene)) return bhcl_mark(c, ts, k, m);
#define BHB_LINE(...) snprintf(m->lines[m->count], sizeof m->lines[0], __VA_ARGS__), m->count++
    if (c->scene == BH_SC_REMNANT) {
        BhbCamera cam;
        bhb_remnant_camera(c->seed, ts, c->cycle, &cam);
        float d = sqrtf(cam.pos[0] * cam.pos[0] + cam.pos[1] * cam.pos[1] + cam.pos[2] * cam.pos[2]);
        if (d < 1.2f) return 0; /* inside: no one distance to draw it at */
        m->radius = (float)(.5 * 4.246 / BHB_REMNANT_LY) / (d * cam.tangent);
        m->orbit = 1;
        BHB_LINE("4.2 LIGHT-YEARS TO SCALE");
        BHB_LINE("ring as wide as the way");
        BHB_LINE("to the nearest star");
        BHB_LINE("remnant is %.0f ly across", 2. * BHB_REMNANT_LY * bhb_remnant_grow(ts));
    } else if (c->scene == BH_SC_TYPE_IA) {
        BhbIa s;
        bhb_ia(ts, c->cycle, &s);
        double unit = 1. / (s.distance * BHB_TANGENT), neptune = 30.07 * 149597870.7 / BHB_RSUN_KM;
        if (s.radius > .35 * neptune) {
            if (s.distance < s.radius * 1.15f) return 0;
            m->radius = (float)(neptune * unit); m->orbit = 1;
            BHB_LINE("SOLAR SYSTEM TO SCALE"); BHB_LINE("ring = Neptune's orbit");
        } else if (s.radius > 90.) {
            m->radius = (float)(149597870.7 / BHB_RSUN_KM * unit); m->orbit = 1;
            BHB_LINE("EARTH'S ORBIT TO SCALE"); BHB_LINE("ring = Earth's orbit");
        } else {
            m->radius = (float)unit; m->orbit = 1;
            BHB_LINE("THE SUN TO SCALE"); BHB_LINE("ring 1.39 million km wide");
        }
        if (s.radius >= 1.5f && s.radius < 90.f) BHB_LINE("blast is %.0f Suns across", (double)s.radius);
        else if (s.radius <= 0.f) BHB_LINE("white dwarf: Earth-size");
    } else if (c->scene == BH_SC_WORMHOLE) {
        double l = bhb_wormhole_l_at(c, ts);
        if (l < 1.6 && l > -4.2) return 0;
        m->radius = (float)(.165 / BHB_WORMHOLE_KM * lens / fabs(l));
        m->orbit = 1;
        BHB_LINE("EIFFEL TOWER TO SCALE"); BHB_LINE("ring 330 m (1,083 ft) wide");
        BHB_LINE("throat is %.0f km across", 2. * BHB_WORMHOLE_KM); BHB_LINE("hypothetical, never seen");
    } else return 0;
#undef BHB_LINE
    return m->radius < .6f;
}
#endif
