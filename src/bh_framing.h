/* SPDX-License-Identifier: Apache-2.0 */
/* bh_framing.h - the opening camera: how big the hole's shadow is on frame 1.
 *
 * Maintainer finding: starting from a super far out zoom is not optimal. A
 * playlist preset should open with the hole already filling the frame, so the
 * first second reads as a black hole and not as a speck.
 *
 * The one rule in this header is bfw_open_ok(): the opening camera is close
 * enough when the shadow's height covers at least BFW_MIN_SHADOW_FRAC (a
 * quarter) of the frame height from the first frame, and the approach to that
 * distance is never longer than BFW_MAX_APPROACH_S seconds. A scene with a
 * deliberate dolly (the galaxy zoom) keeps its dive; that is declared in the
 * table below, not inferred.
 *
 * The geometry is the one the renderer already uses for the telemetry HUD.
 * A Schwarzschild shadow seen from a static observer at radius r (in r_s) has
 * angular radius sin(alpha) = b_crit sqrt(1 - 1/r) / r with b_crit = 3 sqrt(3) / 2
 * (blackhole_mass.h: bh_mass_shadow(r) is the same formula doubled, in
 * degrees). The half-height of the frame is tan(fov/2) / lens, where lens is
 * the shader's u_radius: the ray p = (.x, .y) / resolution.y / u_radius, so
 * a unit of y is lens * tan(fov/2) in tangent space. Hence
 *
 *   shadow_radius_fraction(r, fov, lens) = sin(alpha) / (lens tan(fov/2))
 *
 * is the shadow radius as a fraction of the frame half-height (identical to
 * the HUD's shadow px over the frame half-height in px). The shadow's HEIGHT
 * as a fraction of the frame height is twice that: the diameter is twice the
 * radius and both fractions divide by the same frame scale, so the factor of
 * two carries straight through:
 *
 *   shadow_height_frac(r, fov, lens) = 2 sin(alpha) / (lens tan(fov/2))
 *
 * bfw_shadow_height_frac() is the number the rule, the tests and the docs
 * table use; bfw_shadow_radius_frac() is the HUD's number.
 *
 * Header-only, no globals and no allocation: the engine, the harness and the
 * host tests all include it. Every function is `static inline` so a header
 * included in more than one translation unit links cleanly.
 */
#ifndef BH_FRAMING_H
#define BH_FRAMING_H
#include <math.h>
#include <stddef.h>
#include <string.h>

/* Shadow height, as a fraction of the frame height: from the first frame. */
#define BFW_MIN_SHADOW_FRAC 0.25
/* Longest approach to the opening distance (seconds). */
#define BFW_MAX_APPROACH_S 5.0
/* No shot opens closer than this many r_s: inside it the shadow fills the
 * frame and the Newtonian-ish camera paths misbehave. */
#define BFW_MIN_OPEN_RS 3.4
/* The margin every comparison against BFW_MIN_SHADOW_FRAC carries: a camera
 * pinned to the exact boundary must not fail on float rounding. */
#define BFW_EPS 1e-9
/* Fallback when a caller has no lens/field of view at hand: the classic
 * 60 degree vertical field of view with the default lens. */
#define BFW_DEFAULT_FOV 60.0
#define BFW_DEFAULT_LENS 1.0

/* The critical impact parameter of a Schwarzschild shadow, in r_s:
 * b_crit = 3 sqrt(3) / 2 = 2.59807621135331594... The literal below is that
 * value rounded to the nearest double (same as computing 3.0*sqrt(3.0)/2.0). */
#define BFW_B_CRIT 2.598076211353316

/* Pi, to the double's precision: the header is compiled under the project's
 * strict c11, where <math.h> does not have to define M_PI. */
#define BFW_PI 3.14159265358979323846

/* The furthest distance the solver scans before reporting "the shadow never
 * gets small enough to matter": 1e7 r_s is far outside every shipped shot. */
#define BFW_FAR_RS 1e7

/* sine of the shadow's angular radius from a static observer at r r_s. */
static inline double bfw_shadow_sine(double r) {
    if (!(r > 1.0)) return 0.0;
    double s = BFW_B_CRIT * sqrt(1.0 - 1.0 / r) / r;
    return s > 1.0 ? 1.0 : s;
}

/* Shadow radius as a fraction of the frame half-height (the telemetry
 * "shadow px" number divided by the frame half-height in pixels). */
static inline double bfw_shadow_radius_frac(double r_rs, double fov_deg, double lens) {
    if (!(fov_deg > 0.0 && fov_deg < 180.0)) fov_deg = BFW_DEFAULT_FOV;
    if (!(lens > 0.0)) lens = BFW_DEFAULT_LENS;
    double half = lens * tan(fov_deg * BFW_PI / 360.0);
    if (!(half > 0.0)) return 0.0;
    return bfw_shadow_sine(r_rs) / half;
}

