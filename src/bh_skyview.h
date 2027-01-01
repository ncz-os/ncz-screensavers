/* SPDX-License-Identifier: Apache-2.0 */
/* bh_skyview.h - what a black hole at a chosen distance looks like, and what its
 * light would do to a nearby world. Pure C, no GL: one copy of the numbers for the
 * sky view, the globe view, the solar-system view and the data screen.
 *
 * Two kinds of result, and the caller must label them:
 *   calculated  angles, power, orbit (closed formulas, no spin, no dust)
 *   model       everything in sv_globe: energy budgets and published thresholds.
 *               Times are the fastest the energy allows, not a forecast.
 * An unknown light output is NAN and stays unknown (sv_suns returns NAN). */
#ifndef BH_SKYVIEW_H
#define BH_SKYVIEW_H
#include <math.h>
#include <string.h>

#define SV_G 6.67430e-11
#define SV_C 299792458.0
#define SV_MSUN 1.98841e30
#define SV_LSUN 3.828e26
#define SV_AU 1.495978707e11
#define SV_LY 9.4607304725808e15
#define SV_YEAR 31557600.0
#define SV_SIGMA 5.670374419e-8
#define SV_PI 3.14159265358979323846
#define SV_ARCMIN (SV_PI / 10800.0)
#define SV_SOLAR 1361.17             /* W/m2 at 1 au */

/* --- calculated --------------------------------------------------------- */
static inline double sv_rg(double msun) { return SV_G * msun * SV_MSUN / (SV_C * SV_C); }

/* Shadow width of a hole without spin, seen by an observer at rest (arcmin). */
static inline double sv_shadow_arcmin(double msun, double ly)
{
    double k = sv_rg(msun) / (ly * SV_LY), f = 1.0 - 2.0 * k, x;
    if (f <= 0.0) return NAN;
    x = 3.0 * sqrt(3.0) * k * sqrt(f);
    return 2.0 * asin(x < 1.0 ? x : 1.0) / SV_ARCMIN;
}
/* Einstein ring width for stars far behind the hole (weak field, arcmin). */
static inline double sv_ring_arcmin(double msun, double ly)
{
    return 4.0 * sqrt(sv_rg(msun) / (ly * SV_LY)) / SV_ARCMIN;
}
/* Total power arriving, in units of sunlight at Earth. */
static inline double sv_suns(double lsun, double ly)
{
    double au = ly * SV_LY / SV_AU;
    return lsun / (au * au);
}
/* Apparent magnitude of that power, all wavelengths: the Sun is -26.83 here
 * (IAU 2015 B2: M_bol 4.74). The one formula for every view and card. */
#define SV_MBOL_SUN_AT_1AU (4.74 + 5.0 * log10(SV_AU / 3.0856775814913673e16 / 10.0))
static inline double sv_magnitude(double suns) { return SV_MBOL_SUN_AT_1AU - 2.5 * log10(suns); }
static inline double sv_ly_for_suns(double lsun, double suns) { return sqrt(lsun / suns) * SV_AU / SV_LY; }
static inline double sv_orbit_kms(double msun, double ly) { return sqrt(SV_G * (msun + 1.0) * SV_MSUN / (ly * SV_LY)) / 1e3; }
static inline double sv_orbit_years(double msun, double ly)
{
    return 2.0 * SV_PI * ly * SV_LY / (sv_orbit_kms(msun, ly) * 1e3) / SV_YEAR;
}
static inline double sv_hill_au(double msun, double ly) { return ly * SV_LY / SV_AU * cbrt(1.0 / (3.0 * msun)); }

/* --- model: a world under the light -------------------------------------- */
enum { SV_EARTH = 0, SV_EUROPA = 1, SV_NEPTUNE = 2, SV_NBODY = 3 };

/* Leconte et al. 2013: no stable climate above a mean 375 W/m2, i.e. 1500 W/m2 of
 * sunlight; the planet can then shed at most about 282 W/m2. */
#define SV_RUNAWAY_SUNS (1500.0 / SV_SOLAR - 1.0)
#define SV_OLR_MAX 282.0
#define SV_ROCK_SOLIDUS_K 1409.0     /* peridotite at zero pressure */

typedef struct {
    int body;
    double suns;            /* power added by the hole, sunlight at Earth = 1 */
    double boil_years;      /* Earth: all ocean to vapor; Europa: 100 km of ice and water. INFINITY = never */
    double strip_years;     /* Earth: that vapor lost to space, middle of a range 6.5 times each way */
    double facing_k;        /* airless surface with the hole overhead; Neptune: whole-planet mean */
    float ocean, ice, green, steam, air, bare;   /* 0..1, what the picture shows */
    float zone[3], belt[3], haze[3];             /* giant planet palette, linear */
    const char *stage;      /* one plain sentence */
} sv_globe;

