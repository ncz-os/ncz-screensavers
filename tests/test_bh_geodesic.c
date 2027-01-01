/* SPDX-License-Identifier: Apache-2.0 */
/* Tests for the Schwarzschild timelike geodesic integrator.
 *
 * The integrator is deterministic: fixed step schedule, double precision,
 * no libm beyond sqrt. These tests compare it against known analytic
 * results: the circular orbits at the ISCO and at r = 10, the capture
 * threshold for E = 1, the periapsis advance of a bound orbit, and the
 * proper time and far clock of radial infall. The plunge tests also gate
 * the horizon: no step may cross r = 2, and every published sample stays
 * outside it with a finite, non-decreasing coordinate time. */
#include "bh_geodesic.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bh_check.h"

/* Schwarzschild units: G = c = M = 1, horizon r = 2, photon sphere r = 3,
 * ISCO r = 6. One rs is r = 2. */

#define PI 3.14159265358979323846264338327950288

/* A circular orbit at radius r has L = sqrt(r^2 / (r - 3)) and
 * E = (1 - 2/r) / sqrt(1 - 3/r). */
static double circular_L(double r)
{
    return sqrt(r * r / (r - 3.0));
}

static double circular_E(double r)
{
    return (1.0 - 2.0 / r) / sqrt(1.0 - 3.0 / r);
}

/* The fate of a state: RK4 until the integrator says the orbit ended or
 * the step budget is spent. */
static BhGeoFate run_to_end(double E, double L, BhGeoState *s, double r_start,
                            int max_steps)
{
    int i;
    for (i = 0; i < max_steps; i++) {
        BhGeoFate f = bh_geo_fate(s, r_start);
        if (f != BH_GEO_RUNNING)
            return f;
        bh_geo_step(E, L, s);
    }
    return BH_GEO_BOUND;
}

/* Start radius for launch tests: 60 rs. */
#define LAUNCH_R 120.0

/* Initial radial momentum of a particle with energy E launched inbound at
 * radius r, where (dr/dtau)^2 = E^2 - (1 - 2/r)(1 + L^2/r^2). */
static double inbound_pr(double E, double L, double r)
{
    double v = E * E - (1.0 - 2.0 / r) * (1.0 + L * L / (r * r));
    if (v < 0.0)
        v = 0.0;
    return -sqrt(v);
}

/* A particle on a circular orbit at r, integrated until it has swept
 * 2*pi*orbits radians or the step budget is spent. Returns the largest
 * |r - r0| seen. */
static double circular_radius_drift(double r0, double orbits, int max_steps)
{
    BhGeoState s;
    double E = circular_E(r0), L = circular_L(r0);
    double target = 2.0 * PI * orbits;
    double worst = 0.0;
    int i;
    s.tau = 0.0;
    s.t = 0.0;
    s.r = r0;
    s.phi = 0.0;
    s.pr = 0.0;
    for (i = 0; i < max_steps && s.phi < target; i++) {
        double d;
        BH_CHECK(bh_geo_fate(&s, 1e300) == BH_GEO_RUNNING);
        bh_geo_step(E, L, &s);
        d = fabs(s.r - r0);
        if (d > worst)
            worst = d;
    }
    BH_CHECK(s.phi >= target);
    return worst;
}

static void test_circular_isco(void)
{
    double drift = circular_radius_drift(6.0, 3.0, 100000);
    BH_CHECK(drift < 1e-3);
}

static void test_circular_r10(void)
{
    double drift = circular_radius_drift(10.0, 50.0, 200000);
    BH_CHECK(drift < 1e-6);
}