/* Shadow height (its diameter across the frame) as a fraction of the frame
 * height: the number the opening rule and the tests talk about. Twice the
 * radius fraction above, NOT equal to it: the diameter is two shadow radii
 * over the same frame scale the radius fraction divides by, so the factor of
 * two carries straight through. BFW_MIN_SHADOW_FRAC is a bar on THIS number. */
static inline double bfw_shadow_height_frac(double r_rs, double fov_deg, double lens) {
    return 2.0 * bfw_shadow_radius_frac(r_rs, fov_deg, lens);
}

/* The FURTHEST distance at which the shadow still covers `frac` of the frame
 * height, in r_s: the boundary beyond which the shadow is too small. The
 * height fraction DECREASES as the camera moves out, so for any r between
 * floor and this boundary the shadow meets the bar, and past it it does not.
 * -1 when even a camera at BFW_MIN_OPEN_RS shows less than `frac` (an absurd
 * wide shot, a telephoto that cannot reach the bar at all).
 *
 * The rule "the shadow covers at least `frac`" is therefore a CAP on distance,
 * not a floor: an opening has to be at or INSIDE this boundary. Callers take
 * the minimum of the shot's own framing and this boundary, so nothing opens
 * further out than the shadow allows, while a shot already inside it is
 * untouched. Never returns a distance under BFW_MIN_OPEN_RS: the boundary
 * cannot be inside the floor when the floor itself meets the bar. */
static inline double bfw_furthest_ok_distance(double frac, double fov_deg, double lens) {
    if (!(frac > 0.0)) return -1.0;
    if (bfw_shadow_height_frac(BFW_MIN_OPEN_RS, fov_deg, lens) < frac) return -1.0;
    /* The fraction is monotone decreasing in r above the photon sphere, so
     * bracket: lo satisfies the target (fraction >= frac), hi does not. Moving
     * lo up while it still satisfies converges on the LAST r that satisfies,
     * i.e. the furthest valid distance: the boundary.
     *
     * The bracket spans 3.4 to 1e7 r_s (six orders of magnitude) and the
     * fraction falls off like 1/r, so subdivide GEOMETRICALLY (the midpoint is
     * sqrt(lo*hi), i.e. a fixed ratio per step): a linear midpoint would spend
     * every early step refining the low end while hi stayed at 1e7, losing the
     * boundary's mantissa at large distances. 200 log-space halvings pin the
     * boundary to double precision across the whole range. */
    double lo = BFW_MIN_OPEN_RS, hi = BFW_FAR_RS;
    for (int i = 0; i < 200; i++) {
        double mid = sqrt(lo * hi);
        if (bfw_shadow_height_frac(mid, fov_deg, lens) >= frac) lo = mid;
        else hi = mid;
    }
    return lo;
}

/* The opening distance for a shot: the shot's own close framing (`want`),
 * held at or inside the furthest distance the shadow allows (`frac`), and
 * never inside the floor. When the bar is unreachable the shot keeps its own
 * framing; when `want` is already inside the boundary it is returned as is,
 * bit for bit. */
static inline double bfw_opening_distance(double want_rs, double frac,
                                          double fov_deg, double lens) {
    double limit = bfw_furthest_ok_distance(frac, fov_deg, lens);
    if (limit <= 0.0) limit = BFW_FAR_RS;   /* no distance meets the bar: keep the shot's own framing */
    double d = want_rs < limit ? want_rs : limit;   /* at or inside the boundary */
    if (!(d >= BFW_MIN_OPEN_RS)) d = BFW_MIN_OPEN_RS;
    return d;
}

/* The opening rule, in one place so the camera, the harness and the tests
 * cannot drift apart. Exempt shots (a deliberate dive) always pass and are
 * reported as exempt. */
static inline int bfw_open_ok(double open_rs, double fov_deg, double lens,
                              double approach_s, int exempt) {
    if (exempt) return 1;
    if (!(open_rs >= BFW_MIN_OPEN_RS)) return 0;
    if (bfw_shadow_height_frac(open_rs, fov_deg, lens) + BFW_EPS < BFW_MIN_SHADOW_FRAC)
        return 0;
    if (!(approach_s <= BFW_MAX_APPROACH_S + BFW_EPS)) return 0;
    return 1;
}

/* What one shipped preset opens with, and what the rule decides about it.
 *
 * preset      the id shipped in assets/screensaver-chooser/options/presets/blackhole/
 * shot        "director" (the shot sequence the single hole and every scene
 *             use), "drift" (the slow-orbit scene camera) or "galaxy-zoom"
 *             (the named scene with its own dive)
 * scene       the scene the preset's shipped .conf selects
 * fov, lens   the vertical field of view and the shader lens the opening
 *             frame is drawn with (the engine's defaults: 60 degrees, lens 1;
 *             the scripted single hole is drawn at lens 1.3)
 * open_rs     the distance the opening frame starts at, in r_s: the scene's
 *             near distance for the scene shots, the director's first frame
 *             otherwise
 * approach_s  how long the shot takes to reach its closest framing
 * exempt      a deliberate dolly: the dive itself is the shot */
