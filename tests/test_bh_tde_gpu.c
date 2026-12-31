/* SPDX-License-Identifier: Apache-2.0 */
/* test_bh_tde_gpu.c - the tidal-disruption particle model, headless.
 *
 * This is the physics gate for design step A4.1 (docs/BLACKHOLE-VOXEL-DESIGN.md):
 * the Lane-Emden body, the Paczynski-Wiita precession, the bound/unbound split
 * against beta, the surviving core, the fallback-rate index and the telemetry.
 * The GL test (test_bh_tde_gpu_gl.c) then holds the vertex shader to this CPU
 * reference; nothing here needs a GPU.
 */
#include "bh_tde_gpu.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%d: %s\n", __LINE__, #x); exit(1); } } while (0)
#define CHECK_NEAR(a, b, tol) do { \
    double _a = (a), _b = (b); \
    if (!(fabs(_a - _b) <= (tol))) { \
        fprintf(stderr, "%d: %s = %.9g, %s = %.9g (tol %g)\n", __LINE__, #a, _a, #b, _b, (double)(tol)); \
        exit(1); \
    } } while (0)

static const double pi = 3.14159265358979323846;

/* Run a state forward to a target time with the model's own clock (the
 * prototype's adaptive step), scaled by safety < 1 for a finer step. */
static void run_adaptive(BtgState *s, double t_end, double safety)
{
    while (s->t < t_end) {
        double dt = btg_adaptive_dt(s) * safety;
        if (s->t + dt > t_end) dt = t_end - s->t;
        btg_step(s, dt, 1);
    }
}

static void test_polytrope(void)
{
    BtgState s;
    memset(&s, 0, sizeof s);

    /* n = 0: theta = 1 - xi^2/6, surface at sqrt(6). */
    CHECK(btg_lane_emden(&s, 0.0) == 0);
    CHECK_NEAR(s.xi1, sqrt(6.0), 1e-6);
    /* n = 1: the analytic solution sin(xi)/xi, surface at pi. */
    CHECK(btg_lane_emden(&s, 1.0) == 0);
    CHECK_NEAR(s.xi1, pi, 1e-5);
    /* n = 3 (Chandrasekhar): xi1 = 6.89685. */
    CHECK(btg_lane_emden(&s, 3.0) == 0);
    CHECK_NEAR(s.xi1 / 6.89685, 1.0, 2e-3);
    /* n = 1.5: xi1 = 3.65375. */
    CHECK(btg_lane_emden(&s, 1.5) == 0);
    CHECK_NEAR(s.xi1 / 3.65375, 1.0, 2e-3);

    /* The mass profile: monotone, starts near zero, ends at exactly 1. */
    CHECK(s.lane_n > 100);
    CHECK(s.lane_f[0] >= 0.0);
    for (int i = 1; i < s.lane_n; i++) CHECK(s.lane_f[i] >= s.lane_f[i - 1]);
    CHECK_NEAR(s.lane_f[s.lane_n - 1], 1.0, 1e-12);
    CHECK(s.lane_rho[0] > s.lane_rho[s.lane_n - 1]);
}

static void test_bodies(void)
{
    CHECK(BTG_BODIES == 10);
    int shapes[3] = {0, 0, 0};
    for (int i = 0; i < BTG_BODIES; i++) {
        const BtgBody *b = &btg_bodies[i];
        CHECK(b->name && b->name[0]);
        CHECK(b->q > 0.0);
        CHECK(b->n >= 0.0 && b->n <= 3.0);
        CHECK(b->beta > 0.5 && b->beta < 2.0);
        CHECK(b->rs > 0.0 && b->rs < 1.0);
        CHECK(b->fcore >= 0.0 && b->fcore < 1.0);
        CHECK(b->gain > 0.0);
        CHECK(b->shape >= 0 && b->shape <= 2);
        shapes[b->shape]++;
        /* R = q^(1/3) in tidal radii, the prototype's convention. */
        BtgState s;
        CHECK(btg_init(&s, i, b->beta, 64, 1u, BTG_PW) == 0);
        CHECK_NEAR(s.r_star, cbrt(b->q), 1e-5);
        CHECK_NEAR(s.rs, b->rs, 1e-12);
        CHECK(s.lane_n > 100 && s.lane_f[s.lane_n - 1] == 1.0);
        btg_free(&s);
    }
    /* Every shape mode the prototype documents is reachable. */
    CHECK(shapes[BTG_SHAPE_SMOOTH] > 0);
    CHECK(shapes[BTG_SHAPE_POTATO] > 0);
    CHECK(shapes[BTG_SHAPE_ROCK] > 0);

    /* Bad arguments are refused, not clamped. */
    BtgState s;
    CHECK(btg_init(&s, -1, 1.0, 64, 1u, BTG_PW) == -1);
    CHECK(btg_init(&s, BTG_BODIES, 1.0, 64, 1u, BTG_PW) == -1);
    CHECK(btg_init(&s, 1, 0.0, 64, 1u, BTG_PW) == -1);
    CHECK(btg_init(&s, 1, 1.0, 0, 1u, BTG_PW) == -1);
    CHECK(btg_init(&s, 1, 1.0, BTG_MAXN + 1, 1u, BTG_PW) == -1);
    CHECK(btg_init(&s, 1, 1.0, 64, 1u, 9) == -1);
}