static inline double sv_sat(double x) { return x < 0.0 ? 0.0 : x > 1.0 ? 1.0 : x; }
static inline double sv_step(double a, double b, double x) { x = sv_sat((x - a) / (b - a)); return x * x * (3.0 - 2.0 * x); }
static inline double sv_airless_k(double suns, double albedo) { return pow(suns * SV_SOLAR * (1.0 - albedo) / SV_SIGMA, 0.25); }

/* Distances (as added suns) where a body's look changes; the slider ticks. */
static inline const double *sv_stage_suns(int body, int *n)
{
    static const double earth[] = {0.01, SV_RUNAWAY_SUNS, 1.0, 14.0, 182.4};
    static const double europa[] = {0.11, 0.54, 155.0};
    static const double neptune[] = {0.1188, 0.929, 3.571, 156.2, 1205.0};   /* 150, 250, 350, 900, 1500 K */
    *n = body == SV_EARTH ? 5 : body == SV_EUROPA ? 3 : 5;
    return body == SV_EARTH ? earth : body == SV_EUROPA ? europa : neptune;
}

static inline void sv_globe_earth(sv_globe *g, double x, double t)
{
    double over = (1.0 + x) / (1.0 + SV_RUNAWAY_SUNS) - 1.0;      /* energy the planet cannot shed */
    double warm = sv_step(-2.6, -1.0, log10(x + 1e-9)), wet, left, gone;
    /* 1.4e21 kg of water, 2.6e6 J/kg to warm and vaporize, over 5.1e14 m2 */
    g->boil_years = over > 0.0 ? 1.4e21 * 2.6e6 / (SV_OLR_MAX * over * 5.10e14) / SV_YEAR : INFINITY;
    /* lifting 1.4e21 kg out of Earth's gravity with 1% to 42% (middle 6.5%) of the power */
    g->strip_years = 1.4e21 * 6.25e7 / (1.275e14 * SV_SOLAR * x * 0.065) / SV_YEAR;
    wet = isinf(g->boil_years) ? 0.0 : sv_sat(t / g->boil_years);
    left = isinf(g->boil_years) || t <= g->boil_years ? 0.0 : t - g->boil_years;
    gone = sv_sat(left / g->strip_years);
    g->ocean = (float)(1.0 - wet);
    g->ice = (float)(1.0 - warm * (1.0 - exp(-t / 1500.0)) - (over > 0.0 ? sv_sat(t / 100.0) : 0.0));
    if (g->ice < 0.0f) g->ice = 0.0f;
    g->green = (float)(1.0 - sv_step(-1.9, -0.6, log10(x + 1e-9)) * (1.0 - exp(-t / 50.0)));
    g->air = (float)(1.0 - gone);
    g->steam = (float)((over > 0.0 ? 1.0 - exp(-wet * 7.0) : 0.0) * sv_step(0.0, 0.35, g->air));
    g->bare = (float)(1.0 - sv_step(0.0, 0.3, g->air));
    g->facing_k = sv_airless_k(x + 1.0, 0.1);
    if (x < 0.001) g->stage = "No change you could see from space.";
    else if (over <= 0.0) g->stage = x < 0.01 ? "A little extra warmth." : "Warmer: less ice, drier land.";
    else if (g->ocean > 0.0f) g->stage = "Past the runaway limit: the oceans are turning into steam.";
    else if (g->bare < 0.5f) g->stage = "A steam world: the oceans are now in the air.";
    else g->stage = g->facing_k < SV_ROCK_SOLIDUS_K ? "Water and air are gone. Bare, baked rock." : "Bare rock, melting where the hole is overhead.";
}