static void test_capture_threshold(void)
{
    double Lc = bh_geo_capture_L(1.0);
    double rc = bh_geo_capture_r(1.0);
    BhGeoState s;
    BhGeoFate f;

    /* For E = 1 the unstable circular orbit sits at r = 4 with L = 4. */
    BH_CHECK(fabs(Lc - 4.0) < 1e-9);
    BH_CHECK(fabs(rc - 4.0) < 1e-6);

    /* Just inside the critical angular momentum: the orbit plunges. */
    s.tau = 0.0;
    s.t = 0.0;
    s.r = LAUNCH_R;
    s.phi = 0.0;
    s.pr = inbound_pr(1.0, 4.0 * (1.0 - 1e-3), LAUNCH_R);
    f = run_to_end(1.0, 4.0 * (1.0 - 1e-3), &s, LAUNCH_R, 2000000);
    BH_CHECK(f == BH_GEO_PLUNGE);

    /* Just outside: the orbit turns round and escapes. */
    s.tau = 0.0;
    s.t = 0.0;
    s.r = LAUNCH_R;
    s.phi = 0.0;
    s.pr = inbound_pr(1.0, 4.0 * (1.0 + 1e-3), LAUNCH_R);
    f = run_to_end(1.0, 4.0 * (1.0 + 1e-3), &s, LAUNCH_R, 2000000);
    BH_CHECK(f == BH_GEO_ESCAPE);

    /* A very high energy drives the critical radius towards the photon
     * sphere, not below it: the root of 2 (r - 2)^2 / (r (r - 3)) = E^2
     * sits a little above 3 for E = 10. An energy at or below the ISCO
     * energy drives it to the r = 6 end of the range. */
    BH_CHECK(fabs(bh_geo_capture_r(sqrt(8.0 / 9.0)) - 6.0) < 1e-6);
    BH_CHECK(fabs(bh_geo_capture_r(0.5) - 6.0) < 1e-6);
    BH_CHECK(bh_geo_capture_r(10.0) > 3.0);
    BH_CHECK(bh_geo_capture_r(10.0) < 3.01);
    BH_CHECK(isfinite(bh_geo_capture_L(10.0)));
}

static void test_precession(void)
{
    /* Bound orbit with semi-latus rectum p = 200 and eccentricity e = 0.5:
     * r = p / (1 + e cos chi), so the periapsis is at chi = 0 and the
     * turning points are rp = p / (1 + e) and ra = p / (1 - e). One radial
     * period sweeps 2*pi plus the periapsis advance. The advance to second
     * order in 1/p is 6*pi/p + (3*pi/(2 p^2)) (18 + e^2) radians; the
     * leading term alone is 2.3 per cent off at p = 200. */
    const double p = 200.0, e = 0.5;
    double rp = p / (1.0 + e);
    double L = sqrt(p * p / (p - 3.0 - e * e));
    double E = sqrt((p - 2.0 - 2.0 * e) * (p - 2.0 + 2.0 * e)
                    / (p * (p - 3.0 - e * e)));
    double expected = 6.0 * PI / p
                      + (3.0 * PI / (2.0 * p * p)) * (18.0 + e * e);
    double last_phi = 0.0;
    double advance = 0.0;
    int peris = 0, i;
    BhGeoState s;

    s.tau = 0.0;
    s.t = 0.0;
    s.r = rp;
    s.phi = 0.0;
    s.pr = 0.0;

    for (i = 0; i < 4000000 && peris < 4; i++) {
        double before = s.pr, before_phi = s.phi;
        BH_CHECK(bh_geo_fate(&s, 1e300) == BH_GEO_RUNNING);
        bh_geo_step(E, L, &s);
        if (before < 0.0 && s.pr >= 0.0) {
            /* At periapsis; interpolate the crossing to kill the step
             * quantization, then measure the azimuth since the last one. */
            double f = -before / (s.pr - before);
            double phi_c = before_phi + f * (s.phi - before_phi);
            if (peris > 0)
                advance = (phi_c - last_phi) - 2.0 * PI;
            last_phi = phi_c;
            peris++;
        }
        if (peris == 0 && before <= 0.0 && s.pr > 0.0)
            last_phi = s.phi, peris = 1;
    }
    BH_CHECK(peris >= 3);
    BH_CHECK(fabs(advance - expected) < expected * 0.01);
}