typedef struct {
    const char *preset;
    const char *shot;
    const char *scene;
    double fov, lens, open_rs, approach_s;
    int exempt;
} BhOpenCam;

static const BhOpenCam bh_open_cams[] = {
    /* Single hole, scripted (style=enhanced, the default shot): the director's
     * first frame sits at the near framing the enhanced init plans. */
    {"sagittarius-a-star", "director", "single", 60.0, 1.3, 10.0, 4.0, 0},
    {"m87-star",           "director", "single", 60.0, 1.3, 10.0, 4.0, 0},
    {"gaia-bh1",           "director", "single", 60.0, 1.3, 13.0, 4.0, 0},
    {"cygnus-x-1",         "director", "single", 60.0, 1.3, 13.0, 4.0, 0},
    {"gw150914",           "director", "merger", 60.0, 1.0, 28.0, 4.0, 0},
    {"gaia-bh3",           "director", "single", 60.0, 1.3, 13.0, 4.0, 0},
    {"christmas",          "director", "single", 60.0, 1.3, 10.0, 4.0, 0},
    /* Scenes: the near distance is the closest the shot sequence ever comes,
     * and it is the first frame too (see BH_SC_DMIN / BH_SC_DMAX). */
    {"binary",             "director", "binary",           60.0, 1.0, 26.0, 4.0, 0},
    {"binary-quasars",     "director", "binary",           60.0, 1.0, 26.0, 4.0, 0},
    {"merger",             "director", "merger",           60.0, 1.0, 28.0, 4.0, 0},
    {"at2022cmc",          "director", "tidal-disruption", 60.0, 1.0, 20.0, 4.0, 0},
    {"tidal-disruption",   "director", "tidal-disruption", 60.0, 1.0, 20.0, 4.0, 0},
    {"three-body",         "director", "three-body",       60.0, 1.0, 24.0, 4.0, 0},
    /* The deliberate dive: a whole galaxy first, the nucleus at the end. The
     * 60 s approach is the dive itself, not an accidental far-out zoom; exempt
     * means the 5 s limit and the 25% first-frame floor deliberately do NOT
     * apply, because arriving at the close framing IS the shot. */
    {"galaxy-zoom",        "galaxy-zoom", "galaxy-zoom",   60.0, 1.0, 26000.0, 60.0, 1},
};

static const size_t bh_open_cams_count = sizeof bh_open_cams / sizeof bh_open_cams[0];

static inline const BhOpenCam *bh_open_cam_find(const char *preset) {
    if (!preset) return NULL;
    for (size_t i = 0; i < bh_open_cams_count; i++)
        if (!strcmp(bh_open_cams[i].preset, preset)) return &bh_open_cams[i];
    return NULL;
}

/* The opening distance the engine hands bhd_open() for one shot, in one
 * place so the engine and the tests cannot drift apart:
 * - an EXEMPT shot (a deliberate dolly, e.g. galaxy-zoom) opens at the
 *   open_rs its table entry declares -- the dive's far start -- NOT at the
 *   scene's near distance: the 25% first-frame floor and the furthest-ok
 *   boundary deliberately do not apply to it (docs/BLACKHOLE-FRAMING.md),
 *   so the shadow cap is not clamped onto it. Only the director's own floor
 *   (BFW_MIN_OPEN_RS inside bhd_open) still applies.
 * - every other shot opens at its own close framing: the scene's near
 *   distance, or the entry's open_rs when that sits INSIDE it (a CLOSER
 *   option only), held at or inside the furthest distance the shadow allows
 *   and never inside the floor (bfw_opening_distance()).
 * `cam` may be NULL (no table entry for the preset): the scene's near
 * distance then stands as the shot's own framing. */
static inline double bfw_opening_for_cam(const BhOpenCam *cam, double nr_rs,
                                         double fov_deg, double lens) {
    if (cam && cam->exempt) return cam->open_rs;
    double want = nr_rs;
    if (cam && cam->open_rs < nr_rs) want = cam->open_rs;
    return bfw_opening_distance(want, BFW_MIN_SHADOW_FRAC, fov_deg, lens);
}

/* The presets the shipped table covers, as a comma separated list, so a test
 * or a tool can assert the table has no gap (see docs/BLACKHOLE-FRAMING.md). */
static const char bh_open_cams_ids[] =
    "sagittarius-a-star,m87-star,gaia-bh1,cygnus-x-1,gw150914,gaia-bh3,"
    "christmas,binary,binary-quasars,merger,at2022cmc,tidal-disruption,"
    "three-body,galaxy-zoom";

#endif
