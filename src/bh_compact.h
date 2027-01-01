/* SPDX-License-Identifier: Apache-2.0 */
/* bh_compact.h - the neutron star scenes: a pulsar in its wind nebula and the
 * giant flare of a magnetar. Timelines, camera, texts and scale, in plain C
 * with no GL; bh_compact_draw.h draws them.
 *
 * Both scenes exist only in the cell (voxel) renderer. The ray marcher has no
 * neutron star, so the engine keeps these scenes on the cells whatever the
 * render setting says (bhc_scene).
 *
 * What is physical (lengths in r_s of a 1.4 solar mass star, 4.14 km):
 *  - The star is 2.9 r_s in radius (12 km). Its surface is seen through its own
 *    light bending, so more than half of it shows (Beloborodov 2002).
 *  - Crab: 33.86 ms spin, 3.8e12 G, about 2 kpc away, born in 1054; synchrotron
 *    torus, inner ring and jets (Weisskopf et al. 2000; Hester 2008); a wind
 *    with an oblique current sheet (Coroniti 1990; Bogovalov 1999); filaments
 *    of supernova ejecta shaped by the Rayleigh-Taylor instability
 *    (Hester et al. 1996).
 *  - Magnetar: a twisted magnetosphere (Thompson, Lyutikov and Kulkarni 2002)
 *    that reconnects, a spike of a fraction of a second, then a pair fireball
 *    held on closed field lines that shrinks as it radiates (Thompson and
 *    Duncan 1995) and is seen once per turn. Values are those of SGR 1806-20 on
 *    2004 December 27: 7.56 s spin, a tail of about 380 s (Hurley et al. 2005;
 *    Palmer et al. 2005).
 * What is artistic: thirteen orders of magnitude between the Crab pulsar and its
 * nebula are folded into three, the wavelength of the wind's stripes among
 * them. Playback speed scales both spin periods. The flare tail also
 * follows the selected cycle length. The spike's rise is slowed so that it does
 * not flash; field lines and gamma rays are given visible colors.
 * Varied from visit to visit, all of it presentation: the camera path, the
 * angle drawn between the magnetic and spin axes (not
 * pinned down for either star here) and, for the magnetar, what is shown
 * before the giant flare: nothing, one short precursor burst (one was recorded
 * 142 s before the flare; Hurley et al. 2005) or a few short bursts, which
 * magnetars do emit (Woods and Thompson 2006, arXiv:astro-ph/0406133); their
 * times and strengths here are a model. */
#ifndef BH_COMPACT_H
#define BH_COMPACT_H
#include "blackhole_scenes.h"
#include "blackhole_objects.h"

#define BHC_MSUN 1.4           /* neutron star mass, solar masses */
#define BHC_STAR 2.9f          /* neutron star radius, r_s */
#define BHC_STAR_KM 12.        /* the same in km, for 1.4 solar masses */
#define BHC_PULSAR_TURN 5.     /* animation seconds per turn */
#define BHC_MAGNETAR_TURN 7.56 /* animation seconds per turn */
#define BHC_WAVE 30.f          /* stripe wavelength of the wind, r_s, compressed */
#define BHC_SHOCK 150.f        /* termination shock */
#define BHC_NEBULA_A 620.f     /* nebula half axes: across and along the spin */
#define BHC_NEBULA_C 820.f
#define BHC_NEBULA_LY 11.      /* its true long axis, light years */
#define BHC_FLARE_AT 34.       /* story time of the flare, of BHC_STORY */
#define BHC_STORY 100.
#define BHC_TAIL 54.           /* story seconds the fireball lasts */

static inline int bhc_scene(int scene) { return scene == BH_SC_PULSAR || scene == BH_SC_MAGNETAR; }

/* Largest impact parameter of light from the surface, r_s. */
static inline double bhc_star_edge(void) { return BHC_STAR / sqrt(1. - 1. / BHC_STAR); }
/* Tangent of the star's angular radius seen from D r_s. */
static inline double bhc_star_tangent(double D) {
    if (!(D > BHC_STAR * 1.05)) return 0.;
    double s = fmin(.999, bhc_star_edge() * sqrt(1. - 1. / D) / D);
    return s / sqrt(1. - s * s);
}

typedef struct { float distance, tilt, azimuth; } BhcCamera;

/* Share of the pulsar's dive (0 the whole nebula, 1 the star) at cycle phase u.
 * It is periodic and smooth, so the camera never cuts. */
