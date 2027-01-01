/* SPDX-License-Identifier: Apache-2.0 */
/* Core collapse supernova and gamma-ray burst: the part that needs no GPU.
 * Timelines, cameras, the status line and the scale reference. The gas is
 * drawn by bh_voxel_collapse.h.
 *
 * What is taken from measurements or theory, and what is not:
 *
 * core-collapse. A star above about 8 solar masses ends as shells of ever
 *   heavier elements around an iron core. MODELED: burning times (silicon 18
 *   days for 15 Msun), an iron core of about 1.5 Msun and the size of the
 *   Earth that falls in at up to a quarter of the speed of light in less than
 *   a second, the bounce at nuclear density, the stalled shock and its
 *   neutrino heating (Woosley and Janka 2005, doi:10.1038/nphys172; Janka
 *   2012, doi:10.1146/annurev-nucl-102711-094901: the shock halts at 100 to
 *   150 km). The shock needs about a day to the surface of a red supergiant
 *   (Kistler et al. 2013, doi:10.1088/0004-637X/778/1/81). OBSERVED: Type II
 *   shows hydrogen, Ib none but helium, Ic neither; red supergiants are seen
 *   to explode as Type II (Smartt 2009,
 *   doi:10.1146/annurev-astro-082708-101737); broad-lined Ic come with long
 *   gamma-ray bursts (Cano et al. 2017, doi:10.1155/2017/8929054); neutrinos
 *   and JWST lines point to a neutron star in SN 1987A (Fransson et al. 2024,
 *   doi:10.1126/science.adj5796). CALCULATED here: age = radius / speed.
 *   ARTISTIC: the shells inside the star are drawn far too thick (the iron
 *   core would be a speck), one color stands for each element, neutrinos are
 *   drawn as sparks, time runs ever faster, the gas parts to show what is
 *   left. Ic leaves a black hole here, II and Ib a neutron star: which star
 *   leaves which is not settled.
 * grb, long. MODELED: the collapsar (MacFadyen and Woosley 1999,
 *   doi:10.1086/307790): the core falls to a black hole, a disk feeds two jets
 *   that need about 10 s to drill out (Bromberg et al. 2012,
 *   doi:10.1088/0004-637X/749/2/110). OBSERVED: the star also explodes as a
 *   broad-lined Ic supernova, brightest about 13 days after the burst
 *   (spread 2.7 days; Cano et al. 2017, doi:10.1155/2017/8929054).
 * grb, short, drawn at about half speed around the merger. OBSERVED: gamma
 *   rays 1.74 s after the merger GW170817 (Abbott
 *   et al. 2017, doi:10.3847/2041-8213/aa920c), a kilonova that turned from
 *   blue to red within days (Villar et al. 2017,
 *   doi:10.3847/2041-8213/aa9c84), a narrow jet seen from about 20 degrees
 *   (Mooley et al. 2018, doi:10.1038/s41586-018-0486-3) and an afterglow that
 *   peaked at 155 days (Makhathini et al. 2021, doi:10.3847/1538-4357/ac1ffc).
 * grb, both. The jets are narrow: long bursts mostly 4 to 10 degrees
 *   (Goldstein et al. 2016, doi:10.3847/0004-637X/818/1/18), short ones 6.1
 *   (+9.3 -3.2) degrees (Rouco Escorial et al. 2023, arXiv:2210.05695). So one
 *   long burst in 75 +- 25 (Guetta et al. 2005, doi:10.1086/423125) to 500
 *   (Frail et al. 2001, doi:10.1086/338119) points at us, one short burst in
 *   25 (Fong et al. 2015, doi:10.1088/0004-637X/815/2/102) to 180 (6.1
 *   degrees). CALCULATED here: the
 *   direction of a random burst, even over the sphere, and how faint its jet
 *   looks from there: a sharp-edged jet of Lorentz factor 100, brightness as
 *   the cube of the Doppler ratio (Granot et al. 2002, doi:10.1086/340991).
 *   Real jets have soft edges and are brighter off the beam. The peak of the
 *   afterglow falls through X-rays, visible light and radio (Sari et al. 1998,
 *   doi:10.1086/311269). ARTISTIC: blue, gold and red stand for those three,
 *   jets are drawn visible from the side (the long burst is watched from the
 *   side until its jets break out and then from down the jet, a rare aim;
 *   beside the birth, in the comparison, from down the jet throughout), the
 *   gamma-ray flash washes the whole picture, star, supernova and jets share one
 *   picture though their sizes differ by many powers of ten.
 *
 * GRB 221009A: redshift 0.151 (Malesani et al. 2025,
 *   doi:10.1051/0004-6361/202346146), light travel time 1.9 billion years, a
 *   once in 10,000 years event (Burns et al. 2023,
 *   doi:10.3847/2041-8213/acc39c), jet half angle about 0.8 degrees (LHAASO
 *   2023, doi:10.1126/science.adg9328).
 *
 * No flashes: every light rises and falls once over seconds, and the burst
 * that points at the viewer is held to a small part of the picture. */