static void test_plunge_clocks(void)
{
    /* Radial infall (L = 0) from rest at r0 = 20, energy E = sqrt(1 - 2/r0).
     * Proper time follows the cycloid tau(r) = sqrt(r0^3/8) (eta + sin eta)
     * with r = r0/2 (1 + cos eta). */
    const double r0 = 20.0;
    double E_rest = sqrt(1.0 - 2.0 / r0);
    BhGeoState s;
    BhGeoFate f;
    double eta, tau_expect;

    s.tau = 0.0;
    s.t = 0.0;
    s.r = r0;
    s.phi = 0.0;
    s.pr = 0.0;

    f = run_to_end(E_rest, 0.0, &s, r0, 1000000);
    BH_CHECK(f == BH_GEO_PLUNGE);

    eta = acos(2.0 * s.r / r0 - 1.0);
    tau_expect = sqrt(r0 * r0 * r0 / 8.0) * (eta + sin(eta));
    BH_CHECK(fabs(s.tau - tau_expect) < 1e-6 * tau_expect);

    /* The far clock runs ahead of the proper time and accelerates as the
     * particle nears the horizon: dt/dtau = E / (1 - 2/r) > 1, and the
     * ratio at the end is well above 1. */
    BH_CHECK(s.t > s.tau);
    BH_CHECK(s.t / s.tau > 1.2);
}

/* Analytic coordinate time for radial infall with E = 1, L = 0 (fall from
 * rest at infinity): dt/dr = -r^1.5 / (sqrt(2) (r - 2)), so
 *   t(r) = G(r0) - G(r),
 *   G(r) = (4/3) u^3 + 4 u + 2 ln((u - 1)/(u + 1)),  u = sqrt(r/2).
 * G diverges logarithmically at r = 2: coordinate time is only defined
 * outside the horizon. */
static double radial_infall_G(double r)
{
    double u = sqrt(r / 2.0);
    return (4.0 / 3.0) * u * u * u + 4.0 * u
           + 2.0 * log((u - 1.0) / (u + 1.0));
}

/* Analytic proper time for the same fall: dr/dtau = -sqrt(2/r), so
 * tau(r) = (2/3) (r0^1.5 - r^1.5) / sqrt(2). */
static double radial_infall_tau(double r0, double r)
{
    return (2.0 / 3.0) * (r0 * sqrt(r0) - r * sqrt(r)) / sqrt(2.0);
}

/* Radial infall from just outside the cutoff: r0 = 2.01, E = 1, L = 0,
 * inward momentum -sqrt(2/r). Samples are recorded the way the planner
 * records them (the state, then the fate check). Every recorded sample
 * must stay outside the horizon with a finite, non-decreasing coordinate
 * time: a step that crosses r = 2 would flip the sign of dt/dtau in an
 * RK4 stage and publish a time that jumps or runs backwards. */
static void test_radial_infall_horizon_samples(void)
{
    const double r0 = 2.01;
    BhGeoState s;
    BhGeoFate f = BH_GEO_RUNNING;
    double last_t = 0.0, last_tau = 0.0;
    int i, n = 0;

    s.tau = 0.0;
    s.t = 0.0;
    s.r = r0;
    s.phi = 0.0;
    s.pr = -sqrt(2.0 / r0);
    for (i = 0; i < 1000; i++) {
        BH_CHECK(isfinite(s.t) && isfinite(s.tau) && isfinite(s.r));
        BH_CHECK(s.r > 2.0);
        BH_CHECK(s.t >= last_t);
        BH_CHECK(s.tau >= last_tau);
        last_t = s.t;
        last_tau = s.tau;
        n++;
        f = bh_geo_fate(&s, r0);
        if (f != BH_GEO_RUNNING)
            break;
        bh_geo_step(1.0, 0.0, &s);
    }
    BH_CHECK(f == BH_GEO_PLUNGE);
    BH_CHECK(n >= 2);
    /* The plunge stops on the exterior cutoff, not inside it. */
    BH_CHECK(s.r > 2.0 && s.r <= 2.001);
    BH_CHECK(s.t > 0.0);
}

