/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_KERR_H
#define BH_KERR_H

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>
#ifdef NCZ_SDL
#include "ncz_platform.h"
#endif

#define BHK_SIZE 352
#define BHK_LAYERS 4
#define BHK_GRID 3.9
/* Interactive wall-clock floor. The bake calibrates the actual deadline
 * from the mean of its first four rows (see bhk_bake), so a loaded host
 * stretches the budget instead of failing; the stretch is capped at
 * BHK_TIMEOUT_MAX so a pathological host cannot push the deadline out
 * without bound. Offline captures and tests pass a negative timeout and
 * run to completion. */
#define BHK_TIMEOUT 4.0
/* Hard ceiling for the calibrated interactive budget: a bake that exceeds
 * it aborts and the documented fallback applies (larger integration step,
 * then Kerr disabled for the launch after two failures), so dismissal and
 * frame responsiveness stay bounded even on a pathologically slow host. */
#define BHK_TIMEOUT_MAX (4.*BHK_TIMEOUT)
#define BHK_STEP_SCALE .05

typedef struct {
    float margin, closest, sky_mu, sky_phi;
    float crossing[3][4]; /* radius, azimuth, coordinate delay, Mino time */
} BhkRay;

typedef struct {
    double a, lambda, eta, c2, c3, c4, polar_q2, polar_qpole;
} BhkConstants;

typedef struct {
    double u, du, mu, dmu, phi, delay;
} BhkPoint;

static BhkConstants bhk_constants(double a, double mu, double alpha, double beta)
{
    double sin2 = 1 - mu * mu;
    double lambda = -alpha * sqrt(sin2);
    double eta = beta * beta + (alpha * alpha - a * a) * mu * mu;
    /* R = (r²+a²-a*lambda)² - Delta*(eta+(lambda-a)²).
     * Theta = eta + a²*cos²(theta) - lambda²*cot²(theta).
     * In Mino time the squared u and mu velocities are u^4*R and
     * (1-mu²)*Theta. Both are polynomials in the compact coordinates. */
    double k = eta + (lambda - a) * (lambda - a);
    double c2 = a*a - lambda*lambda - eta;
    /* q² = eta/m² for the positive polar turning root m². */
    double q2 = eta > 0 ? .5*(sqrt(c2*c2 + 4*a*a*eta) - c2) : 0;
    return (BhkConstants){a, lambda, eta, c2, 2*k, -a*a*eta,
                          q2, sqrt(q2+a*a)};
}

static double bhk_radial(const BhkConstants *c, double u)
{
    return 1 + u*u*(c->c2 + u*(c->c3 + u*c->c4));
}

/* Equations in Mino time and units of M. u = 1/r and mu = cos(theta).
 * Differentiating the two squared velocities continues through turns. */
static BhkPoint bhk_rhs(const BhkConstants *c, BhkPoint p)
{
    double u = p.u, mu = p.mu;
    double delta = 1 - 2*u + c->a*c->a*u*u;
    double radial = (1 + c->a*(c->a - c->lambda)*u*u) / delta;
    double time_u = fmax(u, .001);
    double azimuth = -c->lambda/fmax(1 - mu*mu, 1e-15);
    if (c->polar_q2 > 0) {
        /* Factor the polar potential as (m²-mu²)(q²+a² mu²).
         * Integrate the regular remainder of -lambda/sin²(theta);
         * the winding term is recovered from the polar phase at each hit. */
        double q = sqrt(c->polar_q2+c->a*c->a*mu*mu);
        azimuth = -c->lambda*c->a*c->a/(c->polar_qpole*(c->polar_qpole+q));
    }
    return (BhkPoint){
        p.du, u*(c->c2 + u*(1.5*c->c3 + 2*u*c->c4)),
        p.dmu, mu*(c->c2 - 2*c->a*c->a*mu*mu),
        azimuth - c->a*(radial - 1),
        (1/(time_u*time_u) + c->a*c->a)*radial
            + c->a*(c->lambda - c->a*(1 - mu*mu))
    };
}