static inline void sv_globe_europa(sv_globe *g, double x, double t)
{
    double vapor = sv_step(-1.0, -0.2, log10(x + 1e-9));
    /* 100 km of ice and water (1e8 kg/m2): vaporize it (2.84e6 J/kg) and lift it away (2.05e6),
     * with the light a surface of albedo 0.6 absorbs, averaged over the globe */
    g->boil_years = x >= 0.11 ? 1e8 * 4.89e6 / (0.25 * 0.4 * SV_SOLAR * x) / SV_YEAR : INFINITY;
    g->strip_years = INFINITY;
    g->ice = (float)(isinf(g->boil_years) ? 1.0 : 1.0 - sv_sat(t / g->boil_years));
    g->bare = (float)(1.0 - sv_step(0.0, 0.08, g->ice));
    g->air = (float)(vapor * (1.0 - g->bare));
    g->steam = (float)(sv_step(-0.3, 1.2, log10(x + 1e-9)) * g->air);
    g->facing_k = sv_airless_k(x + 0.037, g->bare > 0.5f ? 0.1 : 0.6);
    if (x < 0.11) g->stage = "Still frozen.";
    else if (g->bare > 0.5f) g->stage = g->facing_k < SV_ROCK_SOLIDUS_K ? "Ice and ocean are gone. Bare rock." : "Ice and ocean are gone. The rock is melting.";
    else g->stage = x < 0.54 ? "Ice turns straight into vapor by day." : "Ice boils off into a cloud of vapor; puddles possible.";
}

static inline void sv_globe_neptune(sv_globe *g, double x, double t)
{
    /* whole-planet mean temperature (albedo 0.3) picks the cloud class of Sudarsky et al. 2000 */
    static const struct { float k, zone[3], belt[3], haze[3]; } C[] = {
        {  60, {0.17f, 0.36f, 0.56f}, {0.07f, 0.19f, 0.42f}, {0.45f, 0.65f, 0.85f}},   /* today: methane blue */
        { 100, {0.19f, 0.38f, 0.56f}, {0.08f, 0.20f, 0.42f}, {0.45f, 0.65f, 0.85f}},
        { 150, {0.62f, 0.60f, 0.53f}, {0.27f, 0.32f, 0.36f}, {0.60f, 0.70f, 0.80f}},   /* ammonia clouds */
        { 250, {0.80f, 0.83f, 0.86f}, {0.42f, 0.50f, 0.60f}, {0.75f, 0.85f, 0.95f}},   /* water clouds */
        { 360, {0.050f, 0.12f, 0.30f}, {0.028f, 0.075f, 0.21f}, {0.30f, 0.50f, 0.85f}},   /* clear */
        { 900, {0.030f, 0.040f, 0.065f}, {0.018f, 0.022f, 0.038f}, {0.15f, 0.20f, 0.38f}},   /* sodium and potassium */
        {1500, {0.42f, 0.36f, 0.29f}, {0.20f, 0.155f, 0.12f}, {0.50f, 0.42f, 0.35f}},   /* silicate clouds */
        {2600, {0.46f, 0.40f, 0.33f}, {0.24f, 0.19f, 0.15f}, {0.50f, 0.42f, 0.35f}}};
    static const char *S[] = {"Blue, as today.", "Pale ammonia clouds.", "Bright white water clouds.", "Too warm for clouds: deep, clear blue.",
                              "Very dark: hot sodium and potassium soak up the light.", "Clouds of rock dust, and a night side that glows."};
    double k = pow((x * SV_SOLAR * 0.7 / 4.0 + 0.7) / SV_SIGMA, 0.25), f; int i = 0, j;
    (void)t;
    g->boil_years = g->strip_years = INFINITY; g->air = 1.0f; g->facing_k = k;
    while (i < 6 && k > C[i + 1].k) i++;
    f = sv_sat((k - C[i].k) / (C[i + 1].k - C[i].k));
    for (j = 0; j < 3; j++) {
        g->zone[j] = (float)(C[i].zone[j] + f * (C[i + 1].zone[j] - C[i].zone[j]));
        g->belt[j] = (float)(C[i].belt[j] + f * (C[i + 1].belt[j] - C[i].belt[j]));
        g->haze[j] = (float)(C[i].haze[j] + f * (C[i + 1].haze[j] - C[i].haze[j]));
    }
    g->stage = S[k < 120 ? 0 : k < 200 ? 1 : k < 305 ? 2 : k < 630 ? 3 : k < 1200 ? 4 : 5];
}

/* The look of `body` after `years` of `suns` extra sunlight. Dormant hole: suns = 0. */
static inline sv_globe sv_globe_state(int body, double suns, double years)
{
    sv_globe g;
    memset(&g, 0, sizeof g);
    if (!(suns >= 0.0)) suns = 0.0;
    if (!(years >= 0.0)) years = 0.0;
    g.body = body; g.suns = suns;
    if (body == SV_EUROPA) sv_globe_europa(&g, suns, years);
    else if (body == SV_NEPTUNE) sv_globe_neptune(&g, suns, years);
    else sv_globe_earth(&g, suns, years);
    return g;
}
#endif
