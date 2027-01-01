/* SPDX-License-Identifier: Apache-2.0 */
/* bh_geodesic.c - Schwarzschild timelike geodesics: RK4 in proper time.
 *
 * Equations of motion in proper time tau with constants E and L:
 *   dr/dtau   = pr
 *   dpr/dtau  = -1/r^2 + L^2/r^3 - 3 L^2/r^4
 *   dphi/dtau = L/r^2
 *   dt/dtau   = E / (1 - 2/r)
 * The step is classical RK4 with h = 0.02 r^1.5 clamped to [1e-4, 2.0],
 * chosen by the state at the start of the step and shortened by bisection
 * when it would cross the horizon, so the state stops on the exterior
 * cutoff r = 2.001. The integration itself has no heap state. Its probe
 * planner keeps a bounded resampling record on the heap so a 4096-sample
 * path does not inflate the caller stack. No exp or pow is used; sqrt is
 * correctly rounded, so the result is bit-identical across targets (built
 * with -ffp-contract=off).
 */
#include "bh_geodesic.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define GEO_R_PLUNGE 2.001
/* The horizon itself. No RK4 stage and no recorded sample may sit at or
 * inside it: dt/dtau = E r / (r - 2) changes sign there, so a stage inside
 * would subtract coordinate time instead of adding it. */
#define GEO_HORIZON 2.0
/* Floor for the (r - 2) denominator of dt/dtau in an RK4 stage. */
#define GEO_DEN_MIN 1e-6
#define GEO_STEP_C 0.02
#define GEO_STEP_MIN 1e-4
#define GEO_STEP_MAX 2.0

/* Bisection budget for the horizon-crossing step: fixed, so deterministic. */
#define GEO_HORIZON_ITERS 60
/* Bisection budget for the potential peak: fixed, so deterministic. */
#define GEO_PEAK_ITERS 200

double bh_geo_step_size(double r)
{
    double h;
    if (!(r > 0.0))
        return GEO_STEP_MIN;
    h = GEO_STEP_C * r * sqrt(r);
    if (h < GEO_STEP_MIN)
        h = GEO_STEP_MIN;
    if (h > GEO_STEP_MAX)
        h = GEO_STEP_MAX;
    return h;
}

/* Derivative of the state with respect to proper time. */
static void geo_deriv(double E, double L, double r, double pr,
                      double *dr, double *dpr, double *dphi, double *dt)
{
    double r2 = r * r;
    double L2 = L * L;
    *dr = pr;
    *dpr = -1.0 / r2 + L2 / (r2 * r) - 3.0 * L2 / (r2 * r2);
    *dphi = L / r2;
    /* dt/dtau = E / (1 - 2/r) = E r / (r - 2). The step controller below
     * keeps every stage outside the horizon, so the denominator stays
     * positive; a stage exactly on r = 2 would divide by zero, so an exact
     * zero is replaced by a small positive value as a last-resort guard. */
    {
        double den = r - 2.0;
        if (den == 0.0)
            den = GEO_DEN_MIN;
        *dt = E * r / den;
    }
}

/* One classical RK4 step of size h from state s into out. The stage radii
 * are tracked so the caller can keep them outside the horizon; r_stage_min
 * receives the smallest of them (NULL to skip). */
