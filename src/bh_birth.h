/* SPDX-License-Identifier: Apache-2.0 */
/* bh_birth.h - timelines of the two Black Hole Birth scenes.
 *
 * Pure C, no graphics: the ray marcher and the voxel engine both read one
 * BhBirth per frame, so the phases cannot drift apart between the engines.
 *
 * birth-collapse: a massive star's iron core collapses. The story shown is
 * the collapsar (Woosley 1993; MacFadyen and Woosley 1999): the core falls
 * straight to a black hole, twin jets drill out along the rotation axis
 * (a long gamma-ray burst) and a broad-lined supernova follows (SN 1998bw
 * with GRB 980425, Galama et al. 1998). The ejecta are clumpy and
 * filamentary, as the Rayleigh-Taylor fingers of Cassiopeia A are, and part
 * of the star falls back into a disk around the new hole. A star may also
 * simply fade and vanish (the failed supernova N6946-BH1, Adams et al.
 * 2017); that route has nothing to watch, so it is not the one drawn.
 *
 * birth-neutron: two neutron stars spiral together (GW170817, Abbott et al.
 * 2017), shed tidal tails, merge into a hypermassive neutron star held up by
 * its spin, which collapses to a black hole. A short jet pair follows (GRB
 * 170817A) and the ejecta glow as a kilonova: blue toward the poles, red in
 * the orbital plane (AT2017gfo; Kasen et al. 2017; Metzger 2019).
 *
 * ARTISTIC LICENSE, both scenes: lengths are in Schwarzschild radii of the
 * final hole and are compressed (a real progenitor is ~1e5 r_s across, drawn
 * here as 6; the neutron stars are close to true scale, 1.15 r_s). Hours to
 * days of evolution run in a minute and a half; the ejecta slow down so they
 * stay in frame; the star's convection cells, the neutron stars' spin period,
 * magnetic loops and surface colors are exaggerated to be visible; the jets'
 * gamma rays are drawn as blue-white light. The flash rises and falls over
 * seconds (one pulse in the collapse; a dimmer one at contact and one with
 * the jets in the neutron star scene) and has an off switch (grb-burst).
 */
#ifndef BH_BIRTH_H
#define BH_BIRTH_H
#include <math.h>
#include <stdint.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define BH_BIRTH_STAR_R 6.0      /* progenitor radius, r_s */
#define BH_BIRTH_NS_R 1.15       /* neutron star radius, r_s of the final hole */
#define BH_BIRTH_CYCLE 96.0      /* seconds the collapse timeline is written in */
#define BH_BIRTH_NS_CYCLE 90.0   /* and the neutron star one */
#define BH_BIRTH_NS_MERGE 36.0   /* second the two stars touch */

enum { BH_BIRTH_FLASH_OFF, BH_BIRTH_FLASH_LOW, BH_BIRTH_FLASH_ON };
enum { BH_BIRTH_COLLAPSE, BH_BIRTH_NEUTRON };

/* Phases in the order they are shown. */
enum {
    BHB_C_STAR, BHB_C_COLLAPSE, BHB_C_SHOCK, BHB_C_BREAKOUT, BHB_C_EJECTA,
    BHB_C_REVEAL, BHB_C_DISK, BHB_C_PHASES
};
enum {
    BHB_N_INSPIRAL, BHB_N_TIDAL, BHB_N_REMNANT, BHB_N_COLLAPSE, BHB_N_JET,
    BHB_N_KILONOVA, BHB_N_DISK, BHB_N_PHASES
};
static const double BHB_C_START[BHB_C_PHASES] = {0., 16., 28., 32., 35.5, 48., 64.};
static const double BHB_N_START[BHB_N_PHASES] = {0., 30., 36., 40., 41., 47., 60.};
static const char *const BHB_C_NAME[BHB_C_PHASES] = {
    "star", "core collapse", "shock", "breakout", "ejecta", "horizon revealed", "fallback disk"};
static const char *const BHB_N_NAME[BHB_N_PHASES] = {
    "inspiral", "tidal tails", "hypermassive remnant", "collapse", "jets", "kilonova", "fallback disk"};

