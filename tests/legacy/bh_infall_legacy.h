/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_INFALL_H
#define BH_INFALL_H
#include <stdint.h>

enum { BHI_STELLAR, BHI_INTERMEDIATE, BHI_SUPERMASSIVE, BHI_OFF };
enum { BHI_STAR, BHI_CLOUD, BHI_DEBRIS, BHI_COMET, BHI_STREAM, BHI_CLASSES };
enum { BHI_LINE_CLOUD = BHI_CLASSES, BHI_CLUSTER_STAR };
enum { BHI_MAX = 64, BHI_TEXELS = 4, BHI_NUCLEUS_MAX = 1500, BHI_LINE_MAX = 48 };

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
              unsigned classes, double rate, const double *class_roll);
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