static void geo_rk4(double E, double L, const BhGeoState *s, double h,
                    BhGeoState *out, double *r_stage_min)
{
    double k1r, k1pr, k1phi, k1t;
    double k2r, k2pr, k2phi, k2t;
    double k3r, k3pr, k3phi, k3t;
    double k4r, k4pr, k4phi, k4t;
    double r2, pr2, r3, pr3, r4, pr4;
    double rmin = s->r;

    geo_deriv(E, L, s->r, s->pr, &k1r, &k1pr, &k1phi, &k1t);

    r2 = s->r + 0.5 * h * k1r;
    pr2 = s->pr + 0.5 * h * k1pr;
    geo_deriv(E, L, r2, pr2, &k2r, &k2pr, &k2phi, &k2t);

    r3 = s->r + 0.5 * h * k2r;
    pr3 = s->pr + 0.5 * h * k2pr;
    geo_deriv(E, L, r3, pr3, &k3r, &k3pr, &k3phi, &k3t);

    r4 = s->r + h * k3r;
    pr4 = s->pr + h * k3pr;
    geo_deriv(E, L, r4, pr4, &k4r, &k4pr, &k4phi, &k4t);

    if (r_stage_min) {
        if (r2 < rmin)
            rmin = r2;
        if (r3 < rmin)
            rmin = r3;
        if (r4 < rmin)
            rmin = r4;
        *r_stage_min = rmin;
    }
    out->tau = s->tau + h;
    out->r = s->r + h * (k1r + 2.0 * k2r + 2.0 * k3r + k4r) / 6.0;
    out->pr = s->pr + h * (k1pr + 2.0 * k2pr + 2.0 * k3pr + k4pr) / 6.0;
    out->phi = s->phi + h * (k1phi + 2.0 * k2phi + 2.0 * k3phi + k4phi) / 6.0;
    out->t = s->t + h * (k1t + 2.0 * k2t + 2.0 * k3t + k4t) / 6.0;
}

/* True when a step of size h from s would end at or inside the exterior
 * cutoff, or put an RK4 stage at or inside the horizon. */
static int geo_step_crosses(double E, double L, const BhGeoState *s, double h)
{
    BhGeoState end;
    double rmin;
    geo_rk4(E, L, s, h, &end, &rmin);
    return end.r <= GEO_R_PLUNGE || rmin <= GEO_HORIZON;
}

void bh_geo_step(double E, double L, BhGeoState *s)
{
    double h = bh_geo_step_size(s->r);
    BhGeoState end;

    /* Coordinate time diverges at the horizon, so a step must not cross
     * it. When the full step would end at or inside the exterior cutoff
     * (or put a stage inside the horizon), shorten it by bisection to the
     * last step that ends just outside the cutoff: the state lands on the
     * cutoff, where bh_geo_fate reports the plunge, and every stage stays
     * outside the horizon. A state already at or inside the cutoff is
     * terminal; leave it untouched. */
    if (s->r <= GEO_R_PLUNGE)
        return;
    if (s->pr < 0.0 && geo_step_crosses(E, L, s, h)) {
        double lo = 0.0, hi = h;
        int i;
        for (i = 0; i < GEO_HORIZON_ITERS; i++) {
            double mid = 0.5 * (lo + hi);
            if (geo_step_crosses(E, L, s, mid))
                hi = mid;
            else
                lo = mid;
        }
        h = hi;
    }
    geo_rk4(E, L, s, h, &end, NULL);
    *s = end;
}

BhGeoFate bh_geo_fate(const BhGeoState *s, double r_start)
{
    if (s->r <= GEO_R_PLUNGE)
        return BH_GEO_PLUNGE;
    if (s->pr > 0.0 && s->r >= r_start)
        return BH_GEO_ESCAPE;
    return BH_GEO_RUNNING;
}

/* For a particle with angular momentum L the effective potential
 * V(r) = (1 - 2/r)(1 + L^2/r^2) has its peak at the unstable circular
 * orbit. Setting dV/dr = 0 gives L^2 = r^2 / (r - 3), so the peak value
 * (1 - 2/r)(1 + L^2/r^2) = 2 (r - 2)^2 / (r (r - 3)) is a function of
 * the peak radius alone. It falls from infinity at r = 3 (the photon
 * sphere) to 8/9 at r = 6 (the ISCO), where the peak and the minimum
 * merge.
 *
 * For an energy E above sqrt(8/9) the critical angular momentum is where
 * the peak equals E^2, so the critical periapsis r_c is the unique root
 * of that function against E^2, found by bisection on r in (3, 6). For
 * E = 1 the peak sits at r = 4 and L = 4. */
static double geo_peak_value(double r)
{
    double r2 = r * r;
    double L2 = r2 / (r - 3.0);
    return (1.0 - 2.0 / r) * (1.0 + L2 / r2);
}

