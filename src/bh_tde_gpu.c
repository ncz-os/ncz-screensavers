/* SPDX-License-Identifier: Apache-2.0 */
/* bh_tde_gpu.c - see bh_tde_gpu.h.
 *
 * The physics is tools/tde-proto/tde.c's, cleaned up and made testable:
 *
 *  - the Lane-Emden polytrope is solved with RK4 on (theta, theta', mass) from
 *    the series at the center to the surface, and the last step is bisected so
 *    xi1 is a root, not the first step past it. The prototype's table came from
 *    a left-Riemann mass sum and stopped at the first negative theta;
 *  - the acceleration is the Paczynski-Wiita form the shader runs (the
 *    prototype already used it, with rs = 0 for a Newtonian hole), with the
 *    body's self-gravity as the polytropic enclosed-mass profile sampled at 33
 *    points so the vertex shader can hold the same table in uniforms;
 *  - the integrator is kick-drift-kick with the core frame frozen per substep,
 *    exactly what one transform-feedback pass does;
 *  - the fallback rate is not a curve fitted to the data: every bound particle
 *    has an orbital period T from its energy, and the rate at time t is the
 *    smoothed mass density of the periods around T = t. The t^-5/3 law then
 *    comes out of the polytrope, and the test measures the slope.
 *
 * Differences from the prototype, all deliberate and pinned by tests: the
 * horizon kill radius is 1.02 rs in both, the self-gravity cutoff is 10 R_star,
 * and the body is sampled with a deterministic xorshift64* stream so a seed
 * reproduces a body exactly.
 */
#include "bh_tde_gpu.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef NCZ_TDE_GPU_NO_GL
/* The headless unit test builds without a GL library. */
#else
#include <GLES3/gl3.h>
#endif

const BtgBody btg_bodies[BTG_BODIES] = {
    {"red dwarf (M, 0.3 Msun)", 1.5, 3e-7, 0.094, 0.00, 1.0, 0.55,
     {0.60f, 0.10f, 0.03f}, {1.00f, 0.50f, 0.22f}, BTG_SHAPE_SMOOTH},
    {"sun-like (G, 1 Msun)", 3.0, 1e-6, 0.042, 0.00, 1.4, 1.00,
     {0.90f, 0.50f, 0.12f}, {1.00f, 0.95f, 0.75f}, BTG_SHAPE_SMOOTH},
    {"blue star (B, 5 Msun)", 3.0, 5e-6, 0.029, 0.00, 1.2, 1.60,
     {0.10f, 0.28f, 1.00f}, {0.80f, 0.90f, 1.00f}, BTG_SHAPE_SMOOTH},
    {"red giant (1.2 Msun, core)", 1.5, 1.2e-6, 0.0009, 0.30, 1.0, 1.20,
     {0.50f, 0.07f, 0.02f}, {1.00f, 0.45f, 0.18f}, BTG_SHAPE_SMOOTH},
    {"white dwarf (0.6 Msun)", 1.5, 6e-5, 0.137, 0.00, 1.0, 0.90,
     {0.30f, 0.50f, 1.00f}, {0.90f, 0.95f, 1.00f}, BTG_SHAPE_SMOOTH},
    {"neutron star (1.4 Msun)", 1.0, 0.25, 0.86, 0.00, 0.9, 1.40,
     {0.45f, 0.65f, 1.00f}, {1.00f, 1.00f, 1.00f}, BTG_SHAPE_SMOOTH},
    {"gas giant planet", 1.0, 1e-9, 0.042, 0.00, 1.0, 0.80,
     {0.40f, 0.22f, 0.10f}, {0.90f, 0.70f, 0.45f}, BTG_SHAPE_SMOOTH},
    {"comet / icy rubble", 0.0, 1e-11, 0.042, 0.00, 1.0, 0.80,
     {0.25f, 0.45f, 0.70f}, {0.90f, 0.97f, 1.00f}, BTG_SHAPE_POTATO},
    {"asteroid (rocky rubble)", 0.0, 3e-11, 0.042, 0.00, 1.0, 0.70,
     {0.18f, 0.14f, 0.11f}, {0.80f, 0.62f, 0.45f}, BTG_SHAPE_POTATO},
    {"rocky planet", 0.5, 3e-9, 0.042, 0.00, 1.0, 0.75,
     {0.20f, 0.12f, 0.08f}, {1.00f, 0.60f, 0.28f}, BTG_SHAPE_ROCK},
};

/* ---------------------------------------------------------------- random */
/* The prototype's xorshift64 (tde.c line 143: no multiply on the output, so it
 * is xorshift64, not xorshift64*); the top 53 bits give a double in [0, 1). */
static double tde_rand(BtgState *s)
{
    uint64_t x = s->rand_state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    s->rand_state = x;
    return (double)(x >> 11) * (1.0 / 9007199254740992.0);
}

static double tde_gauss(BtgState *s)
{
    double u = tde_rand(s);
    if (u < 1e-12) u = 1e-12;
    return sqrt(-2.0 * log(u)) * cos(6.283185307179586 * tde_rand(s));
}

static unsigned tde_hash3u(int x, int y, int z, unsigned sd)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u
               + (unsigned)z * 2147483647u + sd * 1274126177u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

/* --------------------------------------------------- Lane-Emden polytrope */

/* One RK4 step of y = (theta, dtheta, mass) at xi, step h. */
static void emden_step(double xi, const double y[3], double n, double h, double out[3])
{
    double k1[3], k2[3], k3[3], k4[3], tmp[3];
    for (int stage = 0; stage < 4; stage++) {
        double *k = stage == 0 ? k1 : stage == 1 ? k2 : stage == 2 ? k3 : k4;
        double dx = stage == 1 || stage == 2 ? 0.5 * h : stage == 3 ? h : 0.0;
        for (int j = 0; j < 3; j++) tmp[j] = y[j] + dx * (stage == 0 ? 0.0 : k1[j]);
        double th = tmp[0] < 0.0 ? 0.0 : tmp[0];
        k[0] = tmp[1];
        k[1] = -pow(th, n) - 2.0 / (xi + dx) * tmp[1];
        k[2] = (xi + dx) * (xi + dx) * pow(th, n);
    }
    for (int j = 0; j < 3; j++)
        out[j] = y[j] + h / 6.0 * (k1[j] + 2.0 * k2[j] + 2.0 * k3[j] + k4[j]);
}