static inline double bhc_dive(double u) {
    u -= floor(u);
    return u < .44 ? bhs_sstep(0., .44, u) : u < .62 ? 1. : 1. - bhs_sstep(.62, 1., u);
}

static inline double bhc_cycle(const BhSceneCfg *c) {
    return c->cycle > 0. ? c->cycle : BH_SC_CYCLE[c->scene];
}

static inline double bhc_screen_turn(int scene, double speed) {
    return (scene == BH_SC_PULSAR ? BHC_PULSAR_TURN : BHC_MAGNETAR_TURN) / speed;
}

static inline double bhc_tail_rate(const BhSceneCfg *c, double speed) {
    return 380. * BHC_STORY * speed / (BHC_TAIL * bhc_cycle(c));
}

static inline BhcCamera bhc_camera(const BhSceneCfg *c, double t) {
    BhcCamera cam;
    int path = bhv_look(c->seed, BHV_PATH, 3);
    if (c->scene == BH_SC_PULSAR) {
        /* 0 the dive from outside the nebula, 1 down the spin axis onto the
         * ring and torus, 2 edge-on beside the sweeping beams. */
        static const double far_at[3] = {1500., 560., 150.}, near_at[3] = {17., 80., 24.};
        double w = bhc_dive(t / bhc_cycle(c));
        cam.distance = (float)(exp(log(far_at[path]) + (log(near_at[path]) - log(far_at[path])) * w) * (1. + .05 * sin(.11 * t)));
        cam.tilt = (float)(path == 0 ? 1.10 + .16 * sin(.031 * t + .4) :
                           path == 1 ? .30 + .10 * sin(.029 * t) : 1.50 + .05 * sin(.043 * t));
        cam.azimuth = (float)(.6 + (path == 2 ? .012 : .024) * t);
    } else {
        /* 0 from above the strained patch's side, 1 over the magnetic pole,
         * 2 low and close, going around faster. */
        static const double mid[3] = {31., 37., 23.}, swing[3] = {4., 3., 2.};
        cam.distance = (float)(mid[path] + swing[path] * cos(2. * M_PI * t / bhc_cycle(c)));
        cam.tilt = (float)(path == 0 ? 1.22 + .15 * sin(.037 * t) :
                           path == 1 ? .45 + .12 * sin(.033 * t) : 1.55 + .04 * sin(.051 * t));
        cam.azimuth = (float)(.5 + (path == 2 ? .055 : .022) * t);
    }
    return cam;
}

/* Angle between the magnetic axis and the spin axis as drawn, radians. */
static inline float bhc_obliquity(const BhSceneCfg *c) {
    static const float pulsar[3] = {.85f, .40f, 1.30f}, magnetar[3] = {.62f, .25f, 1.05f};
    int k = bhv_look(c->seed, BHV_SHAPE, 3);
    return c->scene == BH_SC_PULSAR ? pulsar[k] : magnetar[k];
}

/* The colors as baked, on every visit (column-major 3x3). The nebula's inner
 * glow is synchrotron light and reads blue (ESA/Hubble heic0515). Swapping
 * channels from visit to visit turned that blue orange or green. */
static inline const float *bhc_tint(const BhSceneCfg *c) {
    static const float tint[9] = {1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f};
    (void)c;
    return tint;
}

/* The pulsar scene's own place names, by camera distance. */
static inline const char *bhc_place(double distance, const char **id) {
    static const char *const ids[] = {"nebula", "filaments", "torus", "wind", "beams"};
    static const char *const names[] = {"the whole nebula", "supernova filaments", "torus and jets", "striped wind", "lighthouse beams"};
    int i = distance > 900. ? 0 : distance > 480. ? 1 : distance > 190. ? 2 : distance > 48. ? 3 : 4;
    *id = ids[i];
    return names[i];
}

typedef struct {
    float since;    /* seconds since the flare, story time; negative before */
    float twist;    /* twist of the field lines at the trigger or before, rad */
    float inflate;  /* their size before the trigger, of the nominal size */
    float stress;   /* 0 quiet .. 1 about to give way */
    float flash;    /* the initial spike */
    float fire;     /* brightness of the trapped fireball */
    float fire_reach; /* its outermost field line, r_s */
    float crack;    /* glow of the crust's fractures */
    float pre;      /* a short burst before the giant flare */
    int prelude;    /* 0 none, 1 one precursor, 2 short bursts */
} BhcFlare;

