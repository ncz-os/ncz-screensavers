/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_scenes.h - per-frame state of the Black Hole scenes.
 *
 * Scenes are heavier render modes of blackhole_gles3 selected with --scene.
 * The shader is specialized at compile time (BH_SCENE, BH_LIGHT), so the
 * default single-hole scene pays nothing for them. This file holds only the
 * CPU side: the orbital mechanics and timelines that place the holes, the
 * star of a tidal disruption and the camera of the galaxy zoom each frame.
 *
 * Accuracy: every scene is ARTISTIC. The orbits follow the right laws
 * (Kepler, the quadrupole inspiral a ~ (t_c - t)^(1/4), Barker's equation for
 * a parabolic orbit, the figure-eight three-body choreography), but the time
 * and length scales are compressed for viewing, and the lensing of several
 * holes is a superposition, not a solution of the field equations.
 */
#ifndef BLACKHOLE_SCENES_H
#define BLACKHOLE_SCENES_H
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "blackhole_tidal.h"
#include "bh_birth.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* Scene registry. A scene's index is stored in take-home codes (bh_code.h) and
 * in the engine's carried state, so new scenes go at the END. A new scene needs
 * an entry in: BH_SCENES, the enum, bh_object_class(), bh_scene_id() and the
 * per-scene tables below. tests/test_bh_scene_table.c checks them. */
#define BH_SCENES "single,binary,merger,tidal-disruption,galaxy-zoom,three-body,quasar,pulsar,magnetar,xray-binary,precessing-jets,colliding-winds,supernova-remnant,type-ia,wormhole,birth-collapse,birth-neutron,core-collapse,grb,grb-far,random"
enum {
    BH_SC_SINGLE, BH_SC_BINARY, BH_SC_MERGER, BH_SC_TDE, BH_SC_GALAXY, BH_SC_THREE,
    BH_SC_QUASAR, BH_SC_PULSAR, BH_SC_MAGNETAR, BH_SC_XRAY, BH_SC_JETS, BH_SC_WINDS,
    BH_SC_REMNANT, BH_SC_TYPE_IA, BH_SC_WORMHOLE, BH_SC_BIRTH, BH_SC_BIRTH_NS,
    BH_SC_COLLAPSE, BH_SC_GRB, BH_SC_GRB_FAR, BH_SC_COUNT
};

/* Keep the telemetry lookup sized to the scene enum. Quasar used to read a
 * seventh pointer from a six-entry array (often the adjacent GLSL source). */
static const char *bh_object_class(int scene) {
    static const char *const names[BH_SC_COUNT] = {
        [BH_SC_SINGLE] = "", [BH_SC_BINARY] = "binary", [BH_SC_MERGER] = "merger",
        [BH_SC_TDE] = "tde", [BH_SC_GALAXY] = "galaxy", [BH_SC_THREE] = "three-body",
        [BH_SC_QUASAR] = "quasar", [BH_SC_PULSAR] = "pulsar", [BH_SC_MAGNETAR] = "magnetar",
        [BH_SC_XRAY] = "x-ray binary", [BH_SC_JETS] = "microquasar",
        [BH_SC_WINDS] = "wind binary", [BH_SC_REMNANT] = "remnant",
        [BH_SC_TYPE_IA] = "supernova", [BH_SC_WORMHOLE] = "hypothetical",
        [BH_SC_BIRTH] = "birth", [BH_SC_BIRTH_NS] = "birth",
        [BH_SC_COLLAPSE] = "supernova", [BH_SC_GRB] = "gamma-ray burst",
        [BH_SC_GRB_FAR] = "gamma-ray burst"
    };
    return scene >= 0 && scene < BH_SC_COUNT && names[scene] ? names[scene] : "";
}

static int bh_scene_id(const char *n) {
    static const char *const t[BH_SC_COUNT] = {
        [BH_SC_SINGLE] = "single", [BH_SC_BINARY] = "binary", [BH_SC_MERGER] = "merger",
        [BH_SC_TDE] = "tidal-disruption", [BH_SC_GALAXY] = "galaxy-zoom",
        [BH_SC_THREE] = "three-body", [BH_SC_QUASAR] = "quasar", [BH_SC_PULSAR] = "pulsar",
        [BH_SC_MAGNETAR] = "magnetar", [BH_SC_XRAY] = "xray-binary",
        [BH_SC_JETS] = "precessing-jets", [BH_SC_WINDS] = "colliding-winds",
        [BH_SC_REMNANT] = "supernova-remnant", [BH_SC_TYPE_IA] = "type-ia",
        [BH_SC_WORMHOLE] = "wormhole",
        [BH_SC_BIRTH] = "birth-collapse", [BH_SC_BIRTH_NS] = "birth-neutron",
        [BH_SC_COLLAPSE] = "core-collapse", [BH_SC_GRB] = "grb",
        [BH_SC_GRB_FAR] = "grb-far"
    };
    for (int i = 0; i < BH_SC_COUNT; i++)
        if (t[i] && !strcmp(n, t[i])) return i;
    return 0;
}