#ifndef BH_EXOTIC_COLLAPSE_H
#define BH_EXOTIC_COLLAPSE_H
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { BHCL_AUTO, BHCL_II, BHCL_IB, BHCL_IC };
enum { BHCL_LONG = 1, BHCL_SHORT };
enum { BHCL_RANDOM_VIEW, BHCL_AIMED };
enum { BHCL_EVENT_NONE, BHCL_EVENT_221009A, BHCL_EVENT_170817A };

/* The timelines are written in these seconds and stretched to the cycle. */
#define BHCL_CYCLE 118.
#define BHCL_GRB_CYCLE 112.
#define BHCL_FAR_OUT 10.     /* the burst, seen from far away (bh_grb_far.h) */
#define BHCL_FAR_CYCLE 96.
#define BHCL_FALL 26.        /* the iron core gives way */
#define BHCL_BOUNCE 27.6
#define BHCL_REVIVE 35.      /* the stalled shock moves again */
#define BHCL_BREAKOUT 45.    /* it reaches the surface */
#define BHCL_RELIC 92.       /* the flight to what is left */
/* The jets leave the star. The cut star is the only view of the engine, so it
 * is held, at one size, for most of half a minute before they do. */
#define BHCL_LONG_OUT 26.
#define BHCL_MERGE 22.       /* the neutron stars touch */
#define BHCL_SN_PEAK_DAYS 13. /* a long burst's supernova, Cano et al. 2017 */
/* The merger is drawn at about half speed: the gamma rays come 3.6 scene
 * seconds after contact and stand for the measured 1.74 s. */
#define BHCL_SHORT_OUT 25.6
#define BHCL_JET_START 1.74  /* scene seconds from contact to the first jet */
#define BHCL_JET_DEG 6.      /* half opening angle of the model jet */
#define BHCL_LORENTZ 100.
/* Widest scale ring drawn while a cut star fills the picture, in half short
 * sides. */
#define BHCL_RING_OVER_STAR .3f
#define BHCL_WEDGE .96f      /* half angle of the cut, rad */
#define BHCL_AU_RSUN 215.03
#define BHCL_NEPTUNE_RSUN 6466.

static inline int bhcl_scene(int scene) {
    return scene == BH_SC_COLLAPSE || scene == BH_SC_GRB || scene == BH_SC_GRB_FAR;
}

/* auto is settled once from the seed, so overlays and picture agree. */
static inline int bhcl_pick_type(int option, uint32_t seed) {
    return option ? option : BHCL_II + (int)(2.999f * bhs_u(seed, 0, 711));
}
static inline int bhcl_pick_kind(int option, uint32_t seed) {
    (void)seed; /* the scene shows the brightest kind unless the other is asked for */
    return option ? option : BHCL_LONG;
}
static inline int bhcl_type(const BhSceneCfg *c) { return c->sn_type ? c->sn_type : BHCL_II; }
static inline int bhcl_kind(const BhSceneCfg *c) { return c->grb_kind ? c->grb_kind : BHCL_LONG; }

/* Model stars: radius in Suns, speed of the fastest gas shown in km/s. */
static inline double bhcl_star_rsun(int type) { return type == BHCL_II ? 600. : type == BHCL_IB ? 4. : 1.; }
static inline double bhcl_speed(int type) { return type == BHCL_II ? 9000. : type == BHCL_IB ? 12000. : 15000.; }

/* 0 below a, 1 above b, with no jump in slope or bend. */
static inline double bhcl_step(double a, double b, double x) {
    double t = (x - a) / (b - a);
    t = t < 0. ? 0. : t > 1. ? 1. : t;
    return t * t * t * (t * (t * 6. - 15.) + 10.);
}
static inline double bhcl_clock(const BhSceneCfg *c, double ts) {
    double base = c->scene == BH_SC_GRB ? BHCL_GRB_CYCLE : c->scene == BH_SC_GRB_FAR ? BHCL_FAR_CYCLE : BHCL_CYCLE;
    return c->cycle > 0. ? ts * base / c->cycle : ts;
}