/* A plunge from r0 = 20 with E = 1, L = 0 compared against the analytic
 * radial-infall t(r) at fixed exterior radii. Tolerance: 1e-3 relative on
 * t (the worst measured error is below 5e-4, dominated by linear
 * interpolation across one step) and 1e-4 relative on tau. The comparison
 * stops at r = 2.2: inside that, the fixed step schedule no longer
 * resolves the logarithmic divergence of t, so the endpoint is gated by
 * the exterior/monotonicity checks instead. Every recorded sample must
 * stay outside the horizon with a finite, non-decreasing t. */
static void test_plunge_analytic_t(void)
{
    const double r0 = 20.0;
    static const double targets[] = {10.0, 6.0, 4.0, 3.0, 2.5, 2.2};
    const int nt = (int)(sizeof(targets) / sizeof(targets[0]));
    BhGeoState s;
    BhGeoFate f = BH_GEO_RUNNING;
    double prev_r, prev_t, prev_tau, last_t = 0.0;
    int ti = 0, i;

    s.tau = 0.0;
    s.t = 0.0;
    s.r = r0;
    s.phi = 0.0;
    s.pr = -sqrt(2.0 / r0);
    prev_r = s.r;
    prev_t = s.t;
    prev_tau = s.tau;
    for (i = 0; i < 200000; i++) {
        f = bh_geo_fate(&s, r0);
        if (f != BH_GEO_RUNNING)
            break;
        bh_geo_step(1.0, 0.0, &s);
        BH_CHECK(isfinite(s.t) && isfinite(s.tau) && isfinite(s.r));
        BH_CHECK(s.r > 2.0);
        BH_CHECK(s.t >= last_t);
        last_t = s.t;
        while (ti < nt && s.r <= targets[ti]) {
            double rt = targets[ti];
            double frac = (prev_r - rt) / (prev_r - s.r);
            double t_num = prev_t + frac * (s.t - prev_t);
            double tau_num = prev_tau + frac * (s.tau - prev_tau);
            double t_an = radial_infall_G(r0) - radial_infall_G(rt);
            double tau_an = radial_infall_tau(r0, rt);
            BH_CHECK(fabs(t_num - t_an) <= 1e-3 * t_an);
            BH_CHECK(fabs(tau_num - tau_an) <= 1e-4 * tau_an);
            ti++;
        }
        prev_r = s.r;
        prev_t = s.t;
        prev_tau = s.tau;
    }
    BH_CHECK(f == BH_GEO_PLUNGE);
    BH_CHECK(ti == nt);
    BH_CHECK(s.r > 2.0 && s.r <= 2.001);
    /* Proper time stays valid all the way to the cutoff. */
    BH_CHECK(fabs(s.tau - radial_infall_tau(r0, s.r)) <= 1e-4 * s.tau);
}

static void test_step_size(void)
{
    /* The step schedule is fixed and clamped, and it is the same on every
     * target: h = 0.02 r^1.5 over [1e-4, 2.0], r^1.5 as r*sqrt(r). */
    BH_CHECK(bh_geo_step_size(10.0) == 0.02 * 10.0 * sqrt(10.0));
    BH_CHECK(bh_geo_step_size(100.0) == 2.0);
    BH_CHECK(bh_geo_step_size(0.01) == 1e-4);
    BH_CHECK(bh_geo_step_size(0.0) == 1e-4);
}

/* ---------------------------------------------------------------------- */
/* Probe launch to sampled path (plan Task 4).                             */
/* ---------------------------------------------------------------------- */

/* Relaunch-parameter corners in code steps: aim {0,63}, pass {0,127},
 * speed {0,63}. */
static void make_launch(BhProbeLaunch *l, uint8_t aim, uint8_t pass,
                        uint8_t speed)
{
    BhMoment m;
    memset(&m, 0, sizeof(m));
    m.mode = BH_MOMENT_PROBE;
    m.aim = aim;
    m.pass = pass;
    m.speed = speed;
    *l = bh_probe_from_moment(&m);
}

