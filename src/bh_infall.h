/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_INFALL_H
#define BH_INFALL_H
#include <stdint.h>
#include <math.h>

enum { BHI_STELLAR, BHI_INTERMEDIATE, BHI_SUPERMASSIVE, BHI_OFF };
enum { BHI_STAR, BHI_CLOUD, BHI_DEBRIS, BHI_COMET, BHI_STREAM, BHI_CLASSES };
enum { BHI_LINE_CLOUD = BHI_CLASSES, BHI_CLUSTER_STAR };
enum { BHI_MAX = 64, BHI_TEXELS = 4, BHI_NUCLEUS_MAX = 1500, BHI_LINE_MAX = 48 };

/* Smoothstep helper used by bhi_body_scale and bhi_body_cap. */
static inline double bhi_smooth(double x)
{
    x = fmax(0, fmin(1, x));
    return x*x*(3-2*x);
}

typedef struct {
    const char *name;
    double weight[BHI_CLASSES];
    int cap[4];
    double inner, outer, halo, plunge;
    double size, luminosity;
    unsigned colors[BHI_CLASSES];
} BhiProfile;

extern const BhiProfile bhi_profiles[3];
int bhi_profile(double mass, const char *override);
unsigned bhi_class_mask(const char *list);
/* Continuous size scale of the bodies around a hole: a Sun-size star is tens of thousands of
 * Schwarzschild radii wide beside a 10 Msun hole and a speck beside a 1e9 Msun one, so the
 * bodies shrink with the hole's mass. The tier tables (bhi_profiles) keep their sizes in
 * units of the hole radius; this multiplies them. mass is in solar masses (5..1e11).
 * Smooth in log10(mass): about 1.6x near 5..20 Msun, 1.0x for 1e4..1e5, about 0.35x at 1e10,
 * about 0.28x at 1e11, no steps at the 100 and 1e5 tier boundaries.
 * mass == 0 is the supermassive default (1e9); mass < 0 is the scale-bodies=off sentinel
 * and returns 1.0 exactly. */
double bhi_body_scale(double mass);
/* Mass-scaled body cap: more bodies on heavier holes, never below tier_cap, never above
 * BHI_MAX, non-decreasing in mass. mass < 0 (off) returns tier_cap clamped to BHI_MAX. */
int bhi_body_cap(int tier_cap, double mass);

typedef struct {
    double r, phi, chi, p, e, energy, angular, proper, birth, expiry;
    double plane[2][3], radius, luminosity, temperature, flicker;
    float color[3];
    int kind, plunge, active;  /* radial branch: +1 inward, -1 outward, 0 bound */
} BhiBody;

typedef struct {
    BhiBody bodies[BHI_MAX];
    uint32_t rng;
    double time, next, rate;
    double weight[BHI_CLASSES];
    unsigned classes, arrivals;
    int profile, cap;
    double mass;        /* hole mass in Msun; 0 = supermassive default, <0 = scale-bodies=off */
    double body_scale;  /* bhi_body_scale(mass) when scale-bodies=auto, else 1.0 */
} BhiPopulation;

void bhi_bound(BhiBody *body, double p, double e, double chi);
void bhi_advance(BhiBody *body, double coordinate_time);
double bhi_radial_velocity(const BhiBody *body);
/* The renderer runs the infall clock at this fraction of scene time (times the infall-time-scale
 * option). At 1 the bodies raced round the hole and came and went like a light show; at a quarter they
 * drift, and arrivals and lifetimes stretch with them. The clock follows scene time, never the frame rate. */
#define BHI_SCENE_TIME_SCALE 0.25
/* Brightness of a drawn body is compressed to stay under this: the rolled luminosity is log-normal and
 * its bright tail gave glaring orbs. Dim bodies are almost unchanged. */
#define BHI_SOFT_LIGHT 1.2
static inline double bhi_soft_light(double l) { return l > 0 ? BHI_SOFT_LIGHT * l / (BHI_SOFT_LIGHT + l) : 0; }
/* Default number of bodies on screen when the user has not asked for a count: full and lite class. */
#define BHI_DEFAULT_CAP_FULL 6
#define BHI_DEFAULT_CAP_LITE 3
/* Default number of emission-line clouds round an active nucleus; clouds=rich lifts it. */
#define BHI_DEFAULT_CLOUDS_FULL 8
#define BHI_DEFAULT_CLOUDS_LITE 3
void bhi_init(BhiPopulation *pop, uint32_t seed, int profile, int cap,
              unsigned classes, double rate, const double *class_roll, double mass);
void bhi_set_scale(BhiPopulation *pop, double mass);
void bhi_update(BhiPopulation *pop, double time);
void bhi_pack(const BhiPopulation *pop, float data[BHI_MAX][BHI_TEXELS][4]);
int bhi_pack_tidal(const BhiPopulation *pop, double mass, double strength, int cap,
                   float data[BHI_MAX][BHI_TEXELS][4], float debris[][BHI_TEXELS][4]);
typedef struct {
    double radius, phase, omega, size, luminosity;
    double plane[2][3];
    float color[3];
} BhiClusterStar;

void bhi_nucleus_caps(int tier, int cloud_quality, int *stars, int *clouds);
void bhi_nucleus_seed(uint32_t seed, BhiClusterStar *stars, int star_count,
                      BhiBody *clouds, int cloud_count, double disk_outer);
void bhi_nucleus_pack(const BhiClusterStar *stars, int star_count, BhiBody *clouds,
                      int cloud_count, double time, double dt, double disk_outer,
                      float data[][BHI_TEXELS][4]);
/* Origin and path length are in outer disk radii. Direction is a unit vector.
 * Smooth optical depth before seeded clumping, with the disk normal along Z. */
double bhi_torus_depth(const double origin[3], const double direction[3],
                       double limit, double opening, double density, int samples);

#endif