/* ---- the direction of a burst ---- */

/* Angle between the nearer jet and the line of sight, degrees. A burst has no
 * preferred direction, so cos(angle) is even over 0..1. */
static inline double bhcl_random_angle(uint32_t seed, long k) {
    double u = bhs_u(seed, (int)(k & 0x7fffffff), 713);
    return acos(1. - u) * 180. / M_PI;
}
static inline double bhcl_view_angle(const BhSceneCfg *c, long k) {
    if (c->grb_event == BHCL_EVENT_170817A) return 20.;
    if (c->grb_event == BHCL_EVENT_221009A) return .5; /* inside a jet of 0.8 degrees */
    /* The long burst is seen from far away down its jet, inside the beam. */
    if (bhcl_kind(c) == BHCL_LONG) return 4.;
    if (c->grb_view == BHCL_AIMED) return 2.5;
    return bhcl_random_angle(c->seed, k);
}
/* Chance that one of the two jets of a random burst covers us. */
static inline double bhcl_hit_chance(double half_angle_deg) { return 1. - cos(half_angle_deg * M_PI / 180.); }
/* log10 of the brightness of the jet against the view from inside the beam. */
static inline double bhcl_dimming(double angle_deg) {
    double off = (angle_deg - BHCL_JET_DEG) * M_PI / 180., beta = sqrt(1. - 1. / (BHCL_LORENTZ * BHCL_LORENTZ));
    if (off <= 0.) return 0.;
    return 3. * log10((1. - beta) / (1. - beta * cos(off)));
}

/* ---- core collapse. Unit length: the radius of the star. ---- */
typedef struct {
    double t;
    double open;      /* half angle of the cut */
    double star;      /* opacity of the star */
    double swell;     /* its size, 1 until breakout */
    double heat;      /* of the surface as the shock arrives */
    double core;      /* radius of the iron core as drawn */
    double core_heat;
    double infall;    /* 0..1 */
    double shock;     /* its radius, 0 = none */
    double gain;      /* neutrino heating of the bubble */
    double neutrinos; /* 0..1 */
    double since;     /* seconds after breakout */
    double radius;    /* of the ejecta, 0 before */
    double age_s;     /* real seconds since the collapse */
    double relic;     /* how much of what is left shows */
    double relic_range; /* camera to it, Schwarzschild radii */
    double distance;  /* camera to the center */
} BhcStar;

static inline void bhcl_star(int type, double t, BhcStar *s) {
    memset(s, 0, sizeof *s);
    s->t = t;
    s->open = BHCL_WEDGE * bhcl_step(5., 11., t);
    s->swell = 1. + .25 * bhcl_step(44., 48., t);
    s->star = 1. - bhcl_step(45., 47.6, t);
    s->heat = bhcl_step(42., 46., t);
    double fall = bhcl_step(BHCL_FALL, BHCL_BOUNCE, t);
    s->core = .10 - .078 * fall;
    s->core_heat = .15 + .85 * fall;
    s->infall = bhcl_step(25., 27., t) * (1. - bhcl_step(BHCL_REVIVE, 38., t));
    if (t > BHCL_BOUNCE) {
        double sway = .010 * sin(1.9 * (t - 29.)) * bhcl_step(29., 31., t) * (1. - bhcl_step(34., 36., t));
        double stalled = .024 + .066 * (1. - exp(-(t - BHCL_BOUNCE) / .55)) + sway;
        double z = (t - BHCL_REVIVE) / (BHCL_BREAKOUT - BHCL_REVIVE);
        z = z < 0. ? 0. : z > 1.06 ? 1.06 : z;
        s->shock = stalled * exp(log(1. / .09) * (z * z * (2. - z)));
        s->gain = bhcl_step(28.5, 33., t);
    }
    /* Most of the neutrinos leave within about ten seconds. */
    s->neutrinos = bhcl_step(BHCL_BOUNCE - .4, BHCL_BOUNCE + 1.2, t) * (1. - bhcl_step(33., 43., t));
    s->since = t - BHCL_BREAKOUT;
    if (s->since > 0.) {
        /* Free flight, time running ever faster: r = v t. */
        double end = BHCL_CYCLE - BHCL_BREAKOUT, z = s->since / end;
        double day = type == BHCL_II ? 130. : 60.;
        double gain = log(day * 86400. * bhcl_speed(type) / (bhcl_star_rsun(type) * BHB_RSUN_KM));
        double s0 = .25 * end / gain;
        if (s0 > 2.6) s0 = 2.6;
        z = z > 1. ? 1. : z;
        s->radius = exp(gain * (z * (1. - z) * (1. - z) * s0 + z * z * (3. - 2. * z) + .2 * z * z * (z - 1.)));
        s->age_s = s->radius * bhcl_star_rsun(type) * BHB_RSUN_KM / bhcl_speed(type);
    }
    s->relic = bhcl_step(BHCL_RELIC, BHCL_RELIC + 7., t);
    s->relic_range = exp(log(900.) + (log(21.) - log(900.)) * bhcl_step(BHCL_RELIC - 1., BHCL_CYCLE - 6., t));
    /* The whole cut star is in the picture for as long as there is a star:
     * no approach to the core, and the draw back starts before it swells. A
     * star of radius 1 at 2.65 spans 0.82 of the short side. */
    double close = 3.1 - .45 * bhcl_step(0., 7., t) + .75 * bhcl_step(41., 46., t);
    double wide = bhcl_step(0., 2.5, s->since) * s->radius * (2.15 - .75 * bhcl_step(58., 86., t)) * (1. - .72 * bhcl_step(BHCL_RELIC - 4., BHCL_CYCLE - 4., t));
    s->distance = pow(pow(close, 4.) + pow(wide, 4.), .25);
}