/* Scenes whose subject is wider than one hole at the origin: several holes,
 * or a star on its way past one. */
static inline int bh_scene_birth(int scene) {
    return scene == BH_SC_BIRTH || scene == BH_SC_BIRTH_NS;
}
static inline int bh_scene_group(int scene) {
    return scene == BH_SC_BINARY || scene == BH_SC_MERGER || scene == BH_SC_THREE ||
           scene == BH_SC_TDE;
}

/* Which engine can draw each scene: the ray marcher, the cells (voxel) engine,
 * or both. A scene with one engine shows it whatever --render asks, or falls
 * back to the single black hole. */
enum { BH_ENGINE_RAY = 1, BH_ENGINE_CELLS = 2, BH_ENGINE_BOTH = BH_ENGINE_RAY | BH_ENGINE_CELLS };
static inline int bh_scene_engines(int scene) {
    static const unsigned char engines[BH_SC_COUNT] = {
        [BH_SC_SINGLE] = BH_ENGINE_BOTH, [BH_SC_BINARY] = BH_ENGINE_BOTH, [BH_SC_MERGER] = BH_ENGINE_BOTH,
        [BH_SC_TDE] = BH_ENGINE_BOTH, [BH_SC_GALAXY] = BH_ENGINE_BOTH, [BH_SC_THREE] = BH_ENGINE_BOTH,
        [BH_SC_QUASAR] = BH_ENGINE_BOTH, [BH_SC_PULSAR] = BH_ENGINE_CELLS, [BH_SC_MAGNETAR] = BH_ENGINE_CELLS,
        [BH_SC_XRAY] = BH_ENGINE_CELLS, [BH_SC_JETS] = BH_ENGINE_CELLS, [BH_SC_WINDS] = BH_ENGINE_CELLS,
        [BH_SC_REMNANT] = BH_ENGINE_CELLS, [BH_SC_TYPE_IA] = BH_ENGINE_CELLS, [BH_SC_WORMHOLE] = BH_ENGINE_RAY,
        [BH_SC_BIRTH] = BH_ENGINE_BOTH, [BH_SC_BIRTH_NS] = BH_ENGINE_BOTH,
        [BH_SC_COLLAPSE] = BH_ENGINE_CELLS, [BH_SC_GRB] = BH_ENGINE_CELLS,
        [BH_SC_GRB_FAR] = BH_ENGINE_CELLS
    };
    return scene >= 0 && scene < BH_SC_COUNT ? engines[scene] : BH_ENGINE_BOTH;
}

/* Default cycle length (s) of the scenes that restart; 0 = continuous. */
static const double BH_SC_CYCLE[BH_SC_COUNT] = {0, 0, 75, 110, 80, 0, 0, 100, 100, 0, 0, 0, 120, 92, 110,
    BH_BIRTH_CYCLE, BH_BIRTH_NS_CYCLE, 118, 112, 96};
/* Default camera path (flyby type) when --flyby=auto, and distance range. */
static const int BH_SC_FLY[BH_SC_COUNT] = {0, 1, 2, 2, 2, 7, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1};
static const double BH_SC_DMIN[BH_SC_COUNT] = {0, 26, 28, 20, 14, 24, 30, 30, 27, 0, 0, 0, 30, 30, 30, 40, 28, 30, 30, 30};
static const double BH_SC_DMAX[BH_SC_COUNT] = {0, 34, 36, 27, 20, 32, 40, 40, 35, 0, 0, 0, 40, 40, 40, 46, 36, 40, 40, 40};
/* Field-of-view zoom (telephoto) and default orbit-plane inclination (radians,
 * used when --inclination is automatic) per scene. The quasar is seen from
 * 11 degrees above the disk plane through a long lens: low enough that neither
 * jet hides behind the disk and the far side arches over the shadow. */
static const float BH_SC_ZOOM[BH_SC_COUNT] = {1, 1.35f, 1.35f, 1, 1, 1.3f, 1.25f, 1, 1, 1, 1, 1, 1, 1, 1.25f, 1, 1.35f, 1, 1, 1};
/* The quasar's ray-marched jets end at this length (r_s), inside the frame:
 * they are what tells it apart from a plain black hole. */