/* Every sample must be finite and the path must be sized sanely. */
static void check_path_sane(const BhProbePath *p)
{
    int i;
    BH_CHECK(p->n > 0);
    BH_CHECK(p->n <= BH_PROBE_MAX_SAMPLES);
    for (i = 0; i < p->n; i++) {
        const BhProbeSample *q = &p->s[i];
        BH_CHECK(isfinite(q->x));
        BH_CHECK(isfinite(q->y));
        BH_CHECK(isfinite(q->tau));
        BH_CHECK(isfinite(q->t));
    }
}

/* A planned plunging path publishes only exterior samples: every sample
 * sits outside r = 2 with a finite, non-decreasing coordinate time, the
 * path ends on the exterior cutoff, and the horizon marker is that
 * terminal sample. */
static void test_plunge_path_exterior(void)
{
    BhProbeLaunch l;
    BhProbePath p;
    double last_t = 0.0, last_tau = 0.0;
    int i;

    make_launch(&l, 0, 0, 0);
    l.pass_rs = 1.0;
    l.v_inf = 0.3;
    bh_probe_plan(&l, &p);
    check_path_sane(&p);
    BH_CHECK(p.fate == BH_GEO_PLUNGE);
    BH_CHECK(p.n >= 2);
    for (i = 0; i < p.n; i++) {
        double x = (double)p.s[i].x, y = (double)p.s[i].y;
        double r = 2.0 * sqrt(x * x + y * y);
        BH_CHECK(r > 2.0);
        BH_CHECK((double)p.s[i].t >= last_t);
        BH_CHECK((double)p.s[i].tau >= last_tau);
        last_t = (double)p.s[i].t;
        last_tau = (double)p.s[i].tau;
    }
    /* The path ends on the exterior cutoff and the horizon marker points
     * at that terminal sample. */
    BH_CHECK(p.idx_horizon == p.n - 1);
    BH_CHECK(p.r_min_rs >= 1.0 && p.r_min_rs <= 1.001);
    {
        double x = (double)p.s[p.n - 1].x, y = (double)p.s[p.n - 1].y;
        double rend = 2.0 * sqrt(x * x + y * y);
        BH_CHECK(rend > 2.0 && rend <= 2.002);
    }
}

static void test_fates(void)
{
    BhProbeLaunch l;
    BhProbePath p;

    /* A pass at 1.0 rs with v = 0.3 plunges and never leaves the horizon
     * behind: the horizon marker is set. */
    make_launch(&l, 0, 0, 0);
    BH_CHECK(fabs(l.pass_rs - 1.0) < 1e-12);
    l.v_inf = 0.3; /* explicit mid speed so the fate is unambiguous */
    bh_probe_plan(&l, &p);
    check_path_sane(&p);
    BH_CHECK(p.fate == BH_GEO_PLUNGE);
    BH_CHECK(p.idx_horizon >= 0);

    /* A pass at 20 rs with v = 0.3 escapes and its closest approach is
     * the requested 20 rs (to within 1 per cent). */
    make_launch(&l, 0, 127, 0);
    l.pass_rs = 20.0;
    l.v_inf = 0.3;
    bh_probe_plan(&l, &p);
    check_path_sane(&p);
    BH_CHECK(p.fate == BH_GEO_ESCAPE);
    BH_CHECK(fabs(p.r_min_rs - 20.0) < 0.2);
}