/* ---- gamma-ray burst. Unit length: the star, or one neutron star. ---- */
typedef struct {
    double t, out;    /* second the jets come out */
    /* the star of a long burst */
    double open, star, swell, core, infall;
    /* the neutron stars of a short one */
    double sep, turn, melt, shrink, tail, tail_light;
    double hole;      /* radius of the black hole in units, 0 = none */
    double disk;
    double jet;       /* strength 0..1 */
    double head;      /* length of each jet */
    double prompt;    /* 0..1, the gamma-ray phase */
    double glow;      /* afterglow 0..1 */
    double band;      /* 0 X-rays, 1 visible, 2 radio */
    double spread;    /* half angle of the shock front, rad */
    double ball;      /* radius of the supernova or kilonova, 0 = none */
    double ball_light, red;
    double age_s;     /* since the burst, as seen on Earth */
    double nova;      /* 0..1, the supernova of a long burst at its brightest */
    double angle;     /* camera from the jet axis, degrees */
    double view;      /* the angle the burst has for us, degrees */
    double inside;    /* 0..1, how far the camera is in the beam */
    double distance;
} BhcBurst;

static inline void bhcl_burst(const BhSceneCfg *c, double t, long k, BhcBurst *s) {
    int brief = bhcl_kind(c) == BHCL_SHORT;
    memset(s, 0, sizeof *s);
    s->t = t;
    double out = s->out = brief ? BHCL_SHORT_OUT : BHCL_LONG_OUT, after = t - out, start, first;
    if (brief) {
        double phase, rate, d = t - BHCL_MERGE;
        bhb_inspiral(7., 2., 7., BHCL_MERGE, t, &s->sep, &phase, &rate);
        s->turn = phase + (d > 0. ? rate * 2.5 * (1. - exp(-d / 2.5)) : 0.);
        if (d > 0.) s->sep = 2. - 1.5 * bhcl_step(0., 1.6, d);
        s->melt = .06 + .9 * bhcl_step(-2.5, .8, d);
        s->shrink = 1. - bhcl_step(1.2, 2.4, d);
        s->tail = bhcl_step(-3., 5., d);
        s->tail_light = bhcl_step(-2.6, 0., d) * (1. - bhcl_step(4., 13., d));
        s->hole = .67 * bhcl_step(1., 2.2, d);
        s->disk = bhcl_step(1.6, 4., d);
        /* The jet starts here; its gamma rays are drawn once it has broken out
         * of the ejecta (at `out`), not while it is still inside. */
        start = BHCL_MERGE + BHCL_JET_START; first = 3.;
        s->head = .6 + (first - .6) * bhcl_step(start, out, t);
        s->jet = bhcl_step(start, start + 1.5, t);
    } else {
        /* A burst is told by its jets, so they start within seconds; the
         * star's own collapse has its scene already. */
        s->open = 0.;
        s->swell = 1. + .2 * bhcl_step(out, out + 4., t);
        s->star = 1. - bhcl_step(out + .5, out + 4.5, t);
        start = 5.; first = 1.;
        s->head = .05 + .95 * bhcl_step(start - 1., out + .5, t);
        s->jet = bhcl_step(start, start + 2., t);
    }
    double end = BHCL_GRB_CYCLE - out;
    if (after > 0.) {
        /* The jets run ahead of everything; the picture follows them. */
        s->head = first * exp(3.6 * (1. - exp(-after / 9.)) * after / (after + 1.5));
        double z = after / end;
        s->age_s = 1. + after;
        double last = (c->grb_event == BHCL_EVENT_170817A ? 230. : 60.) * 86400., from = 18.;
        if (after > from - 1.) {
            double y = (after - from + 1.) / (end - from - 3.);
            y = y > 1. ? 1. : y;
            /* Real time first, then ever faster. */
            double s0 = (end - from - 3.) / from / log(last / from);
            s->age_s = from * exp(log(last / from) * (y * (1. - y) * (1. - y) * s0 + y * y * (3. - 2. * y)));
        }
        s->prompt = bhcl_step(0., 4.2, after) * (1. - bhcl_step(brief ? 5. : 11., brief ? 13.5 : 21., after));
        s->glow = bhcl_step(3., 13., after) * (1. - .62 * bhcl_step(.45, .97, z));
        double days = log10(s->age_s / 86400.);
        s->band = bhcl_step(-2.6, -.6, days) + bhcl_step(.2, 1.6, days);
        s->spread = BHCL_JET_DEG * M_PI / 180. * (1.15 + 3.6 * bhcl_step(.35, 1., z));
        s->ball = (brief ? 1.2 : 1.) + (brief ? .30 : .20) * (s->head - first);
        s->ball_light = bhcl_step(brief ? -1. : 1., 7., after) * (brief ? 1. - .75 * bhcl_step(.55, .95, z) : 1. - .35 * bhcl_step(.6, 1., z));
        s->red = brief ? bhcl_step(-.5, .9, days) : .8 * bhcl_step(1.2, 1.9, days);
        s->jet *= 1. - .85 * bhcl_step(12., 34., after);
        if (!brief) { /* even in the logarithm of the age: up from day 2, gone by day 50 */
            double peak = log10(BHCL_SN_PEAK_DAYS);
            s->nova = bhcl_step(peak - .8, peak, days) * (1. - bhcl_step(peak, peak + .6, days));
        }
    }
    s->view = bhcl_view_angle(c, k);
    s->angle = s->view;
    if ((brief ? c->grb_view == BHCL_AIMED : !c->grb_steady) && c->grb_event != BHCL_EVENT_170817A) {
        /* From the side first, then into the beam, and out again when the jet
         * has slowed and its light is no longer narrow. */
        s->angle = 62. - (62. - s->view) * bhcl_step(out - 7., out + .5, t) + 50. * bhcl_step(out + 40., out + 64., t);
    }
    s->inside = 1. - bhcl_step(BHCL_JET_DEG, 3.5 * BHCL_JET_DEG, s->angle);
    double near_part = brief ? 15. - 5.5 * bhcl_step(0., 20., t) + 1.5 * bhcl_step(22., 26., t)
                        : (11. - bhcl_step(0., 4., t)) * s->swell; /* from far off: the star is small */
    /* A long burst lets the jets break the surface before it draws back. */
    double wide = after > 0. ? bhcl_step(0., brief ? 3. : 6., after) * s->head * 2.5 : 0.;
    s->distance = pow(pow(near_part, 4.) + pow(wide, 4.), .25);
}