#define BH_QUASAR_JET_LEN 22.f
static const float BH_SC_INCL[BH_SC_COUNT] = {-1, 0.5f, 0.5f, 0.6f, 0.72f, 0.45f, 0.19f, 0.4f, 0.4f, -1, -1, -1, 0.3f, 0.3f, 0.3f, 0.42f, 0.5f, 0.3f, 0.3f, 0.3f};

#include "bh_truescale.h"
typedef struct {
    int scene;      /* BH_SC_* */
    int light;      /* 1 = light (thin-lens) mode for weak GPUs */
    double gal_near; /* optional mass-selected closing distance */
    double gal_hold; /* zoom: camera distance of the nucleus's own scene, 0 = none */
    double cycle;   /* seconds per cycle for restarting scenes */
    int gal_true;     /* galaxy zoom: true size (bh_truescale.h) */
    const BhtsTarget *dive; /* the hole that dive goes to; set with gal_true */
    double gal_focal; /* its focal length over the shorter side of the picture, 0: not yet known */
    float q;        /* mass ratio option, 0 = per launch/cycle random */
    float sep;      /* separation option, 0 = default */
    float ripples;  /* gravitational-wave ripple strength */
    uint32_t seed;
    double tidal_ratio, tidal_strength;
    double body_scale; /* bhi_body_scale(mass) for the tidal stream; 0 = legacy (scale-bodies=off or unset) */
    int tidal_regime;
    float remnant_fraction; /* catalog final / initial total, zero for generic mergers */
    int grb_burst;  /* BH_BIRTH_FLASH_*: how bright the birth scenes' one flash may get */
    int grb_steady; /* the long burst stays down its jet: it stands beside the birth */
    /* bh_exotic_collapse.h; settled at start, 0 = the plain default */
    int sn_type;    /* BHCL_II, BHCL_IB, BHCL_IC */
    int grb_kind;   /* BHCL_LONG, BHCL_SHORT */
    int grb_view;   /* BHCL_RANDOM_VIEW, BHCL_AIMED */
    int grb_event;  /* BHCL_EVENT_*: a real burst */
} BhSceneCfg;

/* Everything the shader needs for one frame. */
typedef struct {
    float holes[12];  /* 3 x (x, y, z, r_s); r_s 0 = absent */
    float scn[4];     /* minidisk outer radius (own r_s), circumbinary inner, outer, brightness */
    float gw[4];      /* ripple amplitude, orbital omega0, t_c, phase0 */
    float gw2[4];     /* scene time, merge time (<0 none), wave speed, ringdown omega */
    float fx[4];      /* reserved, reserved, minidisk visibility, remnant r_s */
    float tde[4];     /* star position xyz, star radius (0 = gone) */
    float tde2[4];    /* time since pericenter, r_p, pericenter angle, orbit sense */
    float tde3[4];    /* tidal stretch, flare, disk outer radius, disk brightness */
    double tidal_beta;
    float tidal[4];   /* enabled, debris fraction, stream length scale, transverse scale */
    float gal[4];     /* arms, pitch (tan), disk scale length, rotation phase */
    float gal2[4];    /* hue, dust, bulge sigma, cycle variation */
    float zoom[4];    /* camera distance (0 = path), star density scale, nebula scale, galaxy brightness */
    float fade;       /* cycle fade 0..1 */
} BhSceneFrame;

static uint32_t bhs_hash(uint32_t a, uint32_t b) {
    uint32_t h = a * 2654435761u ^ (b + 0x9E3779B9u);
    h ^= h >> 16; h *= 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16;
    return h;
}
/* uniform 0..1 from (seed, cycle, slot) */
static float bhs_u(uint32_t seed, long k, int slot) {
    return (float)(bhs_hash(bhs_hash(seed, (uint32_t)k), (uint32_t)slot) >> 8) / 16777216.f;
}
/* What changes between visits to a scene. Each axis is drawn from the launch
 * seed, so Randomize re-rolls it and --seed reproduces it. These are choices of
 * presentation (camera, colors, invented skies), not measured properties.
 * NCZ_BLACKHOLE_LOOK="path,color,event,shape" pins the axes, for captures. */
enum { BHV_PATH, BHV_COLOR, BHV_EVENT, BHV_SHAPE };
static inline int bhv_look(uint32_t seed, int axis, int n) {
    const char *e = getenv("NCZ_BLACKHOLE_LOOK");
    for (int i = 0; e && i < axis; i++) e = strchr(e, ',') ? strchr(e, ',') + 1 : NULL;
    if (e && *e >= '0' && *e <= '9' && (!e[1] || e[1] == ',')) return (*e - '0') % n; /* one digit */
    return (int)(bhs_u(seed, 0, 760 + axis) * (float)n) % n;
}
static double bhs_sstep(double a, double b, double x) {
    double t = (x - a) / (b - a);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return t * t * (3 - 2 * t);
}