static BhkPoint bhk_add(BhkPoint p, BhkPoint d, double h)
{
    return (BhkPoint){p.u+h*d.u, p.du+h*d.du, p.mu+h*d.mu,
                       p.dmu+h*d.dmu, p.phi+h*d.phi, p.delay+h*d.delay};
}

static BhkPoint bhk_step(const BhkConstants *c, BhkPoint p, double h)
{
    BhkPoint k1 = bhk_rhs(c, p);
    BhkPoint k2 = bhk_rhs(c, bhk_add(p, k1, .5*h));
    BhkPoint k3 = bhk_rhs(c, bhk_add(p, k2, .5*h));
    BhkPoint k4 = bhk_rhs(c, bhk_add(p, k3, h));
    BhkPoint sum = bhk_add(bhk_add(bhk_add(k1, k2, 2), k3, 2), k4, 1);
    return bhk_add(p, sum, h/6);
}

static double bhk_polar_phase(const BhkConstants *c, BhkPoint p)
{
    if (c->polar_q2 <= 0) return 0;
    double q = sqrt(c->polar_q2+c->a*c->a*p.mu*p.mu);
    return copysign(1.,c->lambda)*
        atan2(fabs(c->lambda)*p.mu/c->polar_qpole,p.dmu/q);
}

/* First minimum of u^4 R. Its sign distinguishes a radial turn from
 * capture for an inward ray launched outside the photon region. */
static double bhk_minimum(const BhkConstants *c)
{
    if (c->c2 >= 0) return INFINITY;
    double b = 3*c->c3;
    double discriminant = b*b - 32*c->c4*c->c2;
    if (discriminant <= 0) return INFINITY;
    return -4*c->c2/(b + sqrt(discriminant));
}

static BhkRay bhk_trace(double a, double mu, double radius, double alpha,
                        double beta, double step_scale)
{
    BhkRay ray = {0};
    BhkConstants c = bhk_constants(a, mu, alpha, beta);
    double horizon_u = 1/(1 + sqrt(1 - a*a));
    double u0 = 1/radius;
    double radial = bhk_radial(&c, u0);
    double minimum = bhk_minimum(&c);
    double margin = fmin(1, bhk_radial(&c, fmin(minimum, horizon_u)));
    if (radial <= 0 || (margin < 0 && minimum <= u0)) {
        ray.closest = -1; /* no inward ray on this atlas */
        return ray;
    }
    ray.margin = (float)margin;
    double stop = horizon_u*(1 - 1e-5);
    double base = step_scale/(1 + hypot(alpha, beta));
    BhkPoint p = {u0, sqrt(radial), mu, beta*sqrt(1 - mu*mu), 0, 0};
    double mino = 0, max_u = u0, phase0 = bhk_polar_phase(&c, p);
    int count = 0;
    for (int i = 0; i < 4096; i++) {
        double h = base;
        /* Resolve coordinate time at the observer and in the emitting volume. */
        if (count < 3 && p.u > .002)
            h = fmin(h, 4*step_scale*p.u/fmax(fabs(p.du), .1));
        /* Resolve the azimuth at polar turns and near the horizon. */
        if (c.polar_q2 <= 0) {
            double sin2 = fmax(1 - p.mu*p.mu, 1e-15);
            h = fmin(h, 3*step_scale*sin2/(fabs(c.lambda) + fabs(p.dmu) + 1e-15));
        }
        if (p.du > 0 && p.u + h*p.du >= stop) {
            h = .5*(stop-p.u)/p.du;
            if (p.u > stop-1e-6) break;
        }
        if (p.du > 0 && p.u > .5*horizon_u)
            h = fmin(h, 4*step_scale*(horizon_u-p.u)/p.du);

        BhkPoint q = bhk_step(&c, p, h);
        if (q.u <= 0 || q.u >= stop) {
            if (q.u <= 0 && margin < 0) {
                double end = h*p.u/(p.u-q.u);
                BhkPoint sky = bhk_step(&c, p, end);
                ray.sky_mu = (float)fmax(-1, fmin(1, sky.mu));
                ray.sky_phi = (float)remainder(sky.phi+phase0-bhk_polar_phase(&c, sky), 2*acos(-1.));
                ray.closest = (float)(1/max_u);
                return ray;
            }
            break;
        }
        if (count < 3 && p.mu != 0 && p.mu*q.mu <= 0) {
            double hit = h*p.mu/(p.mu-q.mu);
            for (int j = 0; j < 3; j++) {
                BhkPoint cross = bhk_step(&c, p, hit);
                hit = fmax(0, fmin(h, hit-cross.mu/cross.dmu));
            }
            BhkPoint cross = bhk_step(&c, p, hit);
            ray.crossing[count][0] = (float)(1/cross.u);
            ray.crossing[count][1] = (float)remainder(cross.phi+phase0-bhk_polar_phase(&c, cross), 2*acos(-1.));
            ray.crossing[count][2] = (float)cross.delay;
            ray.crossing[count][3] = (float)(mino + hit);
            count++;
        }
        max_u = fmax(max_u, q.u);
        mino += h;
        p = q;
    }
    ray.closest = margin >= 0 ? (float)(1/horizon_u) : -1;
    return ray;
}