int btg_lane_emden(BtgState *s, double n)
{
    if (!s) return -1;
    double xi0 = 1e-2;
    double y[3] = {1.0 - xi0 * xi0 / 6.0, -xi0 / 3.0, 0.0};
    int k = 0;
    s->lane_n = 0;
    s->xi1 = 0.0;
    while (k < BTG_EMDEN - 1) {
        double h = xi0 < 1.0 ? 1e-3 : xi0 < 4.0 ? 2.5e-3 : 5e-3;
        double yn[3];
        emden_step(xi0, y, n, h, yn);
        if (yn[0] <= 0.0) {
            /* Bisect the last step to the surface, then keep the root. */
            double lo = 0.0, hi = h, best[3] = {y[0], y[1], y[2]};
            for (int it = 0; it < 60; it++) {
                double mid = 0.5 * (lo + hi);
                double ym[3];
                emden_step(xi0, y, n, mid, ym);
                if (ym[0] > 0.0) {
                    lo = mid;
                    memcpy(best, ym, sizeof best);
                } else {
                    hi = mid;
                }
            }
            s->lane_xi[k] = xi0 + lo;
            s->lane_f[k] = best[2];
            s->lane_rho[k] = pow(best[0] > 0.0 ? best[0] : 0.0, n);
            s->lane_n = k + 1;
            s->xi1 = s->lane_xi[k];
            break;
        }
        s->lane_xi[k] = xi0;
        s->lane_f[k] = y[2];
        s->lane_rho[k] = pow(y[0], n);
        k++;
        memcpy(y, yn, sizeof y);
        xi0 += h;
    }
    if (s->lane_n < 2) return -1;
    double total = s->lane_f[s->lane_n - 1];
    if (!(total > 0.0)) return -1;
    for (int i = 0; i < s->lane_n; i++) s->lane_f[i] /= total;
    s->lane_f[s->lane_n - 1] = 1.0;
    return 0;
}

/* Radius fraction for a mass fraction u, and the local density. */
static double lane_lookup(const BtgState *s, double u, double *rho_out)
{
    int lo = 0, hi = s->lane_n - 1;
    while (hi - lo > 1) {
        int mid = (lo + hi) / 2;
        if (s->lane_f[mid] < u) lo = mid; else hi = mid;
    }
    *rho_out = s->lane_rho[hi];
    return s->lane_xi[hi] / s->xi1;
}

/* M(<r) as a fraction of the body mass, including the bound core. */
static double enclosed(const BtgState *s, double r)
{
    if (!(s->r_star > 0.0)) return 1.0;
    double x = r / s->r_star;
    if (x >= 1.0) return 1.0;
    if (x <= 0.0) return s->fcore;
    double f = x * BTG_ETAB;
    int i = (int)f;
    if (i >= BTG_ETAB) i = BTG_ETAB - 1;
    double t = f - i;
    double v = s->etab[i] * (1.0 - t) + s->etab[i + 1] * t;
    return s->fcore + (1.0 - s->fcore) * v;
}

static void build_etab(BtgState *s)
{
    for (int i = 0; i < BTG_ETAB; i++) {
        /* the profile at the sample radii, before the core fraction is added */
        double r = s->r_star * (double)i / (double)BTG_ETAB;
        double x = s->r_star > 0.0 ? r / s->r_star : 1.0;
        if (x >= 1.0) {
            s->etab[i] = 1.0;
            continue;
        }
        double xi = x * s->xi1;
        int lo = 0, hi = s->lane_n - 1;
        while (hi - lo > 1) {
            int mid = (lo + hi) / 2;
            if (s->lane_xi[mid] < xi) lo = mid; else hi = mid;
        }
        s->etab[i] = s->lane_f[hi];
    }
    s->etab[BTG_ETAB] = 1.0;  /* surface sample for the last interval */
}

/* --------------------------------------------------------------- shapes */
typedef struct {
    double a[3];
    int n_cr;
    double cr_c[12][3], cr_w[12], cr_d[12];
} BtgShape;

/* Trilinear value noise at one octave, then the fractal sum the prototype's
 * fbm3 makes (four octaves, gain 0.52, frequency ratio 2.03). */
static double value_noise(double x, double y, double z, unsigned sd)
{
    int xi = (int)floor(x), yi = (int)floor(y), zi = (int)floor(z);
    double fx = x - xi, fy = y - yi, fz = z - zi;
    fx = fx * fx * fx * (fx * (fx * 6.0 - 15.0) + 10.0);
    fy = fy * fy * fy * (fy * (fy * 6.0 - 15.0) + 10.0);
    fz = fz * fz * fz * (fz * (fz * 6.0 - 15.0) + 10.0);
#define TDE_H(a, b, c) ((double)tde_hash3u(xi + (a), yi + (b), zi + (c), sd) / 4294967295.0)
    double c00 = TDE_H(0, 0, 0) + (TDE_H(1, 0, 0) - TDE_H(0, 0, 0)) * fx;
    double c10 = TDE_H(0, 1, 0) + (TDE_H(1, 1, 0) - TDE_H(0, 1, 0)) * fx;
    double c01 = TDE_H(0, 0, 1) + (TDE_H(1, 0, 1) - TDE_H(0, 0, 1)) * fx;
    double c11 = TDE_H(0, 1, 1) + (TDE_H(1, 1, 1) - TDE_H(0, 1, 1)) * fx;
#undef TDE_H
    double c0 = c00 + (c10 - c00) * fy, c1 = c01 + (c11 - c01) * fy;
    return c0 + (c1 - c0) * fz;
}

static double shape_scale(const BtgShape *sh, const double u[3], int mode, unsigned sd)
{
    double x = u[0] * sh->a[0], y = u[1] * sh->a[1], z = u[2] * sh->a[2];
    double sum = 0.0, amp = 1.0, norm = 0.0, f = 1.0;
    for (int i = 0; i < 4; i++) {
        sum += amp * value_noise(x * f * 1.4 + 17.3 * i,
                                 y * f * 1.4 - 9.1 * i,
                                 z * f * 1.4 + 5.7 * i,
                                 sd + 131u * (unsigned)i);
        norm += amp;
        amp *= 0.52;
        f *= 2.03;
    }
    sum /= norm;
    if (mode == BTG_SHAPE_POTATO) return 1.0 + 0.55 * (sum - 0.5) * 2.0;
    double r = 1.0 + 0.40 * (sum - 0.5) * 2.0;
    for (int k = 0; k < sh->n_cr; k++) {
        double dt = u[0] * sh->cr_c[k][0] + u[1] * sh->cr_c[k][1] + u[2] * sh->cr_c[k][2];
        double ang = acos(fmax(-1.0, fmin(1.0, dt)));
        double t = ang / sh->cr_w[k];
        if (t < 1.0) r -= sh->cr_d[k] * (1.0 - t * t) * (1.0 - t * t);
        else if (t < 1.5) r += 0.25 * sh->cr_d[k] * sin((t - 1.0) * 6.283185);
    }
    return r;
}