/* The light of the burst toward a viewer in the beam, 0..1. Rises over
 * four seconds, falls over eight or more (docs/grb-scene-design.md, R1). */
static inline double bhcl_glare(const BhSceneCfg *c, const BhcBurst *s) {
    /* A viewer outside the jet is told the gamma rays miss, so none are drawn.
     * GRB 170817A did send us a faint signal from 20 degrees off. */
    int hit = s->view <= BHCL_JET_DEG || c->grb_event == BHCL_EVENT_170817A;
    return hit ? bhb_flash_gain(c->grb_burst) * s->prompt * s->inside : 0.;
}

/* One pulse: a fast rise and an exponential tail, the common shape of a
 * gamma-ray burst pulse (Norris et al. 2005, doi:10.1086/430294). The times in
 * scene seconds are chosen for the picture, not measured. */
static inline double bhcl_pulse(double since, double rise, double decay) {
    if (since <= 0.) return 0.;
    return since < rise ? bhcl_step(0., rise, since) : exp(-(since - rise) / decay);
}

/* The long burst's flash, 0..1, when its gamma rays are drawn: the brightest
 * light of any scene (long bursts include the brightest recorded, GRB 221009A;
 * Burns et al. 2023). It is beamed, full to a viewer in the jet. ARTISTIC: from
 * the side a real jet would be far fainter than the part kept here. With
 * flashing reduced it swells slowly and stays low. A short burst, the merger of
 * two neutron stars, keeps its kilonova picture and has none. */