static void test_acceleration(void)
{
    BtgState s;
    CHECK(btg_init(&s, 1, 1.4, 64, 7u, BTG_PW) == 0);
    double x[3] = {10.0, 0.0, 0.0}, a[3];

    /* Paczynski-Wiita: |a| = 1/(r - rs)^2, radial. */
    btg_accel(&s, x, NULL, 0.0, a);
    double r = 10.0, d = r - s.rs;
    CHECK_NEAR(a[0], -1.0 / (d * d), 1e-9);
    CHECK_NEAR(a[1], 0.0, 1e-12);
    CHECK_NEAR(a[2], 0.0, 1e-12);

    /* Newtonian: exactly -1/r^2, weaker than PW at the same radius. */
    s.potential = BTG_NEWTON;
    btg_accel(&s, x, NULL, 0.0, a);
    CHECK_NEAR(a[0], -0.01, 1e-12);
    double a_newton = a[0];
    s.potential = BTG_PW;
    btg_accel(&s, x, NULL, 0.0, a);
    CHECK(a[0] < a_newton);

    /* Self-gravity: off beyond 10 body radii, inward inside. */
    double core[3] = {0.0, 0.0, 0.0};
    double far[3] = {11.0 * s.r_star, 0.0, 0.0};
    double a_no[3], a_yes[3];
    btg_accel(&s, far, core, s.m_star, a_yes);
    btg_accel(&s, far, NULL, 0.0, a_no);
    CHECK_NEAR(a_yes[0], a_no[0], 1e-12);
    double near[3] = {0.5 * s.r_star, 0.0, 0.0};
    btg_accel(&s, near, core, s.m_star, a_yes);
    btg_accel(&s, near, NULL, 0.0, a_no);
    CHECK(a_yes[0] < a_no[0]);  /* the body pulls it back toward the center */
    btg_free(&s);
}

/* One point on a bound orbit around the hole, stepped with the same
 * kick-drift-kick the state uses. The pericenter is found from the sign change
 * of the radial velocity and interpolated in time, so the sampled angle is not
 * biased by the step phase (with a direct sample-at-the-minimum the Newtonian
 * control drifts by 5e-4 rad per orbit, which is the size of the effect). */
static double precession_per_orbit(BtgState *s, int potential, double p, double e,
                                   double *period_out)
{
    s->potential = potential;
    double rp = p / (1.0 + e);
    double x = rp, y = 0.0;
    double vx = 0.0, vy = (1.0 + e) * sqrt(1.0 / p);  /* v_p at pericenter, GM = 1 */
    double a_orbit = p / (1.0 - e * e);
    double period = 2.0 * pi * a_orbit * sqrt(a_orbit);
    double dt = period / 4000.0;
    double prev_vr = 0.0, prev_ang = 0.0, prev_peri = 0.0, total = 0.0;
    int found = 0;
    for (double t = 0.0; t < 7.0 * period; t += dt) {
        double acc[3], pos[3] = {x, y, 0.0};
        btg_accel(s, pos, NULL, 0.0, acc);
        vx += 0.5 * dt * acc[0];
        vy += 0.5 * dt * acc[1];
        x += dt * vx;
        y += dt * vy;
        pos[0] = x;
        pos[1] = y;
        btg_accel(s, pos, NULL, 0.0, acc);
        vx += 0.5 * dt * acc[0];
        vy += 0.5 * dt * acc[1];
        double r = hypot(x, y);
        double vr = (x * vx + y * vy) / r;
        double ang = atan2(y, x);
        if (prev_vr < 0.0 && vr >= 0.0) {
            double sh = vr - prev_vr;
            sh = fabs(sh) > 1e-15 ? -prev_vr / sh : 0.0;
            if (sh < 0.0) sh = 0.0;
            if (sh > 1.0) sh = 1.0;
            double d0 = ang - prev_ang;
            while (d0 < -pi) d0 += 2.0 * pi;
            while (d0 > pi) d0 -= 2.0 * pi;
            double peri = prev_ang + sh * d0;
            if (found > 0) {
                double d = peri - prev_peri;
                while (d < -pi) d += 2.0 * pi;
                while (d > pi) d -= 2.0 * pi;
                total += d;
            }
            prev_peri = peri;
            found++;
        }
        prev_vr = vr;
        prev_ang = ang;
    }
    *period_out = period;
    CHECK(found >= 4);
    return total / (found - 1);
}