static void test_markers_ordered(void)
{
    BhProbeLaunch l;
    BhProbePath p;

    /* A plunging launch passes the ISCO, then the photon sphere, then the
     * horizon, in that order. */
    make_launch(&l, 0, 0, 0);
    l.pass_rs = 1.0;
    l.v_inf = 0.3;
    bh_probe_plan(&l, &p);
    check_path_sane(&p);
    BH_CHECK(p.fate == BH_GEO_PLUNGE);
    BH_CHECK(p.idx_isco >= 0);
    BH_CHECK(p.idx_photon >= 0);
    BH_CHECK(p.idx_horizon >= 0);
    BH_CHECK(p.idx_isco <= p.idx_photon);
    BH_CHECK(p.idx_photon <= p.idx_horizon);

    /* An escaping launch never reaches the horizon, so its horizon marker
     * stays unset and its ISCO/photon markers are either unset or in order
     * before the periapsis. */
    make_launch(&l, 0, 127, 0);
    l.pass_rs = 20.0;
    l.v_inf = 0.3;
    bh_probe_plan(&l, &p);
    check_path_sane(&p);
    BH_CHECK(p.fate == BH_GEO_ESCAPE);
    BH_CHECK(p.idx_horizon == -1);
    BH_CHECK(p.idx_photon == -1);
    BH_CHECK(p.idx_isco == -1);
}

static void test_dial_extremes(void)
{
    static const uint8_t aims[2] = {0, 63};
    static const uint8_t passes[2] = {0, 127};
    static const uint8_t speeds[2] = {0, 63};
    int i, j, k;

    for (i = 0; i < 2; i++) {
        for (j = 0; j < 2; j++) {
            for (k = 0; k < 2; k++) {
                BhProbeLaunch l;
                BhProbePath p;
                make_launch(&l, aims[i], passes[j], speeds[k]);
                bh_probe_plan(&l, &p);
                check_path_sane(&p);
                BH_CHECK(p.fate != BH_GEO_RUNNING);
                BH_CHECK(p.fate == BH_GEO_PLUNGE ||
                         p.fate == BH_GEO_ESCAPE ||
                         p.fate == BH_GEO_BOUND);
                BH_CHECK(p.r_min_rs > 0.0);
                BH_CHECK(p.n >= 2);
            }
        }
    }
}

static void test_probe_moment_roundtrip(void)
{
    /* A probe moment survives the take-home code round trip and then
     * plans the identical path: same bytes, same index for every position
     * step. */
    BhPlace place;
    BhMoment m, back;
    BhProbeLaunch a, b;
    BhProbePath pa, pb;
    char text[64];
    int w, pos;

    memset(&place, 0, sizeof(place));
    place.seed = 0x123456 & 0xffffff;
    place.scene = 2;
    place.palette = 5;
    place.spin_step = 3;
    place.labels = 1;

    memset(&m, 0, sizeof(m));
    m.mode = BH_MOMENT_PROBE;
    m.aim = 17;
    m.pass = 64;
    m.speed = 31;
    m.pos = 300;

    w = bh_code_encode(&place, &m, text, sizeof(text));
    BH_CHECK(w > 0);
    memset(&back, 0, sizeof(back));
    BH_CHECK(bh_code_decode(text, &place, &back) == BH_CODE_OK);
    BH_CHECK(back.mode == BH_MOMENT_PROBE);
    BH_CHECK(back.aim == 17);
    BH_CHECK(back.pass == 64);
    BH_CHECK(back.speed == 31);
    BH_CHECK(back.pos == 300);

    a = bh_probe_from_moment(&m);
    b = bh_probe_from_moment(&back);
    bh_probe_plan(&a, &pa);
    bh_probe_plan(&b, &pb);
    BH_CHECK(pa.n == pb.n);
    BH_CHECK(pa.fate == pb.fate);
    BH_CHECK(memcmp(pa.s, pb.s, (size_t)pa.n * sizeof(BhProbeSample)) == 0);
    for (pos = 0; pos < 512; pos++)
        BH_CHECK(bh_probe_index(&pa, (uint16_t)pos) ==
                 bh_probe_index(&pb, (uint16_t)pos));
    /* Position 0 and 511 map to the ends of the path. */
    BH_CHECK(bh_probe_index(&pa, 0) == 0);
    BH_CHECK(bh_probe_index(&pa, 511) == pa.n - 1);
}