static void shape_setup(BtgShape *sh, int mode, const BtgState *s)
{
    unsigned h = tde_hash3u(s->preset, 7, (int)(s->seed & 0xffff), 99u);
    for (int i = 0; i < 3; i++) {
        h = tde_hash3u((int)h, i, 3, 5u);
        sh->a[i] = 0.72 + 0.62 * ((double)h / 4294967295.0);
    }
    double m = cbrt(sh->a[0] * sh->a[1] * sh->a[2]);
    for (int i = 0; i < 3; i++) sh->a[i] /= m;
    sh->n_cr = 0;
    if (mode == BTG_SHAPE_ROCK) {
        sh->n_cr = 5 + (int)(tde_hash3u((int)h, 11, 0, 1u) % 6);
        for (int k = 0; k < sh->n_cr; k++) {
            double zc = 2.0 * ((double)tde_hash3u((int)h, k, 1, 2u) / 4294967295.0) - 1.0;
            double ac = 6.283185 * ((double)tde_hash3u((int)h, k, 2, 3u) / 4294967295.0);
            double sc = sqrt(fmax(0.0, 1.0 - zc * zc));
            sh->cr_c[k][0] = sc * cos(ac);
            sh->cr_c[k][1] = sc * sin(ac);
            sh->cr_c[k][2] = zc;
            sh->cr_w[k] = 0.25 + 0.35 * ((double)tde_hash3u((int)h, k, 3, 4u) / 4294967295.0);
            sh->cr_d[k] = 0.10 + 0.22 * ((double)tde_hash3u((int)h, k, 4, 5u) / 4294967295.0);
        }
    }
}

/* ------------------------------------------------------------- the body */
typedef struct { float r; int i; } BtgOrder;

static int order_cmp(const void *a, const void *b)
{
    const BtgOrder *x = a, *y = b;
    return (x->r > y->r) - (x->r < y->r);
}

void btg_free(BtgState *s)
{
    if (!s) return;
    free(s->pos);
    free(s->vel);
    free(s->rho);
    free(s->r0);
    free(s->alive);
    s->pos = s->vel = s->rho = s->r0 = NULL;
    s->alive = NULL;
    s->n = 0;
}

int btg_init(BtgState *s, int preset, double beta, int n, uint64_t seed, int potential)
{
    if (preset < 0 || preset >= BTG_BODIES) return -1;
    return btg_init_ratio(s, preset, beta, n, seed, potential, btg_bodies[preset].q);
}

int btg_init_ratio(BtgState *s, int preset, double beta, int n, uint64_t seed,
                   int potential, double q)
{
    if (!s) return -1;
    if (preset < 0 || preset >= BTG_BODIES) return -1;
    if (n <= 0 || n > BTG_MAXN) return -1;
    if (!(beta > 0.0) || beta > 8.0) return -1;
    if (!(q > 0.0) || q > 1.0) return -1;
    if (potential != BTG_PW && potential != BTG_NEWTON) return -1;

    memset(s, 0, sizeof *s);
    s->n = n;
    s->preset = preset;
    s->beta = beta;
    s->potential = potential;
    s->seed = seed;
    s->rand_state = seed ? seed : 0x9E3779B97F4A7C15ull;

    const BtgBody *o = &btg_bodies[preset];
    s->m_star = q;
    s->rs = o->rs;
    s->fcore = o->fcore;
    s->shape = o->shape;
    s->r_star = cbrt(q);
    if (btg_lane_emden(s, o->n) != 0) return -1;
    build_etab(s);

    s->pos = calloc((size_t)3 * n, sizeof *s->pos);
    s->vel = calloc((size_t)3 * n, sizeof *s->vel);
    s->rho = calloc((size_t)n, sizeof *s->rho);
    s->r0 = calloc((size_t)n, sizeof *s->r0);
    s->alive = calloc((size_t)n, 1);
    BtgOrder *ord = malloc((size_t)n * sizeof *ord);
    if (!s->pos || !s->vel || !s->rho || !s->r0 || !s->alive || !ord) {
        free(ord);
        btg_free(s);
        return -1;
    }
    s->ncore = n < BTG_CORE ? n : BTG_CORE;

    /* The parabolic orbit whose pericenter is 1/beta, started at r = 4. */
    double rp = 1.0 / beta, r_start = 4.0;
    double cosv = 2.0 * rp / r_start - 1.0;
    double nu = -acos(fmax(-1.0, fmin(1.0, cosv)));
    double hh = sqrt(2.0 * rp);
    double rr = 2.0 * rp / (1.0 + cos(nu));
    double sx = rr * cos(nu), sy = rr * sin(nu);
    double vr = sin(nu) / hh, vt = (1.0 + cos(nu)) / hh;
    double svx = vr * cos(nu) - vt * sin(nu);
    double svy = vr * sin(nu) + vt * cos(nu);

    BtgShape sh;
    memset(&sh, 0, sizeof sh);
    unsigned shp_sd = 0;
    if (o->shape) {
        shape_setup(&sh, o->shape, s);
        shp_sd = tde_hash3u(preset, 3, (int)(seed & 0xffff), 41u);
    }

    for (int i = 0; i < n; i++) {
        double rhoc;
        double rf = lane_lookup(s, tde_rand(s), &rhoc) * s->r_star;
        /* The core is a condensed mass in the potential (enclosed() adds
         * fcore) and its particles are the prototype's innermost 6%, shrunk to
         * 0.03 R: tde.c places them the same way, so the debris pattern matches
         * the prototype rather than a resolved core profile. */
        if (s->fcore > 0.0 && i < (int)(0.06 * n)) {
            rf *= 0.03;
            rhoc = 1.5;
        }
        double z = 2.0 * tde_rand(s) - 1.0;
        double a = 6.283185307 * tde_rand(s);
        double ss = sqrt(fmax(0.0, 1.0 - z * z));
        double rr_ = rf;
        if (o->shape) {
            double u3[3] = {ss * cos(a), ss * sin(a), z};
            double fr = s->r_star > 0.0 ? rf / s->r_star : 0.0;
            double w = pow(fr, 1.6);
            rr_ = rf * (1.0 + (shape_scale(&sh, u3, o->shape, shp_sd) - 1.0) * w);
        }
        s->r0[i] = (float)rf;
        s->rho[i] = (float)rhoc;
        s->pos[3 * i] = (float)(rr_ * ss * cos(a));
        s->pos[3 * i + 1] = (float)(rr_ * ss * sin(a));
        s->pos[3 * i + 2] = (float)(rr_ * z);
        ord[i].r = (float)rf;
        ord[i].i = i;
    }
    qsort(ord, (size_t)n, sizeof *ord, order_cmp);
    {
        float *tp = malloc((size_t)3 * n * sizeof *tp);
        float *tr = malloc((size_t)n * sizeof *tr);
        float *tq = malloc((size_t)n * sizeof *tq);
        if (!tp || !tr || !tq) {
            free(tp);
            free(tr);
            free(tq);
            free(ord);
            btg_free(s);
            return -1;
        }
        for (int i = 0; i < n; i++) {
            int j = ord[i].i;
            memcpy(&tp[3 * i], &s->pos[3 * j], 3 * sizeof *tp);
            tr[i] = s->r0[j];
            tq[i] = s->rho[j];
        }
        memcpy(s->pos, tp, (size_t)3 * n * sizeof *tp);
        memcpy(s->r0, tr, (size_t)n * sizeof *tr);
        memcpy(s->rho, tq, (size_t)n * sizeof *tq);
        free(tp);
        free(tr);
        free(tq);
    }
    free(ord);

    for (int i = 0; i < n; i++) {
        double r = fmax(s->r0[i], 0.05 * s->r_star);
        double sig = 0.42 * sqrt(s->m_star * enclosed(s, r) / r);
        s->vel[3 * i] = (float)(svx + sig * tde_gauss(s));
        s->vel[3 * i + 1] = (float)(svy + sig * tde_gauss(s));
        s->vel[3 * i + 2] = (float)(sig * tde_gauss(s));
        s->pos[3 * i] += (float)sx;
        s->pos[3 * i + 1] += (float)sy;
        s->alive[i] = 1;
    }
    for (int i = 0; i < s->ncore; i++) s->core[i] = i;
    s->core_x = sx;
    s->core_y = sy;
    s->core_z = 0.0;
    s->core_vx = svx;
    s->core_vy = svy;
    s->core_vz = 0.0;
    s->t = 0.0;
    s->dt = 0.0;
    s->steps = 0;
    s->fallback_peak = 0.0;
    s->fallback_peak_t = 0.0;
    s->fallback_index = 0.0;
    return 0;
}