static inline double bhcl_flash(const BhSceneCfg *c, const BhcBurst *s) {
    double after = s->t - s->out, aim = .45 + .55 * s->inside;
    if (bhcl_kind(c) == BHCL_SHORT) return 0.;
    if (c->grb_burst == BH_BIRTH_FLASH_OFF) return .15 * aim * bhcl_pulse(after, 2.5, 3.);
    return aim * bhcl_pulse(after, .25, 1.8);
}

static inline void bhcl_far_camera(const BhSceneCfg *c, double t, BhbCamera *cam); /* bh_grb_far.h */

static inline void bhcl_camera(const BhSceneCfg *c, double ts, long k, BhbCamera *cam) {
    double t = bhcl_clock(c, ts), polar, distance;
    float az;
    if (c->scene == BH_SC_COLLAPSE) {
        BhcStar s;
        bhcl_star(bhcl_type(c), t, &s);
        distance = s.distance;
        az = .38f + .3f * (bhs_u(c->seed, 0, 715) - .5f) - .010f * (float)t;
        polar = 1.24 + .10 * sin(.05 * t);
    } else if (c->scene == BH_SC_GRB_FAR) {
        bhcl_far_camera(c, t, cam);
        return;
    } else {
        BhcBurst s;
        bhcl_burst(c, t, k, &s);
        distance = s.distance;
        az = .30f + .008f * (float)t;
        polar = s.angle * M_PI / 180.;
        if (polar < .02) polar = .02;
    }
    float sp = (float)sin(polar), zero[3] = {0.f, 0.f, 0.f};
    cam->pos[0] = (float)distance * sp * cosf(az); cam->pos[1] = (float)distance * sp * sinf(az);
    cam->pos[2] = (float)(distance * cos(polar));
    bhb_look(cam, zero);
}

/* ---- what the overlays say ---- */

static inline void bhcl_age(char *out, size_t n, const char *what, double s) {
    if (s < 100.) snprintf(out, n, "%s, second %.0f", what, s);
    else if (s < 5400.) snprintf(out, n, "%s, minute %.0f", what, s / 60.);
    else if (s < 172800.) snprintf(out, n, "%s, hour %.0f", what, s / 3600.);
    else snprintf(out, n, "%s, day %.0f", what, s / 86400.);
}

#include "bh_grb_far.h"