/* Two holes on a circular orbit around the barycenter (origin), orbital plane z = 0. */
static void bhs_pair(BhSceneFrame *f, float m1, float m2, float a, float phi) {
    float M = m1 + m2, c = cosf(phi), s = sinf(phi);
    float r1 = a * m2 / M, r2 = a * m1 / M;
    float h[12] = {-r1 * c, -r1 * s, 0, m1, r2 * c, r2 * s, 0, m2, 0, 0, 0, 0};
    memcpy(f->holes, h, sizeof h);
}

/* The galaxy zoom's dive as a fraction of its log distance, for u in cycles.
 * It starts at BHS_DIVE_START of the cruise speed, so the picture grows by more
 * than a tenth in the first second of an 80 s cycle; there is no opening hold.
 * The speed rises over a half cosine, holds, and brakes to rest at the dock. */
#define BHS_DIVE_DOCK .38
#define BHS_DIVE_START .45
static inline double bhs_galaxy_dive(double u) {
    const double rise = .12, brake = .04, v0 = BHS_DIVE_START;
    double total = BHS_DIVE_DOCK - .5 * rise * (1. - v0) - .5 * brake;
    double x = fmax(0., fmin(BHS_DIVE_DOCK, u)), left = BHS_DIVE_DOCK - x;
    if (left < brake)
        return 1. - .5 * (left - brake / M_PI * sin(M_PI * left / brake)) / total;
    if (x < rise)
        return (x - .5 * (1. - v0) * (x + rise / M_PI * sin(M_PI * x / rise))) / total;
    return (x - .5 * rise * (1. - v0)) / total;
}
/* Turn of the galaxy zoom's camera about the disk axis, in the units of gal[3]
 * (twice the azimuth), after ts seconds: about 4 degrees of azimuth a second at
 * first, 1.8 at the hole. The caller gives it the sense in which the arms trail. */
static inline double bhs_galaxy_turn(double ts) {
    return .062 * ts + .078 * 12. * (1. - exp(-ts / 12.));
}

static inline double bh_three_period(const BhSceneCfg *c) {
    return 48.0 * pow((c->sep > 0 ? c->sep : 11.f) / 11.0, 1.5);
}

/* A birth timeline in the frame's slots.
 *   holes[0..7]  the two neutron stars: position, radius (0 = none)
 *   fx[3]        r_s of the lensing mass and horizon (0 = none yet)
 *   tde          collapse: star radius, surface opacity, shock, ejecta radius
 *                neutron:  merged star's long and short equatorial semi-axes, its heat, ejecta radius
 *   tde2         flash, jet strength, jet head distance, ejecta brightness
 *   tde3         collapse progress | orbital phase, ejecta age (s), disk outer radius, disk brightness
 *   tidal        fallback streams | tidal stretch, ejecta opacity, tail length (rad), contact heat
 *   scn          spin angles of the two stars, merged star's polar semi-axis, kilonova red age */
static void bh_birth_frame(const BhBirth *b, int neutron, float q, float phase0, BhSceneFrame *f) {
    f->fade = (float)b->fade;
    f->gw2[0] = (float)b->t;
    f->holes[3] = 0.f;
    f->fx[3] = (float)b->hole;
    f->tde[3] = (float)b->ejecta;
    f->tde2[0] = (float)b->flash; f->tde2[1] = (float)b->jet;
    f->tde2[2] = (float)b->jet_head; f->tde2[3] = (float)b->ejecta_bright;
    f->tde3[1] = (float)b->ejecta_age; f->tde3[2] = (float)b->disk_outer; f->tde3[3] = (float)b->disk_bright;
    f->tidal[1] = (float)b->ejecta_opacity;
    if (!neutron) {
        f->tde[0] = (float)b->star_r; f->tde[1] = (float)b->surface; f->tde[2] = (float)b->shock;
        f->tde3[0] = (float)b->collapse;
        f->tidal[0] = (float)b->fallback;
        return;
    }
    float phi = phase0 + (float)fmod(b->phase_angle, 2 * M_PI), cs = cosf(phi), sn = sinf(phi);
    float r1 = (float)b->sep * q / (1.f + q), r2 = (float)b->sep / (1.f + q);
    float h[8] = {-r1 * cs, -r1 * sn, 0, (float)b->ns_r, r2 * cs, r2 * sn, 0, (float)b->ns_r * (1.f + .08f * (1.f - q))};
    memcpy(f->holes, h, sizeof h);
    f->tde[0] = (float)b->remnant[0]; f->tde[1] = (float)b->remnant[1]; f->tde[2] = (float)b->remnant_heat;
    f->tde3[0] = phi;
    f->tidal[0] = (float)b->stretch; f->tidal[2] = (float)b->tail; f->tidal[3] = (float)b->contact;
    f->scn[0] = (float)fmod(b->spin[0], 2 * M_PI); f->scn[1] = (float)fmod(b->spin[1], 2 * M_PI);
    f->scn[2] = (float)b->remnant[2]; f->scn[3] = (float)b->red;
    f->fx[0] = (float)b->fallback;
}
/* The wormhole's camera (bh_exotic_bursts.h). */
static inline void bhb_wormhole_frame(const BhSceneCfg *c, double ts, BhSceneFrame *f);