int btg_restart(BtgState *s)
{
    if (!s) return -1;
    return btg_init_ratio(s, s->preset, s->beta, s->n, s->seed, s->potential, s->m_star);
}

/* ------------------------------------------------------------- dynamics */

double btg_accel(const BtgState *s, const double x[3], const double core_c[3],
                 double core_mass, double a[3])
{
    double r2 = x[0] * x[0] + x[1] * x[1] + x[2] * x[2];
    double r = sqrt(r2);
    if (r < 1e-9) r = 1e-9;
    double rs = s->potential == BTG_PW ? s->rs : 0.0;
    double d = r - rs;
    if (d < 0.02) d = 0.02;
    /* Paczynski-Wiita: |a| = GM/(r - rs)^2 pointing at the hole. The prototype
     * writes the same thing as g = -1/(d*d*r) times the position. */
    double g = -1.0 / (d * d * r);
    a[0] = g * x[0];
    a[1] = g * x[1];
    a[2] = g * x[2];
    if (core_c && core_mass > 0.0 && s->r_star > 0.0) {
        double dx = x[0] - core_c[0];
        double dy = x[1] - core_c[1];
        double dz = x[2] - core_c[2];
        double d2 = dx * dx + dy * dy + dz * dz;
        /* Self-gravity only inside 10 body radii (the prototype's 4*R^2*25). */
        if (d2 <= 100.0 * s->r_star * s->r_star) {
            double dd = sqrt(d2);
            double eps = 0.12 * s->r_star;
            double soft = d2 + eps * eps;
            double gs = -core_mass * enclosed(s, dd) / (soft * sqrt(soft));
            a[0] += gs * dx;
            a[1] += gs * dy;
            a[2] += gs * dz;
        }
    }
    return sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
}

void btg_substep(BtgState *s, double dt)
{
    if (!s || !(dt > 0.0)) return;
    const double core[3] = {s->core_x, s->core_y, s->core_z};
    double kill2 = (1.02 * s->rs) * (1.02 * s->rs);
    for (int i = 0; i < s->n; i++) {
        if (!s->alive[i]) continue;
        double p[3] = {s->pos[3 * i], s->pos[3 * i + 1], s->pos[3 * i + 2]};
        double v[3] = {s->vel[3 * i], s->vel[3 * i + 1], s->vel[3 * i + 2]};
        double a[3];
        btg_accel(s, p, core, s->m_star, a);
        v[0] += 0.5 * dt * a[0];
        v[1] += 0.5 * dt * a[1];
        v[2] += 0.5 * dt * a[2];
        p[0] += dt * v[0];
        p[1] += dt * v[1];
        p[2] += dt * v[2];
        btg_accel(s, p, core, s->m_star, a);
        v[0] += 0.5 * dt * a[0];
        v[1] += 0.5 * dt * a[1];
        v[2] += 0.5 * dt * a[2];
        s->pos[3 * i] = (float)p[0];
        s->pos[3 * i + 1] = (float)p[1];
        s->pos[3 * i + 2] = (float)p[2];
        s->vel[3 * i] = (float)v[0];
        s->vel[3 * i + 1] = (float)v[1];
        s->vel[3 * i + 2] = (float)v[2];
        if (p[0] * p[0] + p[1] * p[1] + p[2] * p[2] < kill2) s->alive[i] = 0;
    }
    s->t += dt;
    s->dt = dt;
    s->steps++;
}

/* The center of the body is a tracer on the infall orbit, integrated with the
 * hole's field only. It is NOT the mean of the core particles: a potential
 * whose center is a function of the particle positions is not conservative
 * (the missing dPhi/dcenter term), and the energy test caught it - 0.015 of
 * spurious specific energy in two time units, 150 times the body's binding
 * energy. A tracer the particles do not steer keeps the force conservative and
 * still lets a surviving core stay in the well. */
void btg_advance_center(BtgState *s, double dt)
{
    double p[3] = {s->core_x, s->core_y, s->core_z};
    double v[3] = {s->core_vx, s->core_vy, s->core_vz};
    double a[3];
    btg_accel(s, p, NULL, 0.0, a);
    for (int j = 0; j < 3; j++) v[j] += 0.5 * dt * a[j];
    for (int j = 0; j < 3; j++) p[j] += dt * v[j];
    btg_accel(s, p, NULL, 0.0, a);
    for (int j = 0; j < 3; j++) v[j] += 0.5 * dt * a[j];
    s->core_x = p[0];
    s->core_y = p[1];
    s->core_z = p[2];
    s->core_vx = v[0];
    s->core_vy = v[1];
    s->core_vz = v[2];
}

void btg_step(BtgState *s, double dt, int substeps)
{
    if (!s) return;
    if (substeps < 1) substeps = 1;
    for (int k = 0; k < substeps; k++) {
        btg_advance_center(s, dt);
        btg_substep(s, dt);
    }
}