static inline const char *bhcl_status(const BhSceneCfg *c, double ts, long k, char *out, size_t n, double *value) {
    *value = 0.;
    double t = bhcl_clock(c, ts);
    if (c->scene == BH_SC_COLLAPSE) {
        int type = bhcl_type(c);
        BhcStar s;
        bhcl_star(type, t, &s);
        if (t < 11.) {
            snprintf(out, n, "%s", type == BHCL_II ? "star with hydrogen: II" : type == BHCL_IB ? "no hydrogen left: Ib" : "no H, no helium: Ic");
            return "progenitor";
        } else if (t < BHCL_FALL) {
            snprintf(out, n, "silicon burns, last weeks");
            return "silicon";
        } else if (t < BHCL_BOUNCE) {
            snprintf(out, n, "core falls in, under 1 s");
            return "falling";
        } else if (t < 29.5) {
            snprintf(out, n, "core bounces");
            return "bounce";
        } else if (t < BHCL_REVIVE) {
            snprintf(out, n, "neutrinos heat the shock");
            return "heating";
        } else if (t < BHCL_BREAKOUT) {
            snprintf(out, n, "%s", type == BHCL_II ? "shock climbs, about 1 day" : type == BHCL_IB ? "shock climbs, minutes" : "shock climbs, a minute");
            return "rising";
        } else if (t < BHCL_RELIC + 3.) {
            bhcl_age(out, n, type == BHCL_II ? "Type II" : type == BHCL_IB ? "Type Ib" : "Type Ic", s.age_s);
            *value = s.age_s;
            return "explosion";
        } else {
            snprintf(out, n, "%s", type == BHCL_IC ? "left: a black hole" : "left: a neutron star");
            return type == BHCL_IC ? "relic-hole" : "relic-star";
        }
    }
    if (c->scene == BH_SC_GRB_FAR) return bhcl_far_status(c, t, k, out, n, value);
    BhcBurst s;
    bhcl_burst(c, t, k, &s);
    double after = t - s.out;
    if (bhcl_kind(c) == BHCL_SHORT) {
        if (t < BHCL_MERGE - .5) { snprintf(out, n, "short burst: two stars"); return "spiral"; }
        if (after < 0.) { snprintf(out, n, "short burst: they merge"); return "merge"; }
    } else {
        if (t < 2.) { snprintf(out, n, "long burst: core falls"); return "stripped"; }
        if (t < 5.) { snprintf(out, n, "long burst: a black hole"); return "formed"; }
        if (after < 0.) { snprintf(out, n, "long burst: jets drill out"); return "drilling"; }
    }
    if (after < 2. || (s.prompt > .25 && after < 16.)) {
        snprintf(out, n, "%s", c->grb_event == BHCL_EVENT_170817A ? "faint gamma rays reach us" : s.view <= BHCL_JET_DEG ? "gamma rays hit us" : "gamma rays miss us");
        return c->grb_event == BHCL_EVENT_170817A ? "gamma-faint" : s.view <= BHCL_JET_DEG ? "gamma-hit" : "gamma-miss";
    }
    *value = s.age_s;
    if (c->grb_event == BHCL_EVENT_170817A) { /* its jet was first seen, in X-rays, after nine days: Troja et al. 2017, doi:10.1038/nature24290 */
        bhcl_age(out, n, s.age_s < 9. * 86400. ? "kilonova" : "late afterglow", s.age_s);
        return s.age_s < 9. * 86400. ? "kilonova" : "late";
    }
    if (s.nova > .6) { bhcl_age(out, n, "supernova", s.age_s); return "supernova"; }
    bhcl_age(out, n, s.band < .5 ? "X-ray glow" : s.band < 1.5 ? "visible glow" : "radio glow", s.age_s);
    return s.band < .5 ? "xray" : s.band < 1.5 ? "visible" : "radio";
}