/* Fill f for scene time t (seconds, already scaled by --speed). */
static void bh_scene_frame(const BhSceneCfg *c, double t, BhSceneFrame *f) {
    memset(f, 0, sizeof *f);
    f->fade = 1.f;
    f->fx[2] = 1.f;
    f->zoom[1] = 1.f;
    f->zoom[2] = 1.f;
    f->gw2[0] = (float)t;
    f->gw2[1] = -1.f;
    f->gw2[2] = 10.f;
    long k = 0;
    double ts = t, T = c->cycle;
    if (T > 0) {
        k = (long)floor(t / T);
        ts = t - (double)k * T;
        f->fade = (float)(bhs_sstep(0, 1.5, ts) * bhs_sstep(0, 2.0, T - ts));
        f->gw2[0] = (float)ts;
    }
    uint32_t sd = c->seed;
    switch (c->scene) {
    case BH_SC_BINARY: {
        /* Kepler-scaled circular binary. Period ~30 s at a = 15 r_s: calm, not spinny. */
        float q = c->q > 0 ? c->q : 0.45f + 0.55f * bhs_u(sd, 0, 1);
        float a = c->sep > 0 ? c->sep : 14.f + 3.f * bhs_u(sd, 0, 2);
        double P = 30.0 * pow(a / 15.0, 1.5);
        float w0 = (float)(2 * M_PI / P), ph0 = 6.2831853f * bhs_u(sd, 0, 3);
        float phi = ph0 + (float)fmod(w0 * t, 2 * M_PI);
        bhs_pair(f, 1.f, q, a, phi);
        f->scn[0] = 0.40f * a;             /* minidisk outer radius, own r_s units */
        f->scn[1] = 1.6f * a;              /* circumbinary ring */
        f->scn[2] = 2.2f * a;
        f->scn[3] = 0.45f;
        f->gw[0] = 0.35f * c->ripples;
        f->gw[1] = w0;
        f->gw[2] = 1e9f;
        f->gw[3] = phi;                    /* shader uses phase(t_ret) = gw3 + w0 (t_ret - t) */
        f->gw2[0] = 0;                     /* binary: time relative to now */
        break;
    }
    case BH_SC_MERGER: {
        /* Quadrupole inspiral: a = a0 (1 - t/t_c)^(1/4), omega ~ a^(-3/2),
         * phase = phi0 + omega0 (8/5) t_c (1 - (1 - t/t_c)^(5/8)). The holes
         * merge at a_min (about when the two shadows touch); over 0.8 s the two
         * shadows slide together into one (the lighter one shrinking into the
         * remnant), the background deflection decays, and after a delay
         * the circumbinary disk falls in and brightens as it feeds the
         * remnant. A vacuum merger emits no light, so there is no flash. */
        float q = c->q > 0 ? c->q : 0.5f + 0.5f * bhs_u(sd, k, 1);
        float m1 = 1.f, m2 = q, M = m1 + m2;
        float a0 = c->sep > 0 ? c->sep : 16.f;
        float amin = 2.1f * M;
        if (a0 < amin * 1.5f) a0 = amin * 1.5f;
        double tm = 0.70 * T;
        double tc = tm / (1.0 - pow(amin / a0, 4.0));
        double P0 = 24.0 * pow(a0 / 16.0, 1.5);
        float w0 = (float)(2 * M_PI / P0), ph0 = 6.2831853f * bhs_u(sd, k, 3);
        float rsf = (c->remnant_fraction > 0.f ? c->remnant_fraction : 0.95f) * M;
        f->gw[0] = c->ripples;
        f->gw[1] = w0;
        f->gw[2] = (float)tc;
        f->gw[3] = ph0;
        f->gw2[1] = (float)tm;
        f->gw2[2] = 9.f;
        f->gw2[3] = (float)(2 * M_PI / 0.9);              /* ringdown, slowed for viewing */
        float cbin0 = 1.8f * fmaxf(0.55f * a0, amin);
        if (ts < tm) {
            double x = 1.0 - ts / tc;
            float a = (float)(a0 * pow(x, 0.25));
            float phi = (float)(ph0 + w0 * 1.6 * tc * (1.0 - pow(x, 0.625)));
            bhs_pair(f, m1, m2, a, phi);
            f->scn[0] = fmaxf(0.40f * a, 3.4f);
            f->fx[2] = (float)(1.0 - bhs_sstep(tm - 2.0, tm, ts));
            f->scn[1] = 1.8f * fmaxf(a, 0.55f * a0);
            f->scn[3] = 0.40f;
        } else {
            double tr = ts - tm;
            double xm = 1.0 - tm / tc;
            float phim = (float)(ph0 + w0 * 1.6 * tc * (1.0 - pow(xm, 0.625)));
            float wm = (float)(w0 * pow(xm, -0.375));      /* orbital rate at the merger */
            float g = (float)bhs_sstep(0, 0.8, tr);         /* coalescence of the two shadows */
            bhs_pair(f, m1, m2, amin * (1.f - g), phim + wm * (float)fmin(tr, 0.8) * (1.f - 0.5f * g));
            f->holes[3] = m1 + (rsf - m1) * g;
            f->holes[7] = m2 * (1.f - g);
            f->fx[2] = 0.f;
            float e = (float)bhs_sstep(1.5, 12, tr);
            f->scn[1] = cbin0 + (3.1f * rsf - cbin0) * e;
            f->scn[3] = 0.40f + 0.55f * e;
        }
        f->fx[3] = rsf;
        f->scn[2] = f->scn[1] + 0.75f * a0;
        break;
    }
    case BH_SC_THREE: {
        /* Figure-eight choreography (Moore 1993; Chenciner and Montgomery 2000):
         * three equal masses chase each other along one figure eight, phases
         * 0, T/3, 2T/3. x = S sin(tau), y = 0.315 S sin(2 tau) is a close fit
         * to the exact curve; the figure slowly turns so the view changes. */
        float S = c->sep > 0 ? c->sep : 11.f;
        float m = 0.8f;
        double P = bh_three_period(c);
        double base = 2 * M_PI * fmod(t / P, 1.0);
        float rot = 6.2831853f * bhs_u(sd, 0, 4) + (float)fmod(t * 2 * M_PI / 420.0, 2 * M_PI);
        float cr = cosf(rot), sr = sinf(rot);
        for (int i = 0; i < 3; i++) {
            double tau = base + 2 * M_PI * i / 3.0;
            float x = S * (float)sin(tau), y = 0.315f * S * (float)sin(2 * tau);
            f->holes[4 * i + 0] = cr * x - sr * y;
            f->holes[4 * i + 1] = sr * x + cr * y;
            f->holes[4 * i + 2] = 0;
            f->holes[4 * i + 3] = m;
        }
        f->scn[0] = 5.2f;
        break;
    }
    case BH_SC_TDE: {
        /* A star on a parabolic orbit (Barker's equation), pericenter r_p,
         * torn apart there: the star stretches, sheds into a stream whose bound
         * half wraps around the hole and circularizes into a new, flaring
         * disk (fallback rate ~ t^(-5/3)), the unbound half escapes. */
        float rp = 5.5f;
        /* Pericenter passage 5 s in (12% of a short cycle): the star starts
         * about 20 r_s out, already in frame, instead of 13 s of approach
         * across empty sky. */
        double tp = fmin(5.0, 0.12 * T);
        float om = 6.2831853f * bhs_u(sd, k, 5);
        float sg = bhs_u(sd, k, 6) < 0.5f ? -1.f : 1.f;
        double W = (ts - tp) * 0.6, w = 1.5 * W, s = sqrt(w * w + 1.0);
        double D = cbrt(w + s) - cbrt(s - w);      /* D = tan(f/2) */
        double fa = 2.0 * atan(D), r = rp * (1.0 + D * D);
        f->tde[0] = (float)(r * cos(om + sg * fa));
        f->tde[1] = (float)(r * sin(om + sg * fa));
        f->tde[2] = 0;
        f->tde[3] = (float)(2.0 * (1.0 - bhs_sstep(-0.55, 0.35, D)));
        double tau = ts - tp;
        f->tde2[0] = (float)tau;
        f->tde2[1] = rp;
        f->tde2[2] = om;
        f->tde2[3] = sg;
        f->tde3[0] = (float)(1.0 + 2.5 * pow(rp / r, 3.0));
        double fl = tau < 0 ? 0 : (1.0 - exp(-tau / 3.0)) * (0.35 + 1.6 * pow(1.0 + tau / 8.0, -5.0 / 3.0));
        f->tde3[1] = (float)fl;
        f->tde3[2] = (float)(3.8 + (2.3 * rp - 3.8) * bhs_sstep(3, 45, tau));
        /* a faint quiescent disk before, the new disk after the disruption */
        f->tde3[3] = (float)(0.12 + bhs_sstep(2, 18, tau) * (0.45 + 0.9 * exp(-tau / 28.0)));
        if (c->tidal_strength > 0.) {
            int regime = c->tidal_regime;
            int capture = regime == BH_TIDAL_CAPTURE;
            double ratio = c->tidal_ratio;
            /* Keep the encounter in frame while preserving its physical beta.
             * Near the limit the pericenter stays outside the capture orbit. */
            double physical_rp = capture ? 1. : fmax(BH_TIDAL_CAPTURE_RS + .01, ratio / 2.2);
            double beta = ratio / physical_rp;
            rp = capture ? 1.f : (float)fmax(physical_rp < 2. ? 1.1 : 2.5,
                                             fmin(14., pow(physical_rp, .42) * 2.2));
            r = capture ? 1. - .62 * tau : rp * (1. + D * D);
            f->tde[0] = (float)(r * cos(om + sg * fa));
            f->tde[1] = (float)(r * sin(om + sg * fa));
            double fraction = capture ? 0. : tidal_fraction(beta);
            /* The hole's mass sets the victim's size on every axis (tde[3] is the
             * radius both the stretch and the transverse scale multiply); the
             * tidal strain below only deforms it. Unscaled (body_scale <= 0)
             * keeps the legacy radius. */
            double bscale = c->body_scale > 0. ? c->body_scale : 1.;
            f->tde[3] = capture ? (r > 1. ? (float)(.75 * bscale) : 0.f) :
                (float)(1.35 * bscale * (1. - fraction * bhs_sstep(-.55, .35, D)));
            double physical_r = capture ? r : physical_rp * (1. + D * D);
            double stretch = stretch_factor(1., ratio, physical_r, c->tidal_strength);
            if (capture && r > 1.)
                stretch += .18 * c->tidal_strength * pow(ratio / r, 3.);
            f->tde2[1] = rp;
            f->tde3[0] = (float)stretch;
            double gain = regime == BHI_STELLAR ? 2.2 : regime == BHI_INTERMEDIATE ? 1.3 : 1.8;
            f->tde3[1] = capture ? (float)(.06 * flare_envelope(tau / .35) *
                                          (1. - bhs_sstep(.35, 1.4, tau))) :
                (float)(gain * fraction * c->tidal_strength * flare_envelope(tau / 4.));
            f->tde3[2] = (float)(3.8 + fmax(0., 2.3 * rp - 3.8) * bhs_sstep(3, 45, tau));
            f->tde3[3] = (float)(.12 + f->tde3[1] * bhs_sstep(0, 5, tau));
            f->tidal_beta = beta;
            f->tidal[0] = 1;
            f->tidal[1] = (float)fraction;
            /* With scale-bodies=auto (body_scale > 0) the stream follows the hole's mass:
             * heavy holes leave long, thin streams (length x tidal_stretch, width x scale),
             * light ones short, broad clumps. body_scale 0 keeps the legacy values. */
            f->tidal[2] = (float)((regime == BHI_STELLAR ? 1.55 : regime == BHI_INTERMEDIATE ? 1.15 : 1.3)
                                  * tidal_stretch(c->body_scale));
            f->tidal[3] = (float)tidal_transverse(stretch);
        }
        break;
    }
    case BH_SC_GALAXY: {
        if (k == 0 && ts < 1.5) f->fade = 1.f;
        /* Powers-of-ten dive: the camera is already moving in the first frame,
         * falls to the nucleus on a logarithmic path, then lingers at the
         * hole. Distances in r_s; the galaxy is scaled down enormously (a
         * real one is ~1e10 r_s across). */
        double u = ts / T, D0 = 26000.0, D1 = c->gal_near>0?c->gal_near:15.0, e;
        /* Cap the final distance so a low-mass draw still resolves the shadow. */
        D1 = fmin(D1, 8.);
        /* A nucleus drawn with the settings of its own scene keeps that
         * scene's distance too. The lens closes in instead. */
        int own=c->gal_hold>0;
        if(own)D1=c->gal_hold;
        e=bhs_galaxy_dive(u);
        double D = exp(log(D0) + (log(D1) - log(D0)) * e);
        if (u >= BHS_DIVE_DOCK) D *= 1.0 + (own?.08:.26) * pow(sin((u - BHS_DIVE_DOCK) / (1. - BHS_DIVE_DOCK) * M_PI),2.);
        f->zoom[0] = (float)D;
        double nearv = bhs_sstep(log(4000.0), log(60.0), log(D));
        f->zoom[1] = (float)(0.10 + 0.90 * nearv);
        f->zoom[2] = (float)nearv;
        f->zoom[3] = 1.f;
        if (c->gal_true) { /* the width of the view leads; nothing is shrunk */
            double V = bhts_view_at(c->dive, t, T), F = c->gal_focal > 0. ? c->gal_focal : .5;
            f->zoom[0] = (float)bhts_hole_distance(c->dive, V, F);
            /* how the galaxy looks follows its own distance, as before */
            double Dg = 26000. * V / c->dive->step[0].view_m;
            nearv = bhs_sstep(log(4000.0), log(60.0), log(Dg));
            f->zoom[1] = (float)(0.10 + 0.90 * nearv);
            f->zoom[2] = (float)nearv;
            f->zoom[3] = (float)bhts_fade(V, 250. * BHTS_LY, 2000. * BHTS_LY);
        }
        f->gal[0] = (float)(2 + (bhs_u(sd, k, 7) < 0.25f ? 1 : 0) + (bhs_u(sd, k, 8) < 0.1f ? 1 : 0));
        f->gal[1] = 0.22f + 0.2f * bhs_u(sd, k, 9);
        f->gal[2] = 1800.f+2400.f*bhs_u(sd,k,14);
        f->gal[3] = 6.2831853f * bhs_u(sd, k, 10);
        f->gal2[0] = bhs_u(sd, k, 11);
        f->gal2[1] = 0.55f + 0.45f * bhs_u(sd, k, 12);
        f->gal2[2] = f->gal[2]*(.16f+.27f*bhs_u(sd,k,15));
        f->gal2[3] = bhs_u(sd, k, 13);
        break;
    }
    case BH_SC_BIRTH: case BH_SC_BIRTH_NS: {
        /* The timeline is bh_birth.h's; this only lays it out in the frame.
         * Both engines read the same slots (see bh_birth_frame). */
        BhBirth b;
        bh_birth(c->scene == BH_SC_BIRTH_NS ? BH_BIRTH_NEUTRON : BH_BIRTH_COLLAPSE, ts, T,
                 c->grb_burst, c->sep, &b);
        bh_birth_frame(&b, c->scene == BH_SC_BIRTH_NS, c->q > 0 ? c->q : 0.8f + 0.2f * bhs_u(sd, k, 1),
                       6.2831853f * bhs_u(sd, k, 3), f);
        break;
    }
    case BH_SC_COLLAPSE: case BH_SC_GRB: case BH_SC_GRB_FAR:
        f->scn[0] = (float)k; /* which cycle: each burst points its own way */
        break;
    case BH_SC_WORMHOLE:
        bhb_wormhole_frame(c, ts, f);
        break;
    default:
        break;
    }
}
#include "bh_exotic_bursts.h"
/* Debris sprites of the tidal-disruption scene. body_scale is bhi_body_scale(mass)
 * (the same value the scene frame's stream uses); <= 0 (scale-bodies=off or unset)
 * reproduces the legacy count and radius exactly. */