double btg_adaptive_dt(const BtgState *s)
{
    /* The prototype's clock: smaller steps near the hole, so a pericenter pass
     * and the slow return take comparable wall time. */
    double rc = sqrt(s->core_x * s->core_x + s->core_y * s->core_y
                   + s->core_z * s->core_z);
    if (rc < 0.2) rc = 0.2;
    if (rc > 6.0) rc = 6.0;
    return 0.0006 * pow(rc, 1.5);
}

double btg_energy(const BtgState *s, int i)
{
    if (!s || i < 0 || i >= s->n || !s->alive[i]) return 0.0;
    double x = s->pos[3 * i], y = s->pos[3 * i + 1], z = s->pos[3 * i + 2];
    double vx = s->vel[3 * i], vy = s->vel[3 * i + 1], vz = s->vel[3 * i + 2];
    double r = sqrt(x * x + y * y + z * z);
    double d = r - (s->potential == BTG_PW ? s->rs : 0.0);
    if (d < 0.02) d = 0.02;
    return 0.5 * (vx * vx + vy * vy + vz * vz) - 1.0 / d;
}

double btg_total_energy(const BtgState *s)
{
    double sum = 0.0;
    if (!s) return 0.0;
    for (int i = 0; i < s->n; i++)
        if (s->alive[i]) sum += btg_energy(s, i) / s->n;
    return sum;
}

double btg_angular_momentum_z(const BtgState *s)
{
    double sum = 0.0;
    if (!s) return 0.0;
    for (int i = 0; i < s->n; i++) {
        if (!s->alive[i]) continue;
        sum += (s->pos[3 * i] * s->vel[3 * i + 1]
              - s->pos[3 * i + 1] * s->vel[3 * i]) / s->n;
    }
    return sum;
}

double btg_com_energy(const BtgState *s)
{
    double v2 = s->core_vx * s->core_vx + s->core_vy * s->core_vy
              + s->core_vz * s->core_vz;
    double r = sqrt(s->core_x * s->core_x + s->core_y * s->core_y
                  + s->core_z * s->core_z);
    double d = r - (s->potential == BTG_PW ? s->rs : 0.0);
    if (d < 0.02) d = 0.02;
    return 0.5 * v2 - 1.0 / d;
}

double btg_energy_rel(const BtgState *s, int i)
{
    /* Energy of a particle relative to the BODY, in the body's frame: the
     * relative kinetic energy minus the body's own potential at the particle.
     * The hole-frame difference btg_energy - com_energy is NOT this: it carries
     * the v_orb . v_disp term, which at r = 4 is 0.003 for a 1e-6 body, seventy
     * times the binding energy, and would call half of an intact star debris at
     * every beta. Measured in the body's frame, the dispersion is 1e-5 and the
     * binding 1e-4, so the star starts bound - and the tidal kick, which is what
     * the encounter actually deposits, is what unbinds it. */
    double vx = s->vel[3 * i] - s->core_vx;
    double vy = s->vel[3 * i + 1] - s->core_vy;
    double vz = s->vel[3 * i + 2] - s->core_vz;
    double dx = s->pos[3 * i] - s->core_x;
    double dy = s->pos[3 * i + 1] - s->core_y;
    double dz = s->pos[3 * i + 2] - s->core_z;
    double dd = sqrt(dx * dx + dy * dy + dz * dz);
    double eps = 0.12 * s->r_star;
    double soft = fmax(dd, eps);
    return 0.5 * (vx * vx + vy * vy + vz * vz)
         - s->m_star * enclosed(s, dd) / soft;
}

void btg_classify(BtgState *s)
{
    if (!s || s->n <= 0) return;
    int bound = 0, unbound = 0, lost = 0, core = 0;
    for (int i = 0; i < s->n; i++) {
        if (!s->alive[i]) {
            lost++;
            continue;
        }
        if (btg_energy_rel(s, i) < 0.0) bound++; else unbound++;
    }
    for (int i = 0; i < s->ncore; i++)
        if (s->alive[s->core[i]]) core++;
    s->bound_mass = (double)bound / s->n;
    s->unbound_mass = (double)unbound / s->n;
    s->lost_mass = (double)lost / s->n;
    s->core_mass = (double)core / s->n;
}

/* --------------------------------------------------------------- fallback */

/* Orbital period of a bound particle from its specific energy (Keplerian
 * asymptotic: a = -1/(2E), T = 2*pi*a^1.5). Returns 0 for a dead or unbound
 * particle. */
static double orbit_period(const BtgState *s, int i)
{
    /* Debris only: a particle still bound to the body is not returning on its
     * own orbit, it is the body. */
    if (btg_energy_rel(s, i) <= 0.0) return 0.0;
    double e = btg_energy(s, i);
    if (!(e < 0.0)) return 0.0;
    double a = -1.0 / (2.0 * e);
    return 6.283185307179586 * a * sqrt(a);
}

/* Log-normal kernel in period, width 0.15 in ln T. The smoothing is a display
 * choice: 65536 particles returning on 65536 discrete periods would otherwise
 * give a comb, not a rate.
 *
 * The kernel is the log-normal density in t itself,
 *     K(t; p) = exp(-(ln(t/p)/w)^2) / (t * w * sqrt(pi)),
 * which integrates to exactly 1 over t in (0, inf): with u = ln(t/p),
 * dt = t du, the t cancels and the Gaussian integral is w*sqrt(pi). Writing
 * 1/p instead leaves the integral at exp(w^2/4) - a 0.56% overcount at
 * w = 0.15 - so the rate would not sum to the debris' mass. The tests check
 * that the rate integrates to the unbound mass. */
#define TDE_FALLBACK_WIDTH 0.15

double btg_fallback_rate(const BtgState *s, double t)
{
    /* Real return times only: a denormal sample would make 1/norm overflow,
     * and no debris in this model returns outside 1e-30 to 1e30 tidal times. */
    if (!s || !(t > 1e-30) || !(t < 1e30) || s->n <= 0) return 0.0;
    double sum = 0.0;
    double w = TDE_FALLBACK_WIDTH;
    double norm = t * w * sqrt(3.14159265358979323846);
    for (int i = 0; i < s->n; i++) {
        double p = orbit_period(s, i);
        if (!(p > 0.0)) continue;
        double x = log(t / p) / w;
        if (x * x > 30.0) continue;
        sum += exp(-x * x) / norm;
    }
    return sum / s->n;
}

