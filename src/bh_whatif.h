/* SPDX-License-Identifier: Apache-2.0 */
/* bh_whatif.h - "what if this happened near us?" for every object scene.
 *
 * One set of rules for all objects. An object is a row of data/bh-whatif.tsv: its
 * light, gamma rays, X-rays, blast, beam, duration and mass. A new object needs a
 * new row, not new code. Pure C, no GL. Add bh_skyview.h for quasars (heat).
 *
 * Everything here is a MODEL built on published thresholds; labels are the caller's
 * job. NAN means unknown and must be shown as unknown.
 *
 * Thresholds, energy per area arriving at the top of the air:
 *   gamma rays 100 kJ/m2   about a third of the ozone gone worldwide: Thomas et al.
 *                          2005 (astro-ph/0411284), Melott and Thomas 2011 (1102.2830)
 *   soft X-rays 400 kJ/m2  the same harm: Brunton et al. 2023 (2210.11622)
 *   10 and 1000 kJ/m2      "some damage" and "catastrophic": Piran and Jimenez 2014 (1409.2506)
 *   steady sources         the air repairs itself in about 3 years, so 3 years of light count
 *   cosmic rays            inside a remnant, 100 times today's flux within
 *                          11 pc x (blast / 1e51 erg)^(1/3): Perkins et al. 2024 (2310.11627) */
#ifndef BH_WHATIF_H
#define BH_WHATIF_H
#include "bh_skyview.h"

enum { WI_NONE = 0, WI_BURST = 1, WI_STEADY = 2 };
typedef struct {
    const char *id, *name, *scenes; int kind;
    double mass_msun, peak_lsun, rise_d, fade_d;     /* visible light at its peak, days to rise and to fade */
    double gamma, gamma_lo, gamma_hi, xray, xray_lo, xray_hi;   /* J (burst) or W (steady), as if in all directions */
    double off_gamma, off_xray;                      /* outside the beam */
    double blast_foe, beam_deg, seconds, real_ly;
    const char *basis, *hazard, *unknown, *sources;
} wi_object;
#include "bh_whatif_objects.h"

#define WI_PC 3.0856775814913673e16
#define WI_REPAIR_S (3.0 * SV_YEAR)
#define WI_XRAY_WEIGHT 0.25          /* 100 / 400 */
/* Share of a gamma-ray flash that the air gives off again as visible light. Our assumption:
 * Smith et al. 2004 (astro-ph/0308311) find 0.2% to 4% reaching the ground as ultraviolet. */
#define WI_GLOW 0.01
#define WI_AIR_KG 1.0e4              /* air over each square meter, rounded */

static inline const wi_object *wi_find(const char *id)
{
    for (int i = 0; i < WI_COUNT; i++) if (!strcmp(wi_objects[i].id, id)) return &wi_objects[i];
    return NULL;
}
/* Chance that one of two opposite beams covers us, for a random direction. */
static inline double wi_beam_chance(const wi_object *o) { return o->beam_deg > 0 ? 1.0 - cos(o->beam_deg * SV_PI / 180.0) : 1.0; }
/* "GRB random": angle to the nearer beam for a uniform u in 0..1, all directions equally likely. */
static inline double wi_random_angle(double u) { return acos(1.0 - sv_sat(u)) * 180.0 / SV_PI; }
static inline int wi_in_beam(const wi_object *o, double angle_deg) { return o->beam_deg <= 0 || angle_deg <= o->beam_deg; }

/* Ozone-harming energy, J, weighted as gamma rays. which: -1 low, 0 default, 1 high estimate. */
static inline double wi_harm_j(const wi_object *o, int in_beam, int which)
{
    double g = which < 0 ? o->gamma_lo : which > 0 ? o->gamma_hi : o->gamma, x = which < 0 ? o->xray_lo : which > 0 ? o->xray_hi : o->xray;
    if (o->kind == WI_NONE) return NAN;
    if (o->beam_deg > 0) { double off = o->off_gamma + WI_XRAY_WEIGHT * o->off_xray; return in_beam ? g + off : off; }
    return (g + WI_XRAY_WEIGHT * x) * (o->kind == WI_STEADY ? WI_REPAIR_S : 1.0);
}
static inline double wi_per_m2(double joule, double ly) { double d = ly * SV_LY; return joule / (4.0 * SV_PI * d * d); }
static inline double wi_ly_for(double joule, double per_m2) { return sqrt(joule / (4.0 * SV_PI * per_m2)) / SV_LY; }

/* Worldwide ozone loss, 0..0.5. Cube root of the energy, 35% at 100 kJ/m2; the source
 * trusts it from 10 to a few hundred kJ/m2. Below that we go straight to zero, above it we stop. */
#define WI_OZONE_TOP 3e5
static inline double wi_ozone(double j_m2)
{
    if (!(j_m2 >= 0)) return NAN;
    if (j_m2 < 1e4) return 0.35 * cbrt(0.1) * j_m2 / 1e4;
    return 0.35 * cbrt((j_m2 < WI_OZONE_TOP ? j_m2 : WI_OZONE_TOP) / 1e5);
}
/* Sunburn light at the ground, times normal: half the ozone lets in about three times as much (Thomas et al. 2005). */
static inline double wi_uv(double loss) { return pow(1.0 - loss, -1.585); }
/* Distance inside which remnant cosmic rays are dangerous (ly), and when the blast gets there (years, Sedov, thin gas). */
static inline double wi_cosmic_ly(const wi_object *o) { return o->blast_foe > 0 ? 11.0 * cbrt(o->blast_foe) * WI_PC / SV_LY : 0.0; }
static inline double wi_blast_years(const wi_object *o, double ly)
{
    return o->blast_foe > 0 ? 1e4 * pow(ly * SV_LY / WI_PC / (12.5 * pow(o->blast_foe, 0.2)), 2.5) : INFINITY;
}
/* Dose on a world without air, gray, gamma rays only (3.0e-3 m2/kg in tissue). About 4 is deadly for people. */
static inline double wi_airless_gray(double gamma_j_m2) { return gamma_j_m2 * 3.0e-3; }