static int bh_tde_debris_rows(const BhSceneFrame *f,int regime,double strength,double body_scale,
                              int cap,float data[][BHI_TEXELS][4]){
 double t=f->tde2[0];
 if(t<=-1.5||f->tde2[1]<=0.)return 0;
 int count=debris_count_scaled(regime,f->tidal_beta,strength,cap,body_scale);
 double grow=fmin(1.,(t+1.5)/3.),age=fmax(0.,t);
 double e=.95-.7*bhs_sstep(0,50,age);
 for(int i=0;i<count;i++){
  int bound=(i%2)==0;
  double u=(i/2+.5)/((count+1)/2);
  double angle=bound?u*(8.8*(1.-exp(-age/14.))+.4*grow):
                     -u*grow*(1.2+fmin(age*.05,1.5))*f->tidal[2];
  double rp=f->tde2[1],r=rp*(1.+e)/(1.+e*cos(angle));
  r=bound?r/(1.+r/(14.*rp)):fmin(45.,r*(1.+u*age*.03));
  double phi=f->tde2[2]+f->tde2[3]*angle;
  float light=2.f*grow*f->tidal[1]*exp(-age/40.)*(1.-.65*u);
  const float row[BHI_TEXELS][4]={
   {r*cos(phi),r*sin(phi),.035*r,tidal_sprite_radius(u,body_scale)},
   {-.25*sin(phi)*f->tde2[3],.25*cos(phi)*f->tde2[3],0,BHI_DEBRIS},
   {1.,.54,.26,light},{10500.,0.,0.,0.}
  };
  memcpy(data[i],row,sizeof row);
 }
 return count;
}
#endif
