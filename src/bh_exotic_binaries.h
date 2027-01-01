/* SPDX-License-Identifier: Apache-2.0 */
/* The exotic binary scenes: an X-ray binary, precessing relativistic jets and
 * a colliding-wind binary. This file holds what needs no GPU: the orbits, the
 * camera, the catalog entries, the status line and the scale reference. The
 * gas is drawn by bh_voxel_binaries.h.
 *
 * What is taken from measurements, and what is not:
 *
 * xray-binary, after Cygnus X-1. Masses 21.2 and 40.6 Msun, separation 0.244
 *   au, supergiant radius 22.3 Rsun, period 5.6 d (Miller-Jones et al. 2021,
 *   doi:10.1126/science.abb3363). The separation to star radius ratio, the
 *   Roche shape, the path of the stream (restricted three-body problem) and
 *   the ratio of wind to orbital speed follow these. The wind is denser toward
 *   the hole (Friend and Castor 1982, doi:10.1086/160340). ARTISTIC: the hole
 *   and its disk are drawn about 13,000 times too large against the star, or
 *   nothing of them would be seen, and the stream is brighter than the wind.
 * precessing-jets, after SS 433. Jet speed 0.26 c, cone half angle 20 deg,
 *   precession 162.4 d, nodding 6.3 d, axis 78 deg from the line of sight
 *   (Margon 1984, doi:10.1146/annurev.aa.22.090184.002451; Eikenberry et al.
 *   2001, doi:10.1086/323380). Every blob flies straight, and the light travel
 *   time that stretches the near jet is included (Hjellming and Johnston 1981,
 *   doi:10.1086/183571). ARTISTIC: the disk, the star and the W50 nebula
 *   (about 200 pc) are brought to one scale with the corkscrew.
 * colliding-winds, after WR 104 (period 241.5 d, dust at 1,220 km/s, nearly
 *   circular; Tuthill et al. 2008, doi:10.1086/527286) and WR 140 (period 7.93
 *   yr, eccentricity 0.90; Lau et al. 2022, doi:10.1038/s41550-022-01812-x).
 *   Dust leaves on the wall of the shock cone and flies straight, which makes
 *   the pinwheel or the nested arcs. ARTISTIC: infrared light is shown as
 *   visible color and the two stars are drawn too large and too far apart.
 * The camera path varies from visit to visit; it is not the view from Earth. */
#ifndef BH_EXOTIC_BINARIES_H
#define BH_EXOTIC_BINARIES_H
#include "blackhole_scenes.h"
#include <stdio.h>

#define BHX_XRAY_SEPARATION 44.f  /* in drawn r_s */
#define BHX_XRAY_STAR 18.6f       /* 22.3 Rsun in units of 52.5 Rsun, times the separation */
#define BHX_XRAY_STAR_MASS .657f  /* the star's part of the total mass */
#define BHX_XRAY_DISK 12.f
#define BHX_XRAY_PERIOD 96.
#define BHX_JET_PERIOD 26.        /* one precession */
#define BHX_JET_ORBIT 15.
#define BHX_JET_PITCH 17.f        /* one turn of the corkscrew, in scene units */
#define BHX_JET_TURNS 4
#define BHX_JET_CONE .349f
#define BHX_JET_BETA .26f
#define BHX_WIND_PERIOD 22.
#define BHX_WIND_PITCH 14.f
#define BHX_WIND_TURNS 5
#define BHX_WR140_ECC .8993
/* Real length of one turn: speed times period. */
#define BHX_JET_PITCH_KM 1.0936e12
#define BHX_WR104_PITCH_KM 2.5456e10
#define BHX_WR140_PITCH_KM 6.503e11

static inline int bhx_scene(int scene) {
    return scene == BH_SC_XRAY || scene == BH_SC_JETS || scene == BH_SC_WINDS;
}

typedef struct {
    float distance, tilt, azimuth, target[3];
    float phase;    /* orbit angle of the companion */
    float star[4];  /* companion position and radius */
    float close;    /* 0 the wide view .. 1 the near one */
} BhxView;

/* Angle on the orbit (true anomaly) at orbit fraction u for eccentricity e. */
static inline double bhx_true_anomaly(double u, double e) {
    double m = 2. * M_PI * (u - floor(u + .5)), x = m + e * sin(m);
    for (int i = 0; i < 12; i++) x -= fmax(-.6, fmin(.6, (x - e * sin(x) - m) / (1. - e * cos(x))));
    return 2. * atan2(sqrt(1. + e) * sin(.5 * x), sqrt(1. - e) * cos(.5 * x));
}

/* 0 most of the time, 1 for the near view, once per period. */
static inline float bhx_near(double t, double period, double from, double to) {
    double u = t / period - floor(t / period);
    return (float)(bhs_sstep(from, from + .16, u) * (1. - bhs_sstep(to, to + .16, u)));
}

/* The camera's near pass comes once in each of these. */
#define BHX_XRAY_CAMERA 78.
#define BHX_JET_CAMERA 84.
#define BHX_WIND_CAMERA 80.
/* Seconds until one of these scenes has shown its orbit and its near pass. */
static inline double bhx_length(int scene) {
    return scene == BH_SC_XRAY ? BHX_XRAY_PERIOD : scene == BH_SC_JETS ? BHX_JET_CAMERA
         : scene == BH_SC_WINDS ? BHX_WIND_CAMERA : 0.;
}