/* Critical periapsis for energy E: the r in [3, 6] where the potential
 * peak equals E^2. The peak value falls monotonically over that range
 * (infinity at r = 3 to 8/9 at r = 6), so the bisection always ends on a
 * definite answer: an E^2 outside the range drives it to the matching end
 * (r = 3 for E^2 above the peak, r = 6 for E at or below the ISCO
 * energy), which is the capture limit in those regimes. */
double bh_geo_capture_r(double E)
{
    double lo = 3.0, hi = 6.0;
    double target = E * E;
    int i;
    for (i = 0; i < GEO_PEAK_ITERS; i++) {
        double mid = 0.5 * (lo + hi);
        if (geo_peak_value(mid) > target)
            lo = mid;
        else
            hi = mid;
    }
    return 0.5 * (lo + hi);
}

double bh_geo_capture_L(double E)
{
    double r = bh_geo_capture_r(E);
    return sqrt(r * r / (r - 3.0));
}

/* ---------------------------------------------------------------------- */
/* Probe launch to sampled path                                             */
/* ---------------------------------------------------------------------- */

/* Launch radius: 60 rs. */
#define PROBE_R_START 120.0

/* Feature radii in units of M (r = 2 rs). The horizon marker is not the
 * physical horizon r = 2: the integrator stops a plunge at the exterior
 * cutoff GEO_R_PLUNGE, so no sample ever reaches r = 2. The marker is the
 * first sample at or inside the cutoff, the last point with a valid
 * coordinate time. */
#define PROBE_R_ISCO 6.0
#define PROBE_R_PHOTON 3.0

/* Step budget for one planned path. A path that neither plunges nor
 * escapes within it ends BH_GEO_BOUND. */
#define PROBE_MAX_STEPS 4000000

/* Deterministic sine and cosine. libm's sin and cos are not correctly
 * rounded and differ between targets, so the probe planner uses a fixed
 * range reduction to a quadrant plus a polynomial with literal
 * coefficients. The coefficients and the evaluation order are part of
 * the determinism contract: the golden probe file depends on them. */
#define PROBE_PI_2 1.57079632679489661923132169163975144
#define PROBE_PI 3.14159265358979323846264338327950288

/* |x| <= pi/4 polynomials, absolute error below 2e-10. */
static double probe_sin_poly(double x)
{
    double x2 = x * x;
    return x * (1.0
                + x2 * (-1.0 / 6.0
                        + x2 * (1.0 / 120.0
                                + x2 * (-1.0 / 5040.0
                                        + x2 * (1.0 / 362880.0
                                                + x2 * (-1.0 / 39916800.0))))));
}

static double probe_cos_poly(double x)
{
    double x2 = x * x;
    return 1.0
           + x2 * (-1.0 / 2.0
                   + x2 * (1.0 / 24.0
                           + x2 * (-1.0 / 720.0
                                   + x2 * (1.0 / 40320.0
                                           + x2 * (-1.0 / 3628800.0)))));
}

static double probe_sin(double x)
{
    double n = (double)(long long)(x / PROBE_PI_2 + (x < 0.0 ? -0.5 : 0.5));
    double r = x - n * PROBE_PI_2;
    int q = (int)n & 3;
    if (q < 0)
        q += 4;
    switch (q) {
    case 0: return probe_sin_poly(r);
    case 1: return probe_cos_poly(r);
    case 2: return -probe_sin_poly(r);
    default: return -probe_cos_poly(r);
    }
}

static double probe_cos(double x)
{
    return probe_sin(x + PROBE_PI_2);
}

BhProbeLaunch bh_probe_from_moment(const BhMoment *m)
{
    BhProbeLaunch l;
    l.aim_deg = (double)m->aim * 360.0 / 64.0;
    l.pass_rs = 1.0 + (double)m->pass * 39.0 / 127.0;
    l.v_inf = 0.01 + (double)m->speed * 0.89 / 63.0;
    return l;
}