double btg_fallback_slope(const BtgState *s, double t0, double t1, int n)
{
    if (!s || !(t0 > 0.0) || !(t1 > t0) || n < 3) return 0.0;
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    int used = 0;
    for (int i = 0; i < n; i++) {
        double t = t0 * pow(t1 / t0, (double)i / (n - 1));
        double rate = btg_fallback_rate(s, t);
        if (!(rate > 0.0)) continue;
        double x = log(t), y = log(rate);
        sx += x;
        sy += y;
        sxx += x * x;
        sxy += x * y;
        used++;
    }
    if (used < 3) return 0.0;
    double denom = used * sxx - sx * sx;
    /* A relative guard: with x = ln t the sums are O(10) and O(1e3), so a fixed
     * 1e-12 would never fire on a genuinely degenerate range. */
    if (fabs(denom) < 1e-9 * (fabs(used * sxx) + fabs(sx * sx) + 1.0)) return 0.0;
    return (used * sxy - sx * sy) / denom;
}

double btg_fallback_profile(BtgState *s, double t_min, double t_max,
                            double *t, double *rate, int n)
{
    if (!s || n < 2) return 0.0;
    if (!(t_min > 0.0) || !(t_max > t_min)) {
        /* Automatic range: the debris' own return times. The first return (the
         * shortest period) is where the rate peaks; the long tail is where the
         * t^-5/3 law lives. The prototype's scene clock is 14 time units, but
         * the returns are on the debris' orbital periods, which for a
         * sun-like body are 1e2 to 1e8 tidal times - a scene compresses time
         * the way it already does for the fallback envelope. */
        double lo = 1e300, hi = 0.0;
        for (int i = 0; i < s->n; i++) {
            double p = orbit_period(s, i);
            if (!(p > 0.0)) continue;
            if (p < lo) lo = p;
            if (p > hi) hi = p;
        }
        if (!(hi > lo) || !(lo > 0.0)) return 0.0;
        t_min = lo;
        t_max = hi;
    }
    double peak = 0.0, peak_t = t_min;
    for (int i = 0; i < n; i++) {
        double ti = t_min * pow(t_max / t_min, (double)i / (n - 1));
        double ri = btg_fallback_rate(s, ti);
        if (t) t[i] = ti;
        if (rate) rate[i] = ri;
        if (ri > peak) {
            peak = ri;
            peak_t = ti;
        }
    }
    s->fallback_peak = peak;
    s->fallback_peak_t = peak_t;
    /* The physical index is measured after the peak: t^-5/3 there. */
    s->fallback_index = btg_fallback_slope(s, 2.0 * peak_t, 20.0 * peak_t, 24);
    return peak;
}

/* -------------------------------------------------------------- telemetry */

void btg_pack_telemetry(const BtgState *s, float out[BTG_TELEMETRY_TEXELS][4])
{
    if (!out) return;
    memset(out, 0, sizeof(float) * 4 * BTG_TELEMETRY_TEXELS);
    if (!s) return;
    out[0][0] = (float)s->t;
    out[0][1] = (float)s->bound_mass;
    out[0][2] = (float)s->unbound_mass;
    out[0][3] = (float)s->fallback_peak;
    out[1][0] = (float)s->beta;
    out[1][1] = (float)s->core_mass;
    out[1][2] = (float)s->fallback_peak_t;
    out[1][3] = (float)s->fallback_index;
    out[2][0] = (float)s->r_star;
    out[2][1] = (float)s->rs;
    out[2][2] = (float)s->dt;
    out[2][3] = (float)s->steps;
    out[3][0] = (float)s->preset;
    out[3][1] = (float)s->n;
    out[3][2] = (float)s->potential;
    out[3][3] = (float)(s->seed >> 32);
}

int btg_pack_points(const BtgState *s, float *out, int cap)
{
    if (!s || !out) return -1;
    if (cap < 4 * s->n) return -1;
    for (int i = 0; i < s->n; i++) {
        out[4 * i] = s->pos[3 * i];
        out[4 * i + 1] = s->pos[3 * i + 1];
        out[4 * i + 2] = s->pos[3 * i + 2];
        out[4 * i + 3] = s->alive[i] ? s->rho[i] : 0.0f;
    }
    return 4 * s->n;
}

/* ---------------------------------------------------------------- shaders */

/* One transform-feedback pass. It computes exactly what btg_substep does:
 * kick, drift, kick with the same Paczynski-Wiita acceleration, the same
 * polytropic self-gravity (the enclosed-mass table arrives as 33 uniforms),
 * the same 1.02 rs kill radius. The test compares the two. */
static const char *TDE_INTEGRATE_VS =
"#version 300 es\n"
"precision highp float;\n"
"layout(location=0) in vec3 aPos;\n"
"layout(location=1) in vec3 aVel;\n"
"layout(location=2) in float aAlive;\n"
"layout(location=3) in float aRho;\n"
"uniform float uDt;\n"
"uniform vec4 uCore;\n"
"uniform float uRS;\n"
"uniform float uRStar;\n"
"uniform float uEnc[33];\n"
"uniform int uPotential;\n"
"out vec3 vPos;\n"
"out vec3 vVel;\n"
"out float vAlive;\n"
"out float vRho;\n"
"float enclosed(float dd) {\n"
"    float x = clamp(dd / uRStar, 0.0, 1.0) * 32.0;\n"
"    int i = int(min(x, 31.0));\n"
"    return mix(uEnc[i], uEnc[i + 1], x - float(i));\n"
"}\n"
"vec3 accel(vec3 p) {\n"
"    float r = max(length(p), 1e-9);\n"
"    float rs = (uPotential == 0) ? uRS : 0.0;\n"
"    float d = max(r - rs, 0.02);\n"
"    vec3 a = -p / (d * d * r);\n"
"    vec3 dc = p - uCore.xyz;\n"
"    float d2 = dot(dc, dc);\n"
"    if (uCore.w > 0.0 && d2 <= 100.0 * uRStar * uRStar) {\n"
"        float eps = 0.12 * uRStar;\n"
"        float soft = d2 + eps * eps;\n"
"        float gs = -uCore.w * enclosed(sqrt(d2)) / (soft * sqrt(soft));\n"
"        a += gs * dc;\n"
"    }\n"
"    return a;\n"
"}\n"
"void main() {\n"
"    vec3 p = aPos;\n"
"    vec3 v = aVel;\n"
"    v += 0.5 * uDt * accel(p);\n"
"    p += uDt * v;\n"
"    v += 0.5 * uDt * accel(p);\n"
"    float gone = dot(p, p) < (1.02 * uRS) * (1.02 * uRS) ? 0.0 : aAlive;\n"
"    vPos = p;\n"
"    vVel = v;\n"
"    vAlive = gone;\n"
"    vRho = aRho;\n"
"    gl_Position = vec4(0.0, 0.0, 0.0, 1.0);\n"
"}\n";

/* The physics-only draw: one square per particle, colored by the prototype's
 * density ramp, dead ones collapsed. */