/* One short burst at story time x0: a slow rise, so that nothing strobes. */
static inline double bhc_burst(double x, double x0) {
    double d = x - x0;
    return d < 0. ? 0. : bhs_sstep(0., .8, d) * exp(-fmax(0., d - .8) / 1.1);
}

static inline BhcFlare bhc_flare(const BhSceneCfg *c, double t) {
    double T = bhc_cycle(c), x = fmod(t, T) / T * BHC_STORY, s = x - BHC_FLARE_AT;
    if (x < 0.) { x += BHC_STORY; s = x - BHC_FLARE_AT; }
    double b = bhs_sstep(1., BHC_FLARE_AT - 1., x), left = fmax(0., 1. - s / BHC_TAIL);
    BhcFlare f;
    f.since = (float)s;
    f.prelude = bhv_look(c->seed, BHV_EVENT, 3);
    /* 142 s before the flare is about 20 story seconds at the tail's rate. */
    f.pre = (float)(f.prelude == 1 ? .8 * bhc_burst(x, BHC_FLARE_AT - 20.) :
                    f.prelude == 2 ? .5 * bhc_burst(x, 7.) + .35 * bhc_burst(x, 15.) + .7 * bhc_burst(x, 24.) : 0.);
    f.twist = (float)(.25 + 2.15 * b);
    f.inflate = (float)(.62 + .50 * b * b);
    f.stress = (float)(s < 0. ? b * b : exp(-s / 3.));
    /* A single slow rise: no strobing, whatever the true spike did. */
    f.flash = (float)(s < 0. ? 0. : bhs_sstep(0., .7, s) * exp(-fmax(0., s - .7) / 1.5));
    f.fire = (float)(s < 0. ? 0. : bhs_sstep(.3, 2.6, s) * pow(left, .7));
    f.fire_reach = (float)(BHC_STAR * (1.05 + 1.95 * (s < 0. ? 0. : bhs_sstep(.2, 3., s) * pow(left, .6))));
    f.crack = (float)(s < 0. ? bhs_sstep(16., BHC_FLARE_AT, x) : exp(-s / 14.));
    return f;
}

static inline const char *bhc_flare_name(const BhcFlare *f, const char **id) {
    *id = f->since < 0.f ? (f->pre > .06f ? (f->prelude == 1 ? "precursor" : "short-flare") :
          f->stress > .55f ? "strain" : "twisting") :
          f->since < 3.f ? "flare" : f->since < (float)BHC_TAIL ? "fireball" : "quiet";
    if (f->since < 0.f && f->pre > .06f) return f->prelude == 1 ? "precursor burst" : "short burst, a model";
    return f->since < 0.f ? (f->stress > .55f ? "crust under strain" : "field twisting up") :
           f->since < 3.f ? "giant flare, one model" : f->since < (float)BHC_TAIL ? "tail: trapped fireball" : "quiet again";
}

/* ---- texts --------------------------------------------------------------- */

static const bh_object BHC_OBJECTS[2] = {
    {
        .preset = "pulsar", .name = "Crab Pulsar", .type = "Pulsar and wind nebula",
        .distance_pc = 2000, .scene = "pulsar", .confidence = "measured", .view_elevation_deg = -1,
        .group = "neutron-star", .accretion = "none", .companion = "none", .catalog_id = "crab-pulsar",
        .caption = "A city-sized neutron star lights a nebula 11 light-years wide. It turns 30 times a second.",
    },
    {
        .preset = "magnetar", .name = "SGR 1806-20", .type = "Magnetar",
        .distance_pc = 8700, .scene = "magnetar", .confidence = "measured", .view_elevation_deg = -1,
        .group = "neutron-star", .accretion = "none", .companion = "none", .catalog_id = "sgr-1806-20",
        .caption = "A magnetar's twisted field snaps: the giant flare of December 27, 2004.",
    },
};
static const char *const BHC_ABOUT[2] = {
    "What the supernova of 1054 left behind: a star of about 1.4 solar masses only 24 km across. Its spin throws out "
    "a wind of particles and magnetic field. Where the wind slows it glows as a ring, a torus and two jets, and the "
    "gas of the dead star hangs around it in filaments. Distances are compressed and the spin is slowed for viewing.",
    "A neutron star with the strongest estimated field of any known magnetar, near 2 quadrillion gauss. The crust shifts, the field "
    "above it twists, breaks and reconnects. A burst outshines the galaxy in gamma rays for a fifth of a second, then "
    "hot plasma trapped on the field lines shines for six minutes, once for every turn. The tail is compressed in time. "
    "Colors are artistic.",
};
/* Short facts, in turn with the marquee. Each fits one overlay line. */
enum { BHC_FACTS = 7 };
static const char *const BHC_FACT[2][BHC_FACTS] = {
    {"The Crab Pulsar turns 30 times a second", "One real turn takes 33.9 ms",
     "Chinese astronomers saw the explosion in 1054", "The beams point along the magnetic poles",
     "Red filaments are gas of the exploded star", "The blue glow is electrons circling in the field",
     "A teaspoon of the star outweighs a mountain"},
    {"The flare reached Earth on December 27, 2004", "It disturbed Earth's upper atmosphere",
     "The star turns once in 7.56 s", "The fireball is electrons and positrons",
     "The field is near 2 quadrillion gauss", "First 0.2 s: 250,000 years of sunlight",
     "Only three giant flares are known nearby"},
};