/* Launch energy from the velocity at infinity: E = 1 / sqrt(1 - v^2). */
static double probe_energy(double v_inf)
{
    double v = v_inf;
    if (v <= 0.0)
        v = 0.01;
    if (v > 0.9)
        v = 0.9;
    return 1.0 / sqrt(1.0 - v * v);
}

/* Launch angular momentum for a requested periapsis r_p (units of M) at
 * energy E. If r_p is at or inside the capture limit the orbit is made
 * to plunge, scaled linearly from the critical orbit; otherwise the
 * turning-point condition L^2 = r_p^2 (E^2 / (1 - 2/r_p) - 1) puts the
 * periapsis at r_p. */
static double probe_angular_momentum(double E, double r_p)
{
    double r_cap = bh_geo_capture_r(E);
    double L_cap = bh_geo_capture_L(E);
    double den;
    if (!(r_p > 0.0))
        r_p = 1e-6;
    if (r_p <= r_cap)
        return L_cap * r_p / r_cap;
    den = 1.0 - 2.0 / r_p;
    if (!(den > 0.0))
        return L_cap * r_p / r_cap;
    {
        double L2 = r_p * r_p * (E * E / den - 1.0);
        if (!(L2 > 0.0) || !(L2 < 1e12))
            return L_cap * r_p / r_cap;
        return sqrt(L2);
    }
}

/* Rotate (x, y) by the aim, given in radians. Near-quarter turns (aim
 * within 1e-9 of a multiple of pi/2) are taken on the pair itself so aim
 * 0, 90, 180 and 270 degrees map the coordinates exactly; the tolerance
 * avoids relying on pi arithmetic landing on an exact value. */
static void probe_rotate(double aim, double x, double y,
                         double *ox, double *oy)
{
    double q = aim / PROBE_PI_2;
    long long qi = (q < 0.0) ? (long long)(q - 0.5) : (long long)(q + 0.5);
    double err = q - (double)qi;
    if (err < 0.0)
        err = -err;
    if (err * PROBE_PI_2 < 1e-9) {
        int turn = (int)(((qi % 4) + 4) % 4);
        switch (turn) {
        case 0: *ox = x; *oy = y; return;
        case 1: *ox = -y; *oy = x; return;
        case 2: *ox = -x; *oy = -y; return;
        default: *ox = y; *oy = -x; return;
        }
    }
    *ox = x * probe_cos(aim) - y * probe_sin(aim);
    *oy = x * probe_sin(aim) + y * probe_cos(aim);
}