static void test_precession(void)
{
    BtgState s;
    CHECK(btg_init(&s, 1, 1.4, 64, 11u, BTG_PW) == 0);
    double period = 0.0;
    double p100 = precession_per_orbit(&s, BTG_PW, 100.0, 0.5, &period);
    double p50 = precession_per_orbit(&s, BTG_PW, 50.0, 0.5, &period);
    double p200 = precession_per_orbit(&s, BTG_PW, 200.0, 0.5, &period);
    double newton = precession_per_orbit(&s, BTG_NEWTON, 100.0, 0.5, &period);

    /* A Newtonian hole does not precess: only the integrator's error is left. */
    CHECK(fabs(newton) < 2e-4);

    /* Paczynski-Wiita advances the pericenter as 2*pi*rs/p per orbit. With
     * rs = 2GM/c^2 the Schwarzschild first-order value would be 3*pi*rs/p, so
     * PW carries two thirds of the relativistic advance; that is the model's
     * known honesty limit and the accuracy label says so. */
    double pw_expected = 2.0 * pi * s.rs / 100.0;
    CHECK(p100 > 0.0);
    CHECK_NEAR(p100 / pw_expected, 1.0, 0.05);
    CHECK_NEAR(p100 / (3.0 * pi * s.rs / 100.0), 2.0 / 3.0, 0.05);

    /* The advance scales as 1/p (to first order), which is the geometric
     * signature of the effect, not a numerical artifact. */
    CHECK_NEAR(p50 / p100, 2.0, 0.05);
    CHECK_NEAR(p100 / p200, 2.0, 0.05);
    btg_free(&s);
}

/* Integrate one body and return the unbound fraction. */
static double unbound_after(int preset, double beta, int n, double t_end)
{
    BtgState s;
    CHECK(btg_init(&s, preset, beta, n, 21u, BTG_PW) == 0);
    run_adaptive(&s, t_end, 0.5);
    btg_classify(&s);
    double u = s.unbound_mass;
    btg_free(&s);
    return u;
}