typedef struct {
    double t;          /* timeline seconds, 0 .. the variant's cycle */
    int phase;
    double fade;       /* cycle fade in and out */
    double hole;       /* r_s of the lensing mass and horizon, 0 = none yet */
    double flash;      /* 0..1, already scaled by the flash mode */
    double jet, jet_head;          /* strength 0..1, head distance (r_s) */
    double ejecta, ejecta_bright;  /* outer radius (r_s, 0 = none), brightness 0..1 */
    double ejecta_age, ejecta_opacity;
    double disk_outer, disk_bright;
    double fallback;   /* infalling streams 0..1 */
    /* collapse */
    double star_r;     /* 0 = gone */
    double surface;    /* opacity of the star's surface 1..0 */
    double collapse;   /* 0..1 as the core gives way */
    double shock;      /* 0..1 as the shock reaches the surface */
    /* neutron stars */
    double sep, phase_angle;       /* separation (r_s), orbital phase (rad) */
    double ns_r;       /* radius of each star, 0 once merged */
    double spin[2];    /* rotation angles of the two stars */
    double stretch;    /* tidal elongation along the line of centers, >= 1 */
    double tail;       /* length of the tidal tails (rad) */
    double contact;    /* shock heating between the stars 0..1 */
    double remnant[3]; /* semi-axes of the merged star, 0 = none */
    double remnant_heat;
    double red;        /* kilonova color age 0 blue .. 1 red */
} BhBirth;

static inline double bhb_step(double a, double b, double x)
{
    double t = (x - a) / (b - a);
    t = t < 0. ? 0. : t > 1. ? 1. : t;
    /* Rounding can carry the last step past 1 where there is no fused
     * multiply-add, which left an opacity just below zero. */
    double v = t * t * t * (t * (t * 6. - 15.) + 10.);
    return v > 1. ? 1. : v;
}
static inline double bhb_flash_gain(int mode)
{
    return mode == BH_BIRTH_FLASH_OFF ? 0. : mode == BH_BIRTH_FLASH_ON ? 1. : .55;
}
static inline int bhb_phase(const double *start, int n, double t)
{
    int p = 0;
    for (int i = 1; i < n; i++) if (t >= start[i]) p = i;
    return p;
}

/* The inspiral of the merger scene: a = a0 (1 - t/t_c)^(1/4), reaching amin
 * at tm, and the orbital phase that goes with it. After tm it returns the
 * state at tm. */
static inline void bhb_inspiral(double a0, double amin, double period0, double tm, double t,
                                double *a, double *phase, double *rate)
{
    double tc = tm / (1. - pow(amin / a0, 4.)), w0 = 2. * M_PI / period0;
    double x = 1. - (t < tm ? t : tm) / tc;
    *a = a0 * pow(x, .25);
    *phase = w0 * 1.6 * tc * (1. - pow(x, .625));
    *rate = w0 * pow(x, -.375);
}

/* ts: seconds into the cycle; cycle: its length (the timeline is stretched to
 * it); sep: the starting separation option of the neutron stars (0 = 16). */