static void test_aim_rotates(void)
{
    BhProbeLaunch l0, l90;
    BhProbePath p0, p90;
    int i, n;

    make_launch(&l0, 0, 64, 31);
    make_launch(&l90, 16, 64, 31); /* aim step 16 of 64 = 90 degrees */
    BH_CHECK(fabs(l90.aim_deg - 90.0) < 1e-9);
    bh_probe_plan(&l0, &p0);
    bh_probe_plan(&l90, &p90);
    check_path_sane(&p0);
    check_path_sane(&p90);
    BH_CHECK(p0.n == p90.n);
    n = p0.n;
    for (i = 0; i < n; i++) {
        double r0 = sqrt((double)p0.s[i].x * p0.s[i].x +
                         (double)p0.s[i].y * p0.s[i].y);
        double r90 = sqrt((double)p90.s[i].x * p90.s[i].x +
                          (double)p90.s[i].y * p90.s[i].y);
        double a0 = atan2(p0.s[i].y, p0.s[i].x);
        double a90 = atan2(p90.s[i].y, p90.s[i].x);
        double d = a90 - a0;
        BH_CHECK(fabs(r0 - r90) < 1e-5);
        while (d > PI)
            d -= 2.0 * PI;
        while (d < -PI)
            d += 2.0 * PI;
        BH_CHECK(fabs(d - 0.5 * PI) < 1e-5);
    }
}

static void test_from_moment_scales(void)
{
    BhMoment m;
    BhProbeLaunch l;

    /* pass step -> 1.0 + step * 39/127 */
    memset(&m, 0, sizeof(m));
    m.mode = BH_MOMENT_PROBE;
    m.pass = 0;
    m.speed = 0;
    m.aim = 0;
    l = bh_probe_from_moment(&m);
    BH_CHECK(l.pass_rs == 1.0);
    BH_CHECK(fabs(l.v_inf - 0.01) < 1e-12);
    BH_CHECK(l.aim_deg == 0.0);

    m.pass = 127;
    m.speed = 63;
    m.aim = 63;
    l = bh_probe_from_moment(&m);
    BH_CHECK(fabs(l.pass_rs - 40.0) < 1e-9);
    BH_CHECK(fabs(l.v_inf - 0.9) < 1e-9);
    BH_CHECK(fabs(l.aim_deg - 63.0 * 360.0 / 64.0) < 1e-9);
}

/* The record is capped at BH_PROBE_MAX_SAMPLES: a long pass stays inside
 * the cap, the samples run monotonically in tau, and the path always ends
 * at the fate the integrator reached. */
/* A plunge takes the last few steps to the horizon; the step controller
 * shortens the last one to land on the exterior cutoff. The step must
 * still return a finite state (no division by zero in dt/dtau). */
static void test_horizon_finite(void)
{
    double L = 3.0;
    BhGeoState s;
    int i;

    s.tau = 0.0;
    s.t = 0.0;
    s.r = 12.0;
    s.phi = 0.0;
    s.pr = inbound_pr(1.0, L, 12.0);
    for (i = 0; i < 200; i++) {
        bh_geo_step(1.0, L, &s);
        BH_CHECK(isfinite(s.r) && isfinite(s.pr) && isfinite(s.phi) &&
                 isfinite(s.t) && isfinite(s.tau));
        if (s.r <= 2.001)
            break;
    }
    BH_CHECK(s.r <= 2.5);
}