static const char *TDE_DRAW_VS =
"#version 300 es\n"
"precision highp float;\n"
"layout(location=0) in vec3 aPos;\n"
"layout(location=1) in vec3 aVel;\n"
"layout(location=2) in float aAlive;\n"
"layout(location=3) in float aRho;\n"
"uniform mat3 uRot;\n"
"uniform vec2 uCenter;\n"
"uniform float uInvW;\n"
"uniform float uAspect;\n"
"uniform float uSize;\n"
"uniform vec3 uLo;\n"
"uniform vec3 uHi;\n"
"out float vRho;\n"
"out float vAlive;\n"
"void main() {\n"
"    vec3 q = uRot * (aPos - vec3(uCenter, 0.0));\n"
"    gl_Position = vec4(q.x * uInvW / uAspect, q.y * uInvW, q.z * uInvW * 0.25, 1.0);\n"
"    gl_PointSize = uSize;\n"
"    vRho = aRho;\n"
"    vAlive = aAlive;\n"
"}\n";

static const char *TDE_DRAW_FS =
"#version 300 es\n"
"precision highp float;\n"
"in float vRho;\n"
"in float vAlive;\n"
"uniform vec3 uLo;\n"
"uniform vec3 uHi;\n"
"out vec4 o;\n"
"vec3 ramp(float r) {\n"
"    r = clamp(r, 0.0, 1.0);\n"
"    vec3 a = vec3(0.10, 0.22, 0.95), b = vec3(0.10, 0.80, 0.95);\n"
"    vec3 c = vec3(1.00, 0.85, 0.20), d = vec3(1.00, 0.97, 0.90);\n"
"    return r < 0.4 ? mix(a, b, r / 0.4)\n"
"         : (r < 0.75 ? mix(b, c, (r - 0.4) / 0.35) : mix(c, d, (r - 0.75) / 0.25));\n"
"}\n"
"void main() {\n"
"    vec2 d = gl_PointCoord - 0.5;\n"
"    float r = length(d) * 2.0;\n"
"    if (vAlive < 0.5 || r > 1.0) discard;\n"
"    float t = pow(clamp(vRho, 0.0, 1.0), 0.6);\n"
"    vec3 col = mix(uLo, uHi, t) + vec3(0.5) * smoothstep(0.9, 1.4, vRho);\n"
"    float f = 1.0 - r * r;\n"
"    o = vec4(col * f * (1.0 - 0.7 * clamp(vRho, 0.0, 1.0)), 1.0);\n"
"}\n";

const char *btg_integrate_vertex_shader(void) { return TDE_INTEGRATE_VS; }
const char *btg_draw_vertex_shader(void) { return TDE_DRAW_VS; }
const char *btg_draw_fragment_shader(void) { return TDE_DRAW_FS; }

const char *const *btg_varyings(int *count)
{
    static const char *names[] = {"vPos", "vVel", "vAlive", "vRho"};
    if (count) *count = 4;
    return names;
}

/* ------------------------------------------------------------------- GLES */

#define TDE_STRIDE 8

static void tde_set_err(char *err, int errlen, const char *what)
{
    if (!err || errlen <= 0) return;
    snprintf(err, (size_t)errlen, "%s", what);
}

#ifndef NCZ_TDE_GPU_NO_GL