static void test_partial_disruption(void)
{
    /* A grazing pass (beta well below onset) keeps almost everything; a deep
     * pass unbinds a large fraction; the split grows with beta. */
    const double t_end = 12.0;
    double gentle = unbound_after(1, 0.4, 4096, t_end);
    double grazing = unbound_after(1, 0.7, 4096, t_end);
    double mid = unbound_after(1, 1.0, 4096, t_end);
    double deep = unbound_after(1, 1.4, 4096, t_end);
    double punting = unbound_after(1, 2.5, 4096, t_end);
    /* Below the tidal radius a grazing pass barely strips anything; the split
     * climbs through beta = 1 and most of the body escapes by beta = 2.5. The
     * tolerance between neighbours is the sampling jitter of 4096 particles,
     * not a physics fudge: the sequence is deterministic for a given seed. */
    CHECK(gentle < 0.15);
    CHECK(grazing < 0.18);
    CHECK(mid < 0.20);
    CHECK(grazing + 0.02 > gentle);
    CHECK(deep > grazing);
    CHECK(punting > deep);
    CHECK(deep > 0.18);
    CHECK(punting > 0.55);
    CHECK(punting > 2.0 * deep);
    CHECK(punting <= 1.0);

    /* Core survival: the red giant keeps a bound core through a deep pass. */
    BtgState s;
    CHECK(btg_init(&s, 3, 2.0, 2048, 21u, BTG_PW) == 0);
    run_adaptive(&s, t_end, 0.5);
    btg_classify(&s);
    CHECK(s.core_mass > 0.01);
    double cx = 0, cy = 0, cz = 0;
    int nc = 0;
    for (int i = 0; i < s.ncore; i++) {
        if (!s.alive[s.core[i]]) continue;
        cx += s.pos[3 * s.core[i]];
        cy += s.pos[3 * s.core[i] + 1];
        cz += s.pos[3 * s.core[i] + 2];
        nc++;
    }
    CHECK(nc > s.ncore / 2);
    cx /= nc;
    cy /= nc;
    cz /= nc;
    double pos[3] = {cx, cy, cz};
    double acc[3];
    (void)acc;
    double r = sqrt(cx * cx + cy * cy + cz * cz);
    double vx = 0, vy = 0, vz = 0;
    for (int i = 0; i < s.ncore; i++) {
        if (!s.alive[s.core[i]]) continue;
        vx += s.vel[3 * s.core[i]];
        vy += s.vel[3 * s.core[i] + 1];
        vz += s.vel[3 * s.core[i] + 2];
    }
    vx /= nc;
    vy /= nc;
    vz /= nc;
    double d = r - s.rs;
    if (d < 0.02) d = 0.02;
    double core_energy = 0.5 * (vx * vx + vy * vy + vz * vz) - 1.0 / d;
    CHECK(core_energy < 0.0);
    (void)pos;
    btg_free(&s);
}

static void test_fallback(void)
{
    /* The bound debris returns with the classic t^-5/3 fall after the peak. */
    BtgState s;
    CHECK(btg_init(&s, 1, 1.4, 8192, 31u, BTG_PW) == 0);
    run_adaptive(&s, 12.0, 0.5);
    btg_classify(&s);
    CHECK(s.unbound_mass > 0.10);
    double t[96], rate[96];
    double peak = btg_fallback_profile(&s, 0.0, 0.0, t, rate, 96);
    CHECK(peak > 0.0);
    CHECK(s.fallback_peak_t > 0.0);
    for (int i = 0; i < 96; i++) {
        CHECK(isfinite(t[i]) && isfinite(rate[i]));
        CHECK(rate[i] >= 0.0);
    }
    /* Monotone decline well after the peak. */
    double r2 = btg_fallback_rate(&s, 4.0 * s.fallback_peak_t);
    double r3 = btg_fallback_rate(&s, 16.0 * s.fallback_peak_t);
    CHECK(r2 > 0.0);
    CHECK(r2 > r3);
    /* -5/3, with room for the finite particle count and the kernel width. */
    double slope = btg_fallback_slope(&s, 2.0 * s.fallback_peak_t,
                                      20.0 * s.fallback_peak_t, 32);
    CHECK(slope < -1.0 && slope > -2.5);
    CHECK_NEAR(slope, -5.0 / 3.0, 0.35);
    /* The kernel is normalized: the rate integrates to the mass of the debris
     * that actually returns (unbound from the body and still bound to the
     * hole), not to the unbound mass - hyperbolic debris never comes back. A
     * width change or a 1/p normalization would break this. */
    double mret = 0.0;
    for (int i = 0; i < s.n; i++)
        if (btg_energy_rel(&s, i) > 0.0 && btg_energy(&s, i) < 0.0)
            mret += 1.0 / s.n;
    CHECK(mret > 0.02);
    CHECK(mret <= s.unbound_mass + 1e-9);
    double integ = 0.0, t0 = t[0] / 8.0, t1 = t[95] * 8.0;
    const int steps = 4096;
    for (int i = 0; i < steps; i++) {
        double ta = t0 * pow(t1 / t0, (double)i / steps);
        double tb = t0 * pow(t1 / t0, (double)(i + 1) / steps);
        integ += btg_fallback_rate(&s, sqrt(ta * tb)) * (tb - ta);
    }
    CHECK_NEAR(integ, mret, 0.01);
    /* An empty or one-particle state does not divide by zero. */
    BtgState none;
    CHECK(btg_init(&none, 1, 1.4, 1, 1u, BTG_PW) == 0);
    CHECK(btg_fallback_profile(&none, 0.0, 0.0, t, rate, 8) >= 0.0);
    CHECK(btg_fallback_rate(&none, 0.0) == 0.0);
    btg_free(&none);
    btg_free(&s);
}