static inline int bhc_index(int scene) { return scene == BH_SC_MAGNETAR; }
static inline const bh_object *bhc_object(int scene) { return bhc_scene(scene) ? &BHC_OBJECTS[bhc_index(scene)] : NULL; }
static inline const char *bhc_about(int scene) { return bhc_scene(scene) ? BHC_ABOUT[bhc_index(scene)] : NULL; }
static inline const char *bhc_fact(int scene, int slot) {
    return bhc_scene(scene) ? BHC_FACT[bhc_index(scene)][(slot % BHC_FACTS + BHC_FACTS) % BHC_FACTS] : NULL;
}
/* Overlay lines (26 characters at most) for the two right-hand corners. */
static const char *const BHC_NOTES[2][2][4] = {
    {{"typical 1.4 solar masses", "radius drawn 12 km", "field 3.8 trillion gauss", "distances compressed"},
     {"spin 33.9 ms", "spin slowed for viewing", "born in 1054", "beam angle: illustrative"}},
    {{"typical 1.4 solar masses", "radius drawn 12 km", "field 2e15 gauss", "color art"},
     {"real spin 7.56 s", "real tail about 380 s", NULL, NULL}},
};

/* One cell of the coarse cube view, for a GPU that cannot draw the fine cells:
 * position in half screen heights, size, color. */
static inline void bhc_cube(const BhSceneCfg *c, int i, float out[7]) {
    float u = bhs_u(c->seed, i, 190), a = 6.2831853f * bhs_u(c->seed, i, 191), q = 2.f * bhs_u(c->seed, i, 192) - 1.f;
    if (i < 40) { /* the star */
        float s = sqrtf(1.f - q * q);
        out[0] = .06f * s * cosf(a); out[1] = .06f * s * sinf(a); out[2] = .06f * q;
        out[3] = .03f; out[4] = .8f; out[5] = .9f; out[6] = 1.f;
    } else if (c->scene == BH_SC_MAGNETAR) { /* field loops */
        float turn = 6.2831853f * (float)(i % 14) / 14.f, L = .35f + .5f * bhs_u(c->seed, i % 14, 193);
        float th = .35f + 2.44f * u, r = L * sinf(th) * sinf(th);
        out[0] = r * sinf(th) * cosf(turn); out[1] = r * sinf(th) * sinf(turn); out[2] = r * cosf(th);
        out[3] = .016f; out[4] = .5f; out[5] = .35f; out[6] = .95f;
    } else if (i % 5 == 0) { /* jets */
        out[0] = .03f * cosf(a); out[1] = .03f * sinf(a); out[2] = q * .7f;
        out[3] = .016f; out[4] = .4f; out[5] = .65f; out[6] = 1.f;
    } else if (i % 5 < 3) { /* torus */
        float r = .24f + .16f * u;
        out[0] = r * cosf(a); out[1] = r * sinf(a); out[2] = .03f * q;
        out[3] = .016f; out[4] = .45f; out[5] = .6f; out[6] = .95f;
    } else { /* filaments */
        float s = sqrtf(1.f - q * q), r = .65f + .25f * u;
        out[0] = r * s * cosf(a); out[1] = r * s * sinf(a); out[2] = 1.1f * r * q;
        out[3] = .014f; out[4] = .8f; out[5] = .3f; out[6] = .12f;
    }
}
#endif