static unsigned tde_shader(GLenum type, const char *src, char *err, int errlen)
{
    /* With no current context glCreateShader returns 0. Report that as the
     * reason rather than compiling against the null object. */
    GLuint sh = glCreateShader(type);
    if (sh == 0) {
        tde_set_err(err, errlen, "no GL context (glCreateShader returned 0)");
        return 0;
    }
    GLint ok = 0;
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = {0};
        glGetShaderInfoLog(sh, (GLsizei)sizeof log, NULL, log);
        tde_set_err(err, errlen, log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static unsigned tde_program(const char *vs_src, const char *fs_src,
                            const char *const *varyings, int nvary,
                            char *err, int errlen)
{
    GLuint vs = tde_shader(GL_VERTEX_SHADER, vs_src, err, errlen);
    if (!vs) return 0;
    GLuint fs = tde_shader(GL_FRAGMENT_SHADER, fs_src, err, errlen);
    if (!fs) {
        glDeleteShader(vs);
        return 0;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    if (varyings && nvary > 0)
        glTransformFeedbackVaryings(prog, nvary, varyings, GL_INTERLEAVED_ATTRIBS);
    glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    glDeleteShader(vs);
    glDeleteShader(fs);
    if (!ok) {
        char log[512] = {0};
        glGetProgramInfoLog(prog, (GLsizei)sizeof log, NULL, log);
        tde_set_err(err, errlen, log);
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

static void tde_attributes(void)
{
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE,
                          TDE_STRIDE * sizeof(float), (const void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE,
                          TDE_STRIDE * sizeof(float), (const void *)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE,
                          TDE_STRIDE * sizeof(float), (const void *)(6 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE,
                          TDE_STRIDE * sizeof(float), (const void *)(7 * sizeof(float)));
}

int btg_gpu_init(BtgGpu *g, const BtgState *s, char *err, int errlen)
{
    if (!g || !s || s->n <= 0) return -1;
    memset(g, 0, sizeof *g);
    if (err && errlen > 0) err[0] = 0;
    g->n = s->n;

    int nv = 0;
    const char *const *vary = btg_varyings(&nv);
    /* Linking needs a fragment stage even though rasterizer discard means it
     * never runs; a three-line one keeps the feedback program free of the draw
     * stage's uniforms and gl_PointCoord. */
    static const char *const TDE_FEEDBACK_FS =
        "#version 300 es\n"
        "precision mediump float;\n"
        "out vec4 o;\n"
        "void main() { o = vec4(0.0); }\n";
    g->integrate = tde_program(TDE_INTEGRATE_VS, TDE_FEEDBACK_FS, vary, nv, err, errlen);
    if (!g->integrate) return -1;
    g->u_dt = glGetUniformLocation(g->integrate, "uDt");
    g->u_core = glGetUniformLocation(g->integrate, "uCore");
    g->u_rs = glGetUniformLocation(g->integrate, "uRS");
    g->u_rstar = glGetUniformLocation(g->integrate, "uRStar");
    g->u_enc = glGetUniformLocation(g->integrate, "uEnc");
    g->u_potential = glGetUniformLocation(g->integrate, "uPotential");
    g->draw = tde_program(TDE_DRAW_VS, TDE_DRAW_FS, NULL, 0, err, errlen);
    /* The draw program's uniforms, looked up once. glGetUniformLocation
     * returns -1 for a name the compiler removed; that is a legal no-op for
     * glUniform, so a -1 is cached and never re-queried or rejected. */
    if (g->draw) {
        g->d_u_rot = glGetUniformLocation(g->draw, "uRot");
        g->d_u_center = glGetUniformLocation(g->draw, "uCenter");
        g->d_u_invw = glGetUniformLocation(g->draw, "uInvW");
        g->d_u_aspect = glGetUniformLocation(g->draw, "uAspect");
        g->d_u_size = glGetUniformLocation(g->draw, "uSize");
        g->d_u_lo = glGetUniformLocation(g->draw, "uLo");
        g->d_u_hi = glGetUniformLocation(g->draw, "uHi");
    }
    if (!g->draw) {
        glDeleteProgram(g->integrate);
        g->integrate = 0;
        return -1;
    }

    float *state = malloc((size_t)TDE_STRIDE * s->n * sizeof *state);
    if (!state) {
        tde_set_err(err, errlen, "particle upload allocation failed");
        btg_gpu_destroy(g);
        return -1;
    }
    for (int i = 0; i < s->n; i++) {
        state[TDE_STRIDE * i + 0] = s->pos[3 * i];
        state[TDE_STRIDE * i + 1] = s->pos[3 * i + 1];
        state[TDE_STRIDE * i + 2] = s->pos[3 * i + 2];
        state[TDE_STRIDE * i + 3] = s->vel[3 * i];
        state[TDE_STRIDE * i + 4] = s->vel[3 * i + 1];
        state[TDE_STRIDE * i + 5] = s->vel[3 * i + 2];
        state[TDE_STRIDE * i + 6] = s->alive[i] ? 1.0f : 0.0f;
        state[TDE_STRIDE * i + 7] = s->rho[i];
    }
    glGenBuffers(2, g->buf);
    glGenVertexArrays(2, g->vao);
    for (int b = 0; b < 2; b++) {
        glBindBuffer(GL_ARRAY_BUFFER, g->buf[b]);
        glBufferData(GL_ARRAY_BUFFER,
                     (GLsizeiptr)(TDE_STRIDE * sizeof(float) * (size_t)s->n),
                     b == 0 ? state : NULL, GL_DYNAMIC_COPY);
        glBindVertexArray(g->vao[b]);
        tde_attributes();
    }
    free(state);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    g->src = 0;
    g->dst = 1;
    if (glGetError() != GL_NO_ERROR) {
        tde_set_err(err, errlen, "GL error uploading the particle state");
        btg_gpu_destroy(g);
        return -1;
    }
    g->ready = 1;
    return 0;
}

int btg_gpu_step(BtgGpu *g, BtgState *s, double dt)
{
    if (!g || !s || !g->ready || !(dt > 0.0)) return -1;
    const double core[6] = {s->core_x, s->core_y, s->core_z,
                            s->core_vx, s->core_vy, s->core_vz};
    btg_advance_center(s, dt);
    /* Match the 32 intervals in the shader's uEnc[33]. */
    enum { GPU_ENC_INTERVALS = 32 };
    float enc[GPU_ENC_INTERVALS + 1];
    for (int j = 0; j <= GPU_ENC_INTERVALS; j++)
        enc[j] = (float)enclosed(s, s->r_star * j / GPU_ENC_INTERVALS);

    glUseProgram(g->integrate);
    glUniform1f(g->u_dt, (float)dt);
    glUniform4f(g->u_core,
                (float)s->core_x, (float)s->core_y, (float)s->core_z,
                (float)s->m_star);
    glUniform1f(g->u_rs, (float)s->rs);
    glUniform1f(g->u_rstar, (float)s->r_star);
    glUniform1fv(g->u_enc, GPU_ENC_INTERVALS + 1, enc);
    glUniform1i(g->u_potential, s->potential);

    glBindVertexArray(g->vao[g->src]);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, g->buf[g->dst]);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 0, s->n);
    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
    glBindVertexArray(0);
    if (glGetError() != GL_NO_ERROR) {
        /* The feedback source and clock are unchanged. Retry from the same core. */
        s->core_x = core[0];
        s->core_y = core[1];
        s->core_z = core[2];
        s->core_vx = core[3];
        s->core_vy = core[4];
        s->core_vz = core[5];
        return -1;
    }
    /* The shader integrates the particles; the clock is the CPU's, exactly as
     * btg_substep does it, so telemetry and the fallback timestamps stay on the
     * same clock as the CPU reference. */
    s->t += dt;
    int tmp = g->src;
    g->src = g->dst;
    g->dst = tmp;
    return 0;
}

int btg_gpu_download(BtgGpu *g, BtgState *s)
{
    if (!g || !s || !g->ready || s->n != g->n) return -1;
    glBindBuffer(GL_ARRAY_BUFFER, g->buf[g->src]);
    const float *state = glMapBufferRange(GL_ARRAY_BUFFER, 0,
                                          (GLsizeiptr)(TDE_STRIDE * sizeof(float) * (size_t)s->n),
                                          GL_MAP_READ_BIT);
    if (!state) {
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        (void)glGetError();
        return -1;
    }
    for (int i = 0; i < s->n; i++) {
        s->pos[3 * i] = state[TDE_STRIDE * i + 0];
        s->pos[3 * i + 1] = state[TDE_STRIDE * i + 1];
        s->pos[3 * i + 2] = state[TDE_STRIDE * i + 2];
        s->vel[3 * i] = state[TDE_STRIDE * i + 3];
        s->vel[3 * i + 1] = state[TDE_STRIDE * i + 4];
        s->vel[3 * i + 2] = state[TDE_STRIDE * i + 5];
        s->alive[i] = state[TDE_STRIDE * i + 6] > 0.5f ? 1 : 0;
        s->rho[i] = state[TDE_STRIDE * i + 7];
    }
    GLboolean intact = glUnmapBuffer(GL_ARRAY_BUFFER);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    GLenum error = glGetError();
    return intact && error == GL_NO_ERROR ? 0 : -1;
}

void btg_gpu_destroy(BtgGpu *g)
{
    if (!g) return;
    if (g->integrate) glDeleteProgram(g->integrate);
    if (g->draw) glDeleteProgram(g->draw);
    if (g->buf[0] || g->buf[1]) glDeleteBuffers(2, g->buf);
    if (g->vao[0] || g->vao[1]) glDeleteVertexArrays(2, g->vao);
    memset(g, 0, sizeof *g);
}

#else /* NCZ_TDE_GPU_NO_GL */

int btg_gpu_init(BtgGpu *g, const BtgState *s, char *err, int errlen)
{
    (void)g; (void)s;
    tde_set_err(err, errlen, "built without GL");
    return -1;
}
int btg_gpu_step(BtgGpu *g, BtgState *s, double dt)
{ (void)g; (void)s; (void)dt; return -1; }
int btg_gpu_download(BtgGpu *g, BtgState *s) { (void)g; (void)s; return -1; }
void btg_gpu_destroy(BtgGpu *g) { (void)g; }

#endif