static void test_determinism(void)
{
    BtgState a, b, c;
    CHECK(btg_init(&a, 1, 1.4, 512, 99u, BTG_PW) == 0);
    CHECK(btg_init(&b, 1, 1.4, 512, 99u, BTG_PW) == 0);
    CHECK(memcmp(a.pos, b.pos, (size_t)3 * a.n * sizeof *a.pos) == 0);
    CHECK(memcmp(a.vel, b.vel, (size_t)3 * a.n * sizeof *a.vel) == 0);
    CHECK(memcmp(a.rho, b.rho, (size_t)a.n * sizeof *a.rho) == 0);
    btg_step(&a, 0.001, 10);
    btg_step(&b, 0.001, 10);
    CHECK(memcmp(a.pos, b.pos, (size_t)3 * a.n * sizeof *a.pos) == 0);
    btg_free(&b);

    CHECK(btg_init(&c, 1, 1.4, 512, 100u, BTG_PW) == 0);
    CHECK(memcmp(a.pos, c.pos, (size_t)3 * a.n * sizeof *a.pos) != 0);
    btg_free(&c);

    /* Restart reproduces the initial body exactly. */
    BtgState d;
    CHECK(btg_init(&d, 1, 1.4, 512, 99u, BTG_PW) == 0);
    CHECK(btg_restart(&a) == 0);
    CHECK(memcmp(a.pos, d.pos, (size_t)3 * a.n * sizeof *a.pos) == 0);
    CHECK(a.t == 0.0 && a.steps == 0);
    btg_free(&a);
    btg_free(&d);
}

static void test_conservation(void)
{
    /* The hole-frame energy sum excludes the body's own potential, so with
     * self-gravity on it oscillates as the body's internal energy sloshes; a
     * bounded oscillation with no secular drift is the correct expectation.
     * With self-gravity off the leapfrog must conserve it outright, which is
     * the integrator's own gate. */
    BtgState s;
    CHECK(btg_init(&s, 1, 1.0, 512, 5u, BTG_PW) == 0);
    double e0 = btg_total_energy(&s);
    double l0 = btg_angular_momentum_z(&s);
    double emin = e0, emax = e0;
    for (int k = 0; k < 2000; k++) {
        btg_step(&s, 0.001, 1);
        double e = btg_total_energy(&s);
        if (e < emin) emin = e;
        if (e > emax) emax = e;
    }
    CHECK(emax - emin < 0.004);
    CHECK(fabs(btg_total_energy(&s) - e0) < 0.003);
    double l1 = btg_angular_momentum_z(&s);
    CHECK(fabs((l1 - l0) / (fabs(l0) + 1e-9)) < 0.02);

    BtgState n;
    CHECK(btg_init(&n, 1, 1.0, 512, 5u, BTG_PW) == 0);
    n.m_star = 0.0;  /* no self-gravity: pure ballistic orbits in the hole field */
    double ne0 = btg_total_energy(&n);
    for (int k = 0; k < 2000; k++) btg_step(&n, 0.001, 1);
    /* Bounded, oscillating error at the float32 storage limit (about 2e-5
     * after 2000 steps here), not a drift; a Runge-Kutta integrator would show
     * a monotone trend many times larger. */
    CHECK(fabs((btg_total_energy(&n) - ne0) / ne0) < 1e-4);
    btg_free(&n);
    btg_free(&s);
}