void bh_probe_plan(const BhProbeLaunch *l, BhProbePath *out)
{
    double E = probe_energy(l->v_inf);
    double r_p = 2.0 * l->pass_rs;
    double L = probe_angular_momentum(E, r_p);
    double aim = l->aim_deg * PROBE_PI / 180.0;
    double r_start = PROBE_R_START;
    BhGeoState cur;
    BhGeoFate fate = BH_GEO_BOUND;
    double r_min = r_start;
    int idx_isco = -1, idx_photon = -1, idx_horizon = -1;
    int nraw = 0;
    const int stride = 2;
    int k = 0;
    int steps;
    double dr;

    out->fate = BH_GEO_RUNNING;
    out->idx_isco = -1;
    out->idx_photon = -1;
    out->idx_horizon = -1;
    out->r_min_rs = r_start / 2.0;

    /* The trajectory is kept in the sample array itself as a running
     * record of (r, phi) in polar form (x, y), one entry every stride
     * steps, until the array is full; see the resample below. Sampling
     * stops once the record is full and the last slot is replaced by the
     * final state, so the record never overflows and the path still ends
     * at the fate. The stride depends only on the step count, so the
     * result stays deterministic. */
    cur.tau = 0.0;
    cur.t = 0.0;
    cur.r = r_start;
    cur.phi = 0.0;
    dr = E * E - (1.0 - 2.0 / r_start) * (1.0 + L * L / (r_start * r_start));
    cur.pr = dr > 0.0 ? -sqrt(dr) : 0.0;
    out->s[nraw].x = (float)(cur.r * probe_cos(cur.phi));
    out->s[nraw].y = (float)(cur.r * probe_sin(cur.phi));
    out->s[nraw].tau = (float)cur.tau;
    out->s[nraw].t = (float)cur.t;
    nraw++;

    for (steps = 0; steps < PROBE_MAX_STEPS; steps++) {
        BhGeoFate f;
        bh_geo_step(E, L, &cur);
        k++;
        if (cur.r < r_min)
            r_min = cur.r;
        /* Check the fate before recording: a terminal state is appended
         * below, and a running state is sampled on the stride. The step
         * controller stops a plunge at the exterior cutoff, so the state
         * recorded here is always outside the horizon and its coordinate
         * time is valid. */
        f = bh_geo_fate(&cur, r_start);
        if (f != BH_GEO_RUNNING) {
            fate = f;
            break;
        }
        if (k % stride == 0 && nraw < BH_PROBE_MAX_SAMPLES) {
            out->s[nraw].x = (float)(cur.r * probe_cos(cur.phi));
            out->s[nraw].y = (float)(cur.r * probe_sin(cur.phi));
            out->s[nraw].tau = (float)cur.tau;
            out->s[nraw].t = (float)cur.t;
            nraw++;
        }
    }
    if (steps >= PROBE_MAX_STEPS)
        fate = BH_GEO_BOUND;
    if (fate != BH_GEO_BOUND) {
        /* The loop stopped at a terminal state before recording it: append
         * it so the path ends at the fate. For a plunge this is the state
         * on the exterior cutoff, the last point with a valid coordinate
         * time. The clamp keeps the write inside the array if the record
         * is ever full here; it replaces the last sampled entry in that
         * case. */
        if (nraw >= BH_PROBE_MAX_SAMPLES)
            nraw = BH_PROBE_MAX_SAMPLES - 1;
        out->s[nraw].x = (float)(cur.r * probe_cos(cur.phi));
        out->s[nraw].y = (float)(cur.r * probe_sin(cur.phi));
        out->s[nraw].tau = (float)cur.tau;
        out->s[nraw].t = (float)cur.t;
        nraw++;
    } else if (k % stride != 0) {
        /* The final state was not sampled by the loop: append it. The
         * clamp keeps the write inside the array if the record is ever
         * full here; it replaces the last sampled entry in that case. */
        if (nraw >= BH_PROBE_MAX_SAMPLES)
            nraw = BH_PROBE_MAX_SAMPLES - 1;
        out->s[nraw].x = (float)(cur.r * probe_cos(cur.phi));
        out->s[nraw].y = (float)(cur.r * probe_sin(cur.phi));
        out->s[nraw].tau = (float)cur.tau;
        out->s[nraw].t = (float)cur.t;
        nraw++;
    } else if (nraw == BH_PROBE_MAX_SAMPLES) {
        /* The loop sampled this step, but the record is full: write the
         * final state over the last slot so the path ends at the fate. */
        out->s[nraw - 1].x = (float)(cur.r * probe_cos(cur.phi));
        out->s[nraw - 1].y = (float)(cur.r * probe_sin(cur.phi));
        out->s[nraw - 1].tau = (float)cur.tau;
        out->s[nraw - 1].t = (float)cur.t;
    }

    /* Resample the record uniformly in tau, then rotate the plane by the
     * aim and convert to rs. The record is moved to a bounded heap copy
     * first so the in-place write below can never overwrite a record still
     * needed for a later interpolation. That keeps the 4096-sample output
     * on the caller's stack without adding a second full-size stack record. */
    {
        BhProbeSample *rec;
        double tau0, tau1;
        int i;
        if (nraw < 1)
            nraw = 1;
        rec = (BhProbeSample *)malloc((size_t)nraw * sizeof(BhProbeSample));
        if (!rec) {
            out->n = 0;
            out->fate = fate;
            out->idx_isco = -1;
            out->idx_photon = -1;
            out->idx_horizon = -1;
            out->r_min_rs = r_min / 2.0;
            return;
        }
        memcpy(rec, out->s, (size_t)nraw * sizeof(BhProbeSample));
        tau0 = (double)rec[0].tau;
        tau1 = (double)rec[nraw - 1].tau;
        if (nraw > 1 && tau1 > tau0) {
            double h = (tau1 - tau0) / (double)(nraw - 1);
            int j = 0;
            for (i = 0; i < nraw; i++) {
                double tt = tau0 + h * (double)i;
                BhProbeSample q;
                double ox, oy;
                if (i == nraw - 1) {
                    q = rec[nraw - 1];
                } else {
                    /* Bracket [j, j + 1] around tt. The scan stops at
                     * j + 2 < nraw and i < nraw - 1, so j <= nraw - 2
                     * always; the clamp below states that bound outright. */
                    while (j + 2 < nraw && (double)rec[j + 1].tau < tt)
                        j++;
                    if (j > nraw - 2)
                        j = nraw - 2;
                    if (j < 0)
                        j = 0;
                    {
                        const BhProbeSample *a = &rec[j];
                        const BhProbeSample *b = &rec[j + 1];
                        double ta = (double)a->tau;
                        double tb = (double)b->tau;
                        double span = tb - ta;
                        double f;
                        if (!(span > 1e-12) || !(span < 1e12))
                            f = 0.0;
                        else
                            f = (tt - ta) / span;
                        q.x = (float)((double)a->x + f * ((double)b->x - (double)a->x));
                        q.y = (float)((double)a->y + f * ((double)b->y - (double)a->y));
                        q.tau = (float)tt;
                        q.t = (float)((double)a->t + f * ((double)b->t - (double)a->t));
                    }
                }
                probe_rotate(aim, (double)q.x / 2.0, (double)q.y / 2.0,
                             &ox, &oy);
                out->s[i].x = (float)ox;
                out->s[i].y = (float)oy;
                out->s[i].tau = q.tau;
                out->s[i].t = q.t;
            }
            out->n = nraw;
        } else {
            double ox, oy;
            probe_rotate(aim, (double)rec[0].x / 2.0,
                         (double)rec[0].y / 2.0, &ox, &oy);
            out->s[0].x = (float)ox;
            out->s[0].y = (float)oy;
            out->n = 1;
        }
        free(rec);
    }

    /* Feature markers: the first sample at or inside each radius. The
     * horizon marker is the plunge's terminal sample on the exterior
     * cutoff: coordinate time is reported only up to that point, and the
     * physical horizon r = 2 is never sampled. */
    {
        int i;
        for (i = 0; i < out->n; i++) {
            double x = (double)out->s[i].x, y = (double)out->s[i].y;
            double r = 2.0 * sqrt(x * x + y * y);
            if (idx_isco < 0 && r <= PROBE_R_ISCO)
                idx_isco = i;
            if (idx_photon < 0 && r <= PROBE_R_PHOTON)
                idx_photon = i;
        }
        if (fate == BH_GEO_PLUNGE && out->n > 0)
            idx_horizon = out->n - 1;
    }

    out->fate = fate;
    out->idx_isco = idx_isco;
    out->idx_photon = idx_photon;
    out->idx_horizon = idx_horizon;
    out->r_min_rs = r_min / 2.0;
}

int bh_probe_index(const BhProbePath *p, uint16_t pos)
{
    /* A path with one sample has one answer. */
    if (p->n <= 1)
        return 0;
    /* The position range is 0..511 (9 bits). The input is a uint16_t, so
     * values above 511 are clamped to the last sample; either way the
     * result is a valid index and the mapping is monotone over the
     * whole uint16_t range. */
    if (pos > BH_PROBE_POS_MAX)
        pos = BH_PROBE_POS_MAX;
    /* Exact integer ratio: pos * (n - 1) / 511, in 64 bits so large n
     * cannot overflow. pos 0 gives 0 and pos 511 gives n - 1 exactly. */
    return (int)(((uint64_t)pos * (uint64_t)(p->n - 1)) / 511u);
}