static void test_path_cap(void)
{
    BhProbeLaunch l;
    BhProbePath p;
    BhMoment m;
    int i;

    /* A slow, wide pass spends many steps near the periapsis. */
    make_launch(&l, 17, 127, 0);
    l.pass_rs = 30.0;
    l.v_inf = 0.02;
    bh_probe_plan(&l, &p);
    check_path_sane(&p);
    BH_CHECK(p.fate != BH_GEO_RUNNING);
    for (i = 0; i < p.n; i++) {
        if (i > 0) {
            BH_CHECK((double)p.s[i].tau >= (double)p.s[i - 1].tau);
        }
    }
    {
        double x = (double)p.s[p.n - 1].x;
        double y = (double)p.s[p.n - 1].y;
        double rend = 2.0 * sqrt(x * x + y * y);
        if (p.fate == BH_GEO_PLUNGE) {
            /* The path ends at the horizon it fell through. */
            BH_CHECK(rend <= 4.0 + 1e-6);
        } else if (p.fate == BH_GEO_ESCAPE) {
            /* The path ends back out at the launch radius. */
            BH_CHECK(rend >= 120.0 - 1e-3);
        }
    }

    /* Every quantized moment plans a path with n in [2, cap]. */
    for (i = 0; i < 8; i++) {
        memset(&m, 0, sizeof(m));
        m.mode = BH_MOMENT_PROBE;
        m.aim = (uint8_t)(i * 8);
        m.pass = (uint8_t)(i * 18);
        m.speed = (uint8_t)(i * 9);
        l = bh_probe_from_moment(&m);
        bh_probe_plan(&l, &p);
        BH_CHECK(p.n >= 2 && p.n <= BH_PROBE_MAX_SAMPLES);
    }
}

/* bh_probe_index maps the 9 bit range onto the path without overflow and
 * lands on the ends for pos 0 and 511. */
static void test_probe_index_bounds(void)
{
    BhProbePath p;
    int i;

    memset(&p, 0, sizeof(p));
    p.n = 4096;
    BH_CHECK(bh_probe_index(&p, 0) == 0);
    BH_CHECK(bh_probe_index(&p, 511) == 4095);
    for (i = 0; i < 512; i++) {
        int idx = bh_probe_index(&p, (uint16_t)i);
        BH_CHECK(idx >= 0 && idx < p.n);
    }
    BH_CHECK(bh_probe_index(&p, 1) == 8);

    /* Positions above the 9 bit range clamp to the last sample. */
    for (i = 512; i < 65536; i += 1021) {
        BH_CHECK(bh_probe_index(&p, (uint16_t)i) == 4095);
    }
    BH_CHECK(bh_probe_index(&p, 512) == 4095);
    BH_CHECK(bh_probe_index(&p, 65535) == 4095);

    /* A two sample path maps every position onto one of the two ends. */
    p.n = 2;
    BH_CHECK(bh_probe_index(&p, 0) == 0);
    BH_CHECK(bh_probe_index(&p, 511) == 1);
    for (i = 0; i < 512; i++) {
        int idx = bh_probe_index(&p, (uint16_t)i);
        BH_CHECK(idx == 0 || idx == 1);
    }

    /* An empty or single sample path has no index but 0. */
    p.n = 1;
    BH_CHECK(bh_probe_index(&p, 300) == 0);
    p.n = 0;
    BH_CHECK(bh_probe_index(&p, 300) == 0);
}

/* A bounded heap record must stay monotone through resampling and
 * interpolation. */
static void test_full_record_stays_monotone(void)
{
    BhProbeLaunch l;
    BhProbePath *p;
    int i;

    p = malloc(sizeof(*p));
    BH_CHECK(p != NULL);
    make_launch(&l, 17, 127, 0);
    l.pass_rs = 30.0;
    l.v_inf = 0.02;
    bh_probe_plan(&l, p);
    check_path_sane(p);
    BH_CHECK(p->n <= BH_PROBE_MAX_SAMPLES);
    for (i = 1; i < p->n; i++)
        BH_CHECK((double)p->s[i].tau >= (double)p->s[i - 1].tau);
    free(p);
}

int main(void)
{
    test_step_size();
    test_circular_isco();
    test_circular_r10();
    test_capture_threshold();
    test_precession();
    test_plunge_clocks();
    test_radial_infall_horizon_samples();
    test_plunge_analytic_t();
    test_plunge_path_exterior();
    test_from_moment_scales();
    test_fates();
    test_markers_ordered();
    test_dial_extremes();
    test_probe_moment_roundtrip();
    test_aim_rotates();
    test_horizon_finite();
    test_path_cap();
    test_probe_index_bounds();
    test_full_record_stays_monotone();
    printf("ok - bh geodesic\n");
    return 0;
}