/* Impact level, in step with the quasar levels of the data screen. */
enum { WI_L_NONE, WI_L_SMALL, WI_L_HARMFUL, WI_L_SEVERE, WI_L_EXTREME, WI_L_UNKNOWN };
static const char *const wi_level_names[] = {"no direct effect expected", "small", "harmful", "severe", "extreme", "unknown"};
static inline int wi_level(double j_m2)
{
    return !(j_m2 >= 0) ? WI_L_UNKNOWN : j_m2 < 10 ? WI_L_NONE : j_m2 < 1e4 ? WI_L_SMALL : j_m2 < 1e5 ? WI_L_HARMFUL : j_m2 < 1e6 ? WI_L_SEVERE : WI_L_EXTREME;
}
/* The same for steady light, in units of sunlight: harm to skin cells before and after the
 * ozone layer thickens (Sippy et al. 2024, 2411.15341, quasar light); first and last are our choice. */
static inline int wi_light_level(double suns)
{
    return !(suns >= 0) ? WI_L_UNKNOWN : suns < 1e-3 ? WI_L_NONE : suns < 0.0104 ? WI_L_SMALL : suns < 0.0824 ? WI_L_HARMFUL : suns < 10 ? WI_L_SEVERE : WI_L_EXTREME;
}

typedef struct {
    double j_m2, ozone, uv;      /* full energy; ozone loss and ground UV at this moment */
    double suns, magnitude;      /* its visible light at this moment */
    double air_kelvin;           /* warming if all energy stayed in the air under it */
    double cosmic;               /* 0..1: how far the cosmic-ray storm has come */
    int level, in_beam, beyond;  /* beyond: past the range of the published ozone model */
    float glow, brown;           /* for the globe: air lit up by the flash (sunlit Earth = 1, at most 20); brown gas 0..1 */
} wi_state;

/* seconds: time since the first light arrived. Steady objects: time since they were put there. */
static inline wi_state wi_at(const wi_object *o, double ly, double seconds, double angle_deg)
{
    wi_state s; double day = seconds / 86400.0, yr = seconds / SV_YEAR, light, peak, rc = wi_cosmic_ly(o), storm = 0;
    memset(&s, 0, sizeof s);
    s.in_beam = wi_in_beam(o, angle_deg);
    s.j_m2 = wi_per_m2(wi_harm_j(o, s.in_beam, 0), ly); s.level = wi_level(s.j_m2); s.beyond = s.j_m2 > WI_OZONE_TOP;
    s.suns = sv_suns(o->peak_lsun, ly);
    if (o->kind == WI_STEADY && o->peak_lsun > 0) { int l = wi_light_level(s.suns); if (s.level == WI_L_UNKNOWN || l > s.level) s.level = l; }
    if (o->kind == WI_NONE || isnan(s.j_m2)) {     /* no number for the harm: light only, if there is any */
        s.ozone = s.uv = s.air_kelvin = NAN; s.magnitude = s.suns > 0 ? sv_magnitude(s.suns) : NAN;
        if (o->kind == WI_NONE) s.suns = NAN;
        return s;
    }
    peak = wi_ozone(s.j_m2);
    if (o->kind == WI_STEADY) { light = 1; s.ozone = peak * (1 - exp(-yr)); s.brown = (float)s.ozone; }
    else {
        double build = 1 - exp(-seconds / (0.3 * o->seconds + 2.0e6));      /* weeks, or as long as the source shines */
        light = day < o->rise_d ? pow(sv_sat(day / o->rise_d), 2) : exp(-(day - o->rise_d) / (o->fade_d + 1e-9));
        s.ozone = peak * build * exp(-yr / 4.0);                            /* 35% falls to 10% in 5 years */
        s.brown = (float)(peak * exp(-yr) * (1 - exp(-3 * seconds / o->seconds)));
        if (s.in_beam && seconds <= o->seconds && o->seconds < 100) s.glow = (float)fmin(s.j_m2 / o->seconds * WI_GLOW / (0.3 * SV_SOLAR), 20.0);
    }
    if (rc > 0 && ly < rc) {
        double t = yr - wi_blast_years(o, ly);
        if (t > 0) { storm = (1 - exp(-t / 30.0)) * exp(-t / 5000.0); s.cosmic = storm; s.ozone = fmax(s.ozone, storm * fmin(0.5, 0.3 * rc / ly)); }
        if (s.level < WI_L_SEVERE) s.level = WI_L_SEVERE;
    }
    s.uv = wi_uv(s.ozone); s.suns *= light; s.magnitude = s.suns > 0 ? sv_magnitude(s.suns) : INFINITY;
    s.air_kelvin = s.j_m2 / (WI_AIR_KG * 1000.0);
    return s;
}
#endif