static inline void bh_birth(int variant, double ts, double cycle, int flash_mode, double sep, BhBirth *b)
{
    double base = variant == BH_BIRTH_NEUTRON ? BH_BIRTH_NS_CYCLE : BH_BIRTH_CYCLE;
    double t = cycle > 0. ? ts * base / cycle : ts, gain = bhb_flash_gain(flash_mode);
    BhBirth z = {0};
    *b = z;
    t = t < 0. ? 0. : t > base ? base : t;
    b->t = t;
    b->fade = bhb_step(0., 2., t) * bhb_step(0., 3., base - t);
    b->stretch = 1.;
    if (variant == BH_BIRTH_COLLAPSE) {
        /* Slowed far down: a real core falls in under a second. Each step
         * starts before the last has ended, so nothing cuts: the star grows
         * unsteady, the core falls, the outer layers follow, the shock climbs
         * out and the envelope drains away. */
        double d = t - 31.5, j = t - 27.5;
        double unsteady = bhb_step(10., 16., t) * (1. - bhb_step(17., 22., t));
        b->phase = bhb_phase(BHB_C_START, BHB_C_PHASES, t);
        b->hole = 1.;
        b->collapse = bhb_step(15., 28., t);
        b->shock = bhb_step(26., 33., t);
        b->surface = 1. - bhb_step(31., 39., t);
        b->star_r = b->surface > 0. ? BH_BIRTH_STAR_R * (1. + .025 * unsteady * sin(2.1 * t))
                                        * (1. - .18 * bhb_step(19., 29., t)) * (1. + .30 * bhb_step(29., 39., t)) : 0.;
        b->flash = gain * bhb_step(29.5, 33.5, t) * (1. - bhb_step(33.5, 40., t));
        b->jet = bhb_step(27.5, 31.5, t) * (1. - bhb_step(52., 74., t));
        b->jet_head = j > 0. ? fmin(3. + 1.4 * j + .9 * j * j, 90.) : 0.;
        if (d > 0.) {
            b->ejecta = 6.5 + 8. * (1. - exp(-d / 10.));
            b->ejecta_age = d;
            b->ejecta_bright = bhb_step(0., 3.5, d) * (.015 + .985 * exp(-d / 14.));
            b->ejecta_opacity = exp(-d / 5.5);
        }
        b->fallback = bhb_step(36., 46., t) * (1. - bhb_step(70., 88., t));
        b->disk_outer = 3.2 + 7.8 * bhb_step(42., 86., t);
        b->disk_bright = bhb_step(40., 82., t);
    } else {
        double tm = BH_BIRTH_NS_MERGE, d = t - tm, a0 = sep > 0. ? sep : 16.;
        double amin = 2.17 * BH_BIRTH_NS_R, rate;
        if (a0 < 2.5 * amin) a0 = 2.5 * amin;
        b->phase = bhb_phase(BHB_N_START, BHB_N_PHASES, t);
        bhb_inspiral(a0, amin, 24. * pow(a0 / 16., 1.5), tm, t, &b->sep, &b->phase_angle, &rate);
        /* The merged star keeps turning at the last orbital rate and slows as it sheds its arms. */
        if (d > 0.) b->phase_angle += rate * 9. * (1. - exp(-d / 9.));
        b->ns_r = d < 0. ? BH_BIRTH_NS_R : 0.;
        b->spin[0] = 3.7 * t; b->spin[1] = -2.9 * t + 1.;
        b->stretch = 1. + .55 * bhb_step(3.4 * amin, amin, b->sep);
        b->tail = 2.6 * M_PI * bhb_step(tm - 6., tm + 2.5, t);
        b->contact = bhb_step(1.9 * amin, amin, b->sep) * (1. - bhb_step(tm + 2.5, tm + 5., t));
        /* No horizon until the spinning remnant collapses (d = 4 to 5.2 below). */
        b->hole = bhb_step(tm + 4., tm + 5.2, t);
        if (d >= 0. && d < 5.2) {
            double round = bhb_step(0., 3.5, d), fall = bhb_step(4., 5.2, d);
            b->remnant[0] = (amin * .5 + BH_BIRTH_NS_R * .95 - .55 * round) * (1. - .62 * fall);
            b->remnant[1] = (BH_BIRTH_NS_R * 1.02 + .33 * round) * (1. - .62 * fall);
            b->remnant[2] = (BH_BIRTH_NS_R * .98 + .10 * round) * (1. - .62 * fall);
            b->remnant_heat = (1. - .25 * round) * (1. - fall);
        }
        b->flash = gain * fmax(.45 * bhb_step(tm - 1.4, tm + .6, t) * (1. - bhb_step(tm + .6, tm + 4., t)),
                               bhb_step(tm + 4.2, tm + 6.2, t) * (1. - bhb_step(tm + 6.2, tm + 11., t)));
        b->jet = bhb_step(tm + 4.6, tm + 6.4, t) * (1. - bhb_step(tm + 13., tm + 28., t));
        b->jet_head = d > 4.6 ? fmin(1.5 + 5. * (d - 4.6) + 1.5 * (d - 4.6) * (d - 4.6), 60.) : 0.;
        if (d > -1.) {
            double e = d + 1.;
            b->ejecta = 3. + 10. * (1. - exp(-e / 9.));
            b->ejecta_age = e;
            b->ejecta_bright = bhb_step(0., 3., e) * (.015 + .985 * exp(-e / 14.));
            b->ejecta_opacity = exp(-e / 5.);
            b->red = 1. - exp(-e / 11.);
        }
        b->fallback = bhb_step(tm + 5., tm + 10., t) * (1. - bhb_step(tm + 30., tm + 44., t));
        b->disk_outer = 3.2 + 5.6 * bhb_step(tm + 6., tm + 34., t);
        b->disk_bright = .9 * bhb_step(tm + 5.5, tm + 30., t);
    }
}
/* The ray-marched view: one distance (r_s) and one lens for the whole story,
 * the same for every launch seed. The lens is multiplied by the scene zoom. */
#define BHB_VIEW_DISTANCE 17.8
#define BHB_VIEW_LENS 1.115
/* The voxel view moves with the story. Distance of its camera (r_s) through a
 * cycle: wide for the explosion, close for the neutron stars' last orbits,
 * close again for the new hole. */
static inline double bh_birth_camera(int variant, double ts, double cycle)
{
    double base = variant == BH_BIRTH_NEUTRON ? BH_BIRTH_NS_CYCLE : BH_BIRTH_CYCLE;
    double t = cycle > 0. ? ts * base / cycle : ts;
    if (variant == BH_BIRTH_COLLAPSE)
        return 30. - 3. * bhb_step(0., 24., t) + 23. * bhb_step(28., 43., t) - 24. * bhb_step(52., 86., t);
    return 30. - 3. * bhb_step(0., 24., t) - 15. * bhb_step(25., 34.5, t) + 3. * bhb_step(36.5, 40., t)
           + 19. * bhb_step(40., 50., t) - 12. * bhb_step(54., 80., t);
}
#endif