static double bhk_coordinate(int i)
{
    return 4*sinh(BHK_GRID*(2.*i/(BHK_SIZE-1) - 1));
}

/* Width and height in local gnomonic coordinates of the baked observer. */
static void bhk_shadow_shape(const float *data, double a, double r, double theta,
                             double shape[2])
{
    double si = sin(theta), mu = cos(theta);
    double sigma = r*r + a*a*mu*mu, delta = r*r - 2*r + a*a;
    double area = (r*r+a*a)*(r*r+a*a) - a*a*delta*si*si;
    double lapse = sqrt(sigma*delta/area), omega = 2*a*r/area;
    double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
    for (int y = 0; y < BHK_SIZE-1; y++) for (int x = 0; x < BHK_SIZE-1; x++) {
        const float *p = data + 4*(y*BHK_SIZE+x);
        for (int axis = 0; axis < 2; axis++) {
            const float *q = p + 4*(axis == 0 ? 1 : BHK_SIZE);
            if (p[1] <= 0 || q[1] <= 0 || (p[0] > 0) == (q[0] > 0)) continue;
            double w = p[0]/(p[0]-q[0]);
            double alpha = bhk_coordinate(x), beta = bhk_coordinate(y);
            if (axis == 0) alpha += w*(bhk_coordinate(x+1)-alpha);
            else beta += w*(bhk_coordinate(y+1)-beta);
            double e = lapse/(1+omega*alpha*si);
            double dx = alpha*e*sqrt(sigma/area), dy = beta*e/sqrt(sigma);
            double depth = sqrt(fmax(1-dx*dx-dy*dy, 1e-12));
            lo[0] = fmin(lo[0], dx/depth); hi[0] = fmax(hi[0], dx/depth);
            lo[1] = fmin(lo[1], dy/depth); hi[1] = fmax(hi[1], dy/depth);
        }
    }
    for (int i = 0; i < 2; i++) shape[i] = fmax(0, hi[i]-lo[i]);
}

static double bhk_time(void)
{
#ifdef NCZ_SDL
    return ncz_now();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + 1e-9*t.tv_nsec;
#endif
}

/* Layer-major layout for one RGBA32F array upload.
 *
 * timeout < 0: no wall-clock budget (offline captures and tests bake to
 * completion, so the image never depends on host load). timeout == 0:
 * abort before the first row, regardless of cancel (the forced-failure
 * diagnostic). timeout > 0: interactive budget; the deadline is calibrated
 * once from the mean of the first four rows so a busy host stretches it
 * instead of silently losing the Kerr image. The configured timeout is a
 * floor (never shortened) and the stretch is capped at BHK_TIMEOUT_MAX, so
 * the budget cannot be extended without bound by load.
 * cancel, when non-NULL, is polled once per row with an acquire load so a
 * dismissed saver can stop the bake promptly instead of blocking exit for
 * the remaining rows. The dismiss path stores the flag with release and
 * then pthread_join, which synchronizes with thread exit, so the join
 * cannot return before the worker has observed the flag and returned.
 *
 * Ownership contract (single, consistent rule): on success bhk_bake
 * transfers ownership of the returned atlas buffer to the caller, which
 * frees it exactly once. On every failure path -- allocation failure,
 * forced abort, budget exhaustion or cancellation -- bhk_bake frees the
 * buffer itself and returns NULL, so the caller receives nothing to free
 * and must not free anything. There is no path where both sides free the
 * same buffer (no double-free) and no path where a buffer is abandoned
 * (no leak). Callers treat NULL uniformly as "atlas unavailable" and fall
 * back to the Schwarzschild image; at shutdown the worker's NULL result is
 * joined and the caller's free() of that NULL pointer is a no-op. */