/* The scale reference; m->bare = words only. Returns 0 when nothing fits. */
static inline int bhcl_mark(const BhSceneCfg *c, double ts, long k, BhbMark *m) {
    double t = bhcl_clock(c, ts);
#define BHCL_LINE(...) snprintf(m->lines[m->count], sizeof m->lines[0], __VA_ARGS__), m->count++
    if (c->scene == BH_SC_COLLAPSE) {
        int type = bhcl_type(c);
        double suns = bhcl_star_rsun(type);
        BhcStar s;
        bhcl_star(type, t, &s);
        m->orbit = 1;
        if (t < 9.) {
            double ring = type == BHCL_II ? BHCL_AU_RSUN / suns : 1. / suns;
            m->radius = (float)(ring / (s.distance * BHB_TANGENT));
            if (type == BHCL_II) { BHCL_LINE("EARTH'S ORBIT TO SCALE"); BHCL_LINE("star is %.0f Suns wide", suns); }
            else if (type == BHCL_IB) { BHCL_LINE("THE SUN TO SCALE"); BHCL_LINE("star is %.0f Suns wide", suns); }
            else { BHCL_LINE("THE SUN TO SCALE"); BHCL_LINE("star is as wide"); }
        } else if (t < BHCL_BREAKOUT) {
            m->bare = 1;
            BHCL_LINE("SHELLS NOT TO SCALE");
            BHCL_LINE("%s", type == BHCL_II ? "H He C Ne O Si Fe" : type == BHCL_IB ? "He C Ne O Si Fe" : "C Ne O Si Fe");
            BHCL_LINE("one color per element");
            BHCL_LINE("%s", t < BHCL_BOUNCE ? "iron core: Earth-size" : "core now 60 km wide");
        } else if (t < BHCL_RELIC) {
            double r = s.radius * suns, unit = 1. / (s.distance * suns * BHB_TANGENT);
            if (r > .5 * BHCL_NEPTUNE_RSUN) {
                m->radius = (float)(BHCL_NEPTUNE_RSUN * unit); BHCL_LINE("SOLAR SYSTEM TO SCALE"); BHCL_LINE("ring = Neptune's orbit");
            } else if (r > 90.) {
                m->radius = (float)(BHCL_AU_RSUN * unit); BHCL_LINE("EARTH'S ORBIT TO SCALE"); BHCL_LINE("ring = Earth's orbit");
            } else {
                m->radius = (float)unit; BHCL_LINE("THE SUN TO SCALE"); BHCL_LINE("ring 1.39 million km wide");
            }
        } else if (t > BHCL_RELIC + 10.) {
            /* Model: 1.4 Msun, 12 km radius; or a hole of 5 Msun. */
            double rs_km = type == BHCL_IC ? 14.77 : 4.135;
            m->radius = (float)(10.8 / rs_km / (s.relic_range * BHB_TANGENT));
            BHCL_LINE("MANHATTAN TO SCALE"); BHCL_LINE("ring 21.6 km (13.4 mi)");
            BHCL_LINE("%s", type == BHCL_IC ? "hole of 5 Suns, a model" : "1.4 Suns, 24 km wide");
        } else return 0;
        /* The mark sits beside the middle: a wide ring lies across the cut
         * star, so it waits until the star has gone. */
        return m->radius < (s.star > 0. ? BHCL_RING_OVER_STAR : .6f);
    }
    if (c->scene == BH_SC_GRB_FAR) return bhcl_far_mark(c, t, k, m);
    BhcBurst s;
    bhcl_burst(c, t, k, &s);
    if (t < s.out - 3.) {
        m->orbit = 1;
        if (bhcl_kind(c) == BHCL_SHORT) {
            m->radius = (float)(10.8 / 12. / (s.distance * BHB_TANGENT));
            BHCL_LINE("MANHATTAN TO SCALE"); BHCL_LINE("ring 21.6 km (13.4 mi)");
        } else if (t < 5.) {
            m->radius = (float)(1. / (s.distance * BHB_TANGENT));
            BHCL_LINE("THE SUN TO SCALE"); BHCL_LINE("star is as wide");
        } else {
            m->bare = 1;
            BHCL_LINE("JETS STILL INSIDE"); BHCL_LINE("the star hides them");
        }
        return m->radius < (s.star > 0. ? BHCL_RING_OVER_STAR : .75f);
    }
    /* Where the burst points, and what that means. */
    m->bare = 1;
    double dim = bhcl_dimming(s.view);
    /* Only while it is well aside: on the way into the beam the camera is
     * nearly on the axis, and "from the side" would be wrong. The camera is
     * never nearer the axis than the view (bhcl_burst), so no fabs. */
    if (s.angle - s.view > 24.) {
        BHCL_LINE("NOW SEEN FROM THE SIDE");
        BHCL_LINE("we are %.*f deg off axis", s.view < 1. ? 1 : 0, s.view);
        BHCL_LINE("a hit is rare: 1 burst");
        BHCL_LINE("%s", bhcl_kind(c) == BHCL_SHORT ? "in 25 to 180 aims at us" : "in 75 to 500 aims at us");
        return 1;
    }
    if (c->grb_event == BHCL_EVENT_221009A) {
        BHCL_LINE("INSIDE A NARROW JET");
        BHCL_LINE("light took 1.9 billion yr");
        BHCL_LINE("once in 10,000 years");
        return 1;
    }
    BHCL_LINE("%.0f DEG FROM JET AXIS", s.view);
    if (c->grb_event == BHCL_EVENT_170817A) {
        BHCL_LINE("100 to 1M x fainter seen");
        BHCL_LINE("gamma rays 1.7 s late");
        BHCL_LINE("130 million light-years");
        return 1;
    }
    if (dim > -.05) BHCL_LINE("full brightness for us");
    else if (dim > -3.) BHCL_LINE("jet looks %.0f x fainter", pow(10., -dim));
    else BHCL_LINE("model: 10^%.0f x fainter", -dim);
    BHCL_LINE("a hit is rare: 1 burst");
    BHCL_LINE("%s", bhcl_kind(c) == BHCL_SHORT ? "in 25 to 180 aims at us" : "in 75 to 500 aims at us");
#undef BHCL_LINE
    return 1;
}
#endif