/* Where the stars and the camera are. incl < 0: the scene's own tilt. */
static inline void bhx_view(const BhSceneCfg *c, int variant, double t, float incl, BhxView *v) {
    float start = 6.2831853f * bhs_u(c->seed, 0, 40);
    memset(v, 0, sizeof *v);
    if (c->scene == BH_SC_XRAY) {
        float w = v->close = bhx_near(t, BHX_XRAY_CAMERA, .42, .74);
        v->phase = start + (float)fmod(2. * M_PI * t / BHX_XRAY_PERIOD, 2. * M_PI);
        v->star[0] = BHX_XRAY_SEPARATION * cosf(v->phase);
        v->star[1] = BHX_XRAY_SEPARATION * sinf(v->phase);
        v->star[3] = BHX_XRAY_STAR;
        /* The camera turns with the pair. Near the hole it looks past it at
         * the star. */
        float side = 1.45f + .38f * sinf(.071f * (float)t);
        v->azimuth = v->phase + side + (2.74f - side) * w;
        v->tilt = 1.17f + .09f * sinf(.053f * (float)t) + .10f * w;
        v->distance = expf(logf(112.f) + (logf(37.f) - logf(112.f)) * w);
        for (int i = 0; i < 2; i++) v->target[i] = v->star[i] * (.44f * (1.f - w) + .06f * w);
    } else if (c->scene == BH_SC_JETS) {
        float w = v->close = bhx_near(t, BHX_JET_CAMERA, .52, .74);
        v->phase = start + (float)fmod(2. * M_PI * t / BHX_JET_ORBIT, 2. * M_PI);
        v->azimuth = 1.571f + .21f + .16f * sinf(.045f * (float)t);
        v->tilt = 1.30f + .16f * sinf(.034f * (float)t + 1.f);
        v->distance = expf(logf(132.f) + (logf(46.f) - logf(132.f)) * w);
    } else {
        float w = v->close = bhx_near(t, BHX_WIND_CAMERA, .55, .76);
        double e = variant ? BHX_WR140_ECC : 0., u = t / BHX_WIND_PERIOD;
        double f = variant ? bhx_true_anomaly(u, e) : 2. * M_PI * (u - floor(u));
        v->phase = (float)f;
        /* The drawn pair keeps an open orbit: at the true eccentricity the
         * two stars would overlap. */
        v->star[3] = variant ? 2.6f * (1.f - .45f * cosf(v->phase)) : 2.5f;
        v->azimuth = start + .012f * (float)t;
        v->tilt = .62f + .26f * sinf(.041f * (float)t);
        v->distance = expf(logf(118.f) + (logf(21.f) - logf(118.f)) * w);
    }
    /* 0 the framing above, 1 from high over the orbit, 2 low and close. */
    int path = bhv_look(c->seed, BHV_PATH, 3);
    if (path == 1) {
        v->tilt = .40f + .10f * sinf(.047f * (float)t);
        v->distance *= 1.06f;
    } else if (path == 2) {
        v->tilt = 1.50f + .05f * sinf(.057f * (float)t);
        v->distance *= c->scene == BH_SC_XRAY ? .96f : .74f;
        v->azimuth += c->scene == BH_SC_WINDS ? 1.1f : .55f;
    }
    /* WR 104 is seen nearly pole on, and only from there is its spiral one. */
    if (c->scene == BH_SC_WINDS && !variant) {
        v->tilt = .46f + .10f * sinf(.041f * (float)t);
        v->distance = expf(logf(118.f) + (logf(64.f) - logf(118.f)) * v->close);
    }
    if (incl >= 0.f) v->tilt = fmaxf(.05f, fminf(3.09f, incl));
}

/* A short status line for the overlay (at most 25 characters). */
static inline const char *bhx_status(int scene, int variant, double t, char *text, size_t size,
                                     double *value, double *period) {
    double u = t / (scene == BH_SC_XRAY ? BHX_XRAY_PERIOD : scene == BH_SC_JETS ? BHX_JET_PERIOD : BHX_WIND_PERIOD);
    u -= floor(u);
    if (scene == BH_SC_XRAY) {
        *period = 5.6; *value = round(*period * u * 10.) / 10.;
        snprintf(text, size, "day %.1f of %.1f, hole big", *value, *period);
        return "orbit-day";
    }
    if (scene == BH_SC_JETS) {
        *period = 162.; *value = floor(*period * u);
        snprintf(text, size, "day %.0f/%.0f, orbit slow", *value, *period);
        return "jet-day";
    }
    if (variant) {
        *period = 7.9; *value = round(7.93 * u * 10.) / 10.;
        snprintf(text, size, "year %.1f/%.1f, stars big", *value, *period);
        return "wind-year";
    }
    *period = 241.; *value = floor(241.5 * u);
    snprintf(text, size, "day %.0f/%.0f, stars big", *value, *period);
    return "wind-day";
}

/* The scale reference of the scenes without a visible hole: the orbit of
 * Neptune against one turn of the jets or of the dust. */
static inline double bhx_turn_km(int scene, int variant) {
    return scene == BH_SC_JETS ? BHX_JET_PITCH_KM : variant ? BHX_WR140_PITCH_KM : BHX_WR104_PITCH_KM;
}
static inline float bhx_turn_units(int scene) {
    return scene == BH_SC_JETS ? BHX_JET_PITCH : BHX_WIND_PITCH;
}

#endif