static float *bhk_bake(double a, double mu, double radius, double timeout,
                       double step_scale, const atomic_int *cancel)
{
    double start = bhk_time();
    size_t plane = (size_t)BHK_SIZE*BHK_SIZE*4;
    float *data = malloc(BHK_LAYERS*plane*sizeof(float));
    if (!data) return NULL;
    double coordinates[BHK_SIZE];
    for (int i = 0; i < BHK_SIZE; i++) coordinates[i] = bhk_coordinate(i);
    double deadline = timeout > 0 ? start + timeout : 0;
    for (int y = 0; y < BHK_SIZE; y++) {
        /* Forced abort first: timeout == 0 fails before any row, with or
         * without a cancel flag. Then cancellation, then the budget; all
         * three abort paths free the atlas and return NULL. */
        if (timeout == 0) {
            free(data);
            return NULL;
        }
        if (cancel && atomic_load_explicit(cancel, memory_order_acquire)) {
            free(data);
            return NULL;
        }
        if (deadline > 0 && bhk_time() >= deadline) {
            free(data);
            return NULL;
        }
        for (int x = 0; x < BHK_SIZE; x++) {
            BhkRay ray = bhk_trace(a, mu, radius, coordinates[x], coordinates[y], step_scale);
            size_t i = 4*((size_t)y*BHK_SIZE+x);
            data[i] = ray.margin;
            data[i+1] = ray.closest;
            /* Octahedral encoding keeps the escape direction in two floats. */
            double mu_sky = ray.sky_mu;
            double sin_sky = sqrt(fmax(0,1-mu_sky*mu_sky));
            double sky_x = sin_sky*cos(ray.sky_phi), sky_y = sin_sky*sin(ray.sky_phi);
            double l1 = fabs(sky_x)+fabs(sky_y)+fabs(mu_sky);
            sky_x /= l1;
            sky_y /= l1;
            data[i+2] = (float)(mu_sky >= 0 ? sky_x : copysign(1-fabs(sky_y),sky_x));
            data[i+3] = (float)(mu_sky >= 0 ? sky_y : copysign(1-fabs(sky_x),sky_y));
            for (int layer = 0; layer < 3; layer++)
                for (int channel = 0; channel < 4; channel++)
                    data[(layer+1)*plane+i+channel] = ray.crossing[layer][channel];
        }
        if (y == 3 && timeout > 0) {
            /* Calibrate once from the mean of the first four rows, not a
             * single row, so first-row jitter under load cannot whipsaw the
             * budget. mean is seconds/row; multiplying by the BHK_SIZE row
             * count projects the whole atlas, and the factor 4 covers the
             * shadow rows, whose rays integrate far longer than these cheap
             * edge rows. The configured timeout is a floor (fmax) and the
             * stretch is capped at BHK_TIMEOUT_MAX (fmin), so load can extend
             * the budget but never without bound: a pathological host hits
             * the ceiling, aborts, and takes the documented fallback instead
             * of pushing the deadline out indefinitely. */
            double mean = (bhk_time()-start)/4.;
            double projected = 4.*BHK_SIZE*mean;
            double ceiling = fmax(BHK_TIMEOUT_MAX, timeout);
            deadline = start + fmin(fmax(timeout, projected), ceiling);
        }
    }
    return data;
}
#endif