static void test_telemetry_and_points(void)
{
    BtgState s;
    CHECK(btg_init(&s, 2, 1.2, 256, 3u, BTG_PW) == 0);
    btg_step(&s, 0.001, 100);
    btg_classify(&s);
    CHECK(s.bound_mass >= 0.0 && s.bound_mass <= 1.0);
    CHECK(s.unbound_mass >= 0.0 && s.unbound_mass <= 1.0);
    CHECK(s.lost_mass >= 0.0 && s.lost_mass <= 1.0);
    CHECK_NEAR(s.bound_mass + s.unbound_mass + s.lost_mass, 1.0, 1e-9);

    float tel[BTG_TELEMETRY_TEXELS][4];
    btg_pack_telemetry(&s, tel);
    for (int i = 0; i < BTG_TELEMETRY_TEXELS; i++)
        for (int j = 0; j < 4; j++) CHECK(isfinite(tel[i][j]));
    CHECK_NEAR(tel[0][0], (float)s.t, 1e-6);
    CHECK_NEAR(tel[1][0], 1.2f, 1e-6);            /* beta */
    CHECK((int)tel[3][0] == 2);                   /* preset */
    CHECK((int)tel[3][1] == s.n);                 /* particle count */
    CHECK((int)tel[3][2] == BTG_PW);

    float *pts = malloc((size_t)4 * s.n * sizeof *pts);
    CHECK(pts != NULL);
    CHECK(btg_pack_points(&s, pts, 4 * s.n - 1) == -1);
    CHECK(btg_pack_points(&s, pts, 4 * s.n) == 4 * s.n);
    int live = 0;
    for (int i = 0; i < s.n; i++) {
        if (s.alive[i]) {
            live++;
            CHECK(pts[4 * i + 3] > 0.0f);
        } else {
            CHECK(pts[4 * i + 3] == 0.0f);
        }
        CHECK(isfinite(pts[4 * i]) && isfinite(pts[4 * i + 1]));
    }
    CHECK(live > 0);
    free(pts);
    btg_free(&s);
}

static void test_adaptive_step(void)
{
    BtgState s;
    CHECK(btg_init(&s, 1, 1.4, 64, 1u, BTG_PW) == 0);
    s.core_x = 4.0;
    double far = btg_adaptive_dt(&s);
    s.core_x = 0.5;
    double near = btg_adaptive_dt(&s);
    CHECK(far > near);
    CHECK(far > 0.0 && near > 0.0);
    btg_free(&s);
}

static void test_shader_contract(void)
{
    /* The shader carries the same constants as the CPU step; the GL test
     * compares the numbers, this catches a constant edited on one side. */
    const char *vs = btg_integrate_vertex_shader();
    CHECK(vs && strstr(vs, "#version 300 es"));
    CHECK(strstr(vs, "uEnc[33]"));
    CHECK(strstr(vs, "1.02 * uRS"));       /* kill radius, as in btg_substep */
    CHECK(strstr(vs, "100.0 * uRStar * uRStar"));  /* self-gravity cutoff */
    CHECK(strstr(vs, "0.12 * uRStar"));    /* softening, as in btg_accel */
    CHECK(strstr(vs, "max(r - rs, 0.02)"));/* the 0.02 floor */
    int nv = 0;
    const char *const *names = btg_varyings(&nv);
    CHECK(nv == 4);
    for (int i = 0; i < nv; i++) CHECK(strstr(vs, names[i]) != NULL);
    CHECK(btg_draw_vertex_shader() && btg_draw_fragment_shader());
    CHECK(strstr(btg_draw_fragment_shader(), "gl_PointCoord"));
}

static void test_enclosed_surface(void)
{
    BtgState s;
    /* A homogeneous body has enough mass in the outermost interval to
     * distinguish interpolation there from interpolation one sample inward. */
    CHECK(btg_init(&s, 7, 1., 32, 7u, BTG_NEWTON) == 0);
    CHECK_NEAR(s.etab[BTG_ETAB], 1., 0.);
    const double core[3] = {4., 0., 0.};
    const double mass = s.m_star;
    const double fraction = (BTG_ETAB - .5) / BTG_ETAB;
    const double positions[] = {fraction * s.r_star, s.r_star, s.r_star * 1.001};
    const double expected[] = {.5 * (s.etab[BTG_ETAB - 1] + 1.), 1., 1.};
    for (int i = 0; i < 3; i++) {
        const double r = positions[i];
        const double pos[3] = {4., r, 0.};
        const double eps = .12 * s.r_star;
        const double soft = r*r + eps*eps;
        double total[3], hole[3];
        btg_accel(&s, pos, core, mass, total);
        btg_accel(&s, pos, NULL, 0., hole);
        CHECK_NEAR((hole[1] - total[1]) * soft * sqrt(soft) / (mass * r),
                   expected[i], 1e-9);
    }
    btg_free(&s);
}

int main(void)
{
    test_polytrope();
    test_bodies();
    test_acceleration();
    test_enclosed_surface();
    test_precession();
    test_partial_disruption();
    test_fallback();
    test_determinism();
    test_conservation();
    test_telemetry_and_points();
    test_adaptive_step();
    test_shader_contract();
    printf("ok - bh_tde_gpu: polytrope, bodies, acceleration, precession, partial disruption, "
           "core survival, fallback index, determinism, conservation, telemetry, shader contract\n");
    return 0;
}
