/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_director.h - the "director" camera, the "probe" camera.
 *
 * Director: a seeded, never-cutting sequence of observations. Each chapter is
 * establish (wide and high) -> approach (oblique, closing in) -> reveal (the
 * camera rises out of the disk plane, so the far side of the disk appears
 * over the top) -> dwell (slow drift) -> withdraw. Every shot starts where the
 * previous one ended and eases in and out (smootherstep), so angular speed
 * and acceleration stay bounded. The up vector is the disk normal: no roll.
 * Hold times, heights, azimuth drift and distances are drawn per shot from
 * the launch seed, so chapters do not repeat.
 *
 * Single-hole rays use the Schwarzschild trajectory table.
 */
#ifndef BLACKHOLE_DIRECTOR_H
#define BLACKHOLE_DIRECTOR_H
#include <math.h>
#include <stdint.h>
#include "blackhole_scenes.h"
#include "bh_framing.h"

#define BH_ENH_LENS 1.3f

typedef struct {
    double near_, far_;          /* distance range of the chapter (r_s) */
    uint32_t seed;
    long shot;                   /* index of the current shot */
    double t_shot, dur;          /* start time and length of the current shot */
    double r0, r1, e0, e1, a0, a1; /* start/end distance, elevation (rad), azimuth (rad) */
    double f0x, f0y, f1x, f1y;   /* start/end framing offset (screen units): the hole is not always centered */
} BhDirector;

static double bhd_ease(double x) {
    x = x < 0 ? 0 : x > 1 ? 1 : x;
    return x * x * x * (x * (x * 6 - 15) + 10);
}

/* Parameters of shot k (5-shot chapters), continuing from (r, e, a). */
static void bhd_plan(BhDirector *d, long k, double r, double e, double a) {
    uint32_t sd = d->seed;
    float u1 = bhs_u(sd, k, 21), u2 = bhs_u(sd, k, 22), u3 = bhs_u(sd, k, 23), u4 = bhs_u(sd, k, 24);
    const double deg = M_PI / 180.0, N = d->near_, F = d->far_;
    double dir = bhs_u(sd, k / 5, 25) < 0.5 ? -1 : 1;    /* drift sense per chapter */
    d->r0 = r; d->e0 = e; d->a0 = a;
    d->f0x = d->f1x; d->f0y = d->f1y;
    /* rule-of-thirds style framing: off center on most shots, centered on some */
    d->f1x = (bhs_u(sd, k, 27) < 0.3f) ? 0.0 : (bhs_u(sd, k, 28) < 0.5f ? -1 : 1) * (0.18 + 0.14 * bhs_u(sd, k, 29));
    d->f1y = (bhs_u(sd, k, 30) - 0.5) * 0.2;
    switch (k % 5) {
    case 0: /* establish: wide and high */
        d->dur = 12 + 8 * u1; d->r1 = F * (0.9 + 0.2 * u2); d->e1 = (35 + 25 * u3) * deg; d->a1 = a + dir * (0.7 + 0.5 * u4); break;
    case 1: /* approach: oblique, closing in, sinking toward the plane */
        d->dur = 35 + 25 * u1; d->r1 = N * (1.05 + 0.35 * u2); d->e1 = (6 + 8 * u3) * deg; d->a1 = a + dir * (0.8 + 0.8 * u4); break;
    case 2: /* reveal: rise out of the plane, the far side of the disk arches over */
        d->dur = 20 + 15 * u1; d->r1 = N * (1.1 + 0.4 * u2); d->e1 = (18 + 16 * u3) * deg; d->a1 = a + dir * (0.3 + 0.4 * u4); break;
    case 3: /* dwell: slow drift at a revealing height */
        d->dur = 30 + 30 * u1; d->r1 = N * (1.2 + 0.6 * u2); d->e1 = (8 + 22 * u3) * deg; d->a1 = a + dir * (0.6 + 0.9 * u4); break;
    default: /* withdraw */
        d->dur = 14 + 10 * u1; d->r1 = F * (0.7 + 0.3 * u2); d->e1 = (20 + 25 * u3) * deg; d->a1 = a + dir * (0.6 + 0.4 * u4); break;
    }
    if (d->e1 < 3 * deg) d->e1 = 3 * deg;                /* never exactly edge-on */
}

static void bhd_init(BhDirector *d, uint32_t seed, double near_, double far_) {
    d->seed = seed; d->near_ = near_; d->far_ = far_;
    d->shot = 0; d->t_shot = 0; d->f1x = d->f1y = 0;
    bhd_plan(d, 0, far_ * 1.1, 50 * M_PI / 180, 6.2831853 * bhs_u(seed, 0, 26));
}

/* Start the first shot at `r` r_s instead of far_ * 1.1 (the opening camera).
 * The maintainer finding is that a preset must not open from a super far out
 * zoom; the 25% shadow floor is the rule (src/bh_framing.h, which the engine
 * applies before calling this, with bfw_opening_distance()). Only the first
 * shot's start distance changes: the shot plan, its height and its azimuth
 * are untouched, and the rest of the sequence still withdraws to far_ when
 * its chapter says so. */
static void bhd_open(BhDirector *d, double r) {
    double e = d->e0, a = d->a0;
    /* Never inside the opening floor: the photon sphere is at 1.5 r_s and a
     * static observer cannot sit at or inside the horizon, so a distance
     * under BFW_MIN_OPEN_RS (3.4 r_s) is pinned to it, not to the horizon.
     * The comparison is written `!(r >= floor)` so a NaN also pins to the
     * floor (NaN fails every comparison), matching bfw_opening_distance(). */
    r = !(r >= BFW_MIN_OPEN_RS) ? BFW_MIN_OPEN_RS : r;
    bhd_plan(d, 0, r, e, a);
    d->r0 = r;
    d->f0x = 0.0; d->f0y = 0.0;   /* frame 1 is centred: no additive offset */
}

/* Enhanced single-hole art direction. Scene directors keep their own ranges
 * and timing; this one reaches the reveal during a 30-second still sequence. */
static void bhd_enhanced_init(BhDirector *d, uint32_t seed) {
    bhd_init(d, seed, 10.0, 20.0);
}

/* Camera position at time t (seconds); t must not decrease. */
static void bhd_camera(BhDirector *d, double t, float out[3], float frame[2]) {
    while (t > d->t_shot + d->dur) {
        d->t_shot += d->dur; d->shot++;
        bhd_plan(d, d->shot, d->r1, d->e1, d->a1);
    }
    double x = bhd_ease((t - d->t_shot) / d->dur);
    double r = exp(log(d->r0) + (log(d->r1) - log(d->r0)) * x);   /* distance eases in log space */
    double e = d->e0 + (d->e1 - d->e0) * x, a = d->a0 + (d->a1 - d->a0) * x;
    out[0] = (float)(r * cos(e) * cos(a));
    out[1] = (float)(r * cos(e) * sin(a));
    out[2] = (float)(r * sin(e));
    frame[0] = (float)(d->f0x + (d->f1x - d->f0x) * x);
    frame[1] = (float)(d->f0y + (d->f1y - d->f0y) * x);
}

static void bhd_enhanced_camera(BhDirector *d, double t, float out[3], float frame[2]) {
    bhd_camera(d, t * 4.0, out, frame);
}

/* ---------------------------------------------------------------------------
 * PROBE CAMERA (flyby=probe)
 *
 * A futuristic, perfectly stabilised probe flying a REAL hyperbolic
 * encounter with the hole. This is a new CPU-side path: no existing camera
 * path changes.
 *
 * Trajectory (closed form, no integration). Every encounter is a Kepler
 * hyperbola drawn from the launch seed and the encounter index:
 *
 *   eccentricity e in [1.2, 2.6], periapsis r_p in [10, 22] r_s (never
 *   below 10 r_s: closer than that a Newtonian path looks wrong beside a
 *   ray-traced hole), inclination i in [0, 75] degrees, ascending node and
 *   argument of periapsis uniform in [0, 2pi).
 *
 *   a = r_p / (e - 1)                      (the semi-major axis of the hyperbola)
 *   r_far = clamp(the scene's far distance, 40, 80) r_s
 *   H_max = acosh((r_far / a + 1) / e)     (the hyperbolic anomaly at r_far)
 *   M_max = e sinh(H_max) - H_max         (the mean anomaly at r_far)
 *
 * The mean anomaly sweeps linearly over the encounter,
 * M(t_enc) = -M_max + 2 M_max (t_enc / T), and Kepler's equation for a
 * hyperbola, e sinh H - H = M, is solved by Newton iteration (start
 * H = asinh(M/e), at most 8 iterations, |dH| < 1e-10). The perifocal
 * coordinates are x = a (e - cosh H), y = a sqrt(e^2 - 1) sinh H; rotating by
 * the argument of periapsis, the inclination and the node puts them in
 * world space. The camera starts at r_far, reaches r_p at half the
 * encounter (the speed peaks there, as the vis-viva speed is largest at
 * periapsis) and leaves at r_far again.
 *
 * Time comes ONLY from the clock the saver already hands to the camera
 * code. The position is a pure function of time: identical at any frame
 * rate, never drifting. Between encounters the image cross-fades through
 * black over 6 s (the existing u_fade) and the next encounter starts with
 * new elements.
 *
 * Gimbal: no PID, no lag, no overshoot. The exact look direction is the
 * hole (the origin); the camera orientation is a quaternion smoothed
 * toward the exact one with the frame-rate-independent factor
 * alpha = 1 - exp(-k dt) (k = BH_PROBE_K per second, dt from the same clock, clamped to
 * [0, 0.25] s). The shader always aims along -cam when u_camo.w = 1, so
 * the smoothed look direction is expressed as the director's 2D framing
 * offset - the tangent of the angular deviation along the camera's right/up
 * axes - and no shader change is needed.
 *
 * Exposure: an auto-iris with no GPU readback. The scale is
 * clamp((r / r_ref)^0.6, 0.55, 1.4) with r_ref = 2.5 r_p, smoothed with a
 * 0.7 s time constant (the exp(-dt/tau) form).
 * ------------------------------------------------------------------------- */
#define BH_PROBE_FADE_S  6.0    /* the cross-fade between encounters (s) */
#define BH_PROBE_K       7.0    /* the gimbal smoothing rate (1/s); 4.0 lagged
                                 * 7.3% at periapsis, outside the 4% rule */
#define BH_PROBE_TAU     0.7    /* the auto-iris time constant (s) */
#define BH_PROBE_DT_MAX  0.25   /* the frame-time clamp (s) */
#define BH_PROBE_FRAME_X 0.10   /* the framing clamp; the director composes with
                                 * 0.32, the probe must stay near-centred */
#define BH_PROBE_FRAME_Y 0.06
#define BH_PROBE_HOTSPOT 0      /* the optional look-target drift (off) */

typedef struct {
    uint32_t seed;
    double near_, far_;    /* the scene's distance range (r_s) */
    double tan_half;       /* tan(fov/2): the framing unit (1 / u_radius) */
    long enc;              /* the encounter the camera is in */
    double t0;             /* the time the current encounter started (s) */
    double e, rp, inc, node, argp, T, a, r_far, H_max, M_max;
    double q[4];           /* the smoothed orientation (x, y, z, w) */
    double expo;           /* the smoothed auto-iris scale */
    double last_t;         /* the last time the camera was evaluated (s) */
    int have_t, q_ready, expo_ready;
} BhProbe;

/* Kepler's equation for a hyperbola: e sinh H - H = M, solved by Newton. */
static double bhp_solve_H(double e, double M) {
    double H = asinh(M / e);
    for (int i = 0; i < 8; i++) {
        double f = e * sinh(H) - H - M;
        double df = e * cosh(H) - 1.0;
        if (df == 0.0) break;
        double dH = f / df;
        H -= dH;
        if (fabs(dH) < 1e-10) break;
    }
    return H;
}

/* Draw the elements of encounter k from the launch seed (bhs_u style). */
static void bhp_plan(BhProbe *p, long k) {
    const double deg = M_PI / 180.0;
    p->e    = 1.2 + 1.4 * bhs_u(p->seed, k, 61);   /* the eccentricity */
    p->rp   = 10.0 + 12.0 * bhs_u(p->seed, k, 62);   /* the periapsis (r_s): closer
                                                    * passes read bigger and move
                                                    * more within the 5-25% band */
    p->inc  = 75.0 * deg * bhs_u(p->seed, k, 63);  /* the inclination */
    p->node = 2.0 * M_PI * bhs_u(p->seed, k, 64);  /* the ascending node */
    p->argp = 2.0 * M_PI * bhs_u(p->seed, k, 65);  /* the argument of periapsis */
    p->T    = 70.0 + 40.0 * bhs_u(p->seed, k, 66); /* the encounter duration (s) */
    p->a    = p->rp / (p->e - 1.0);
    double rf = p->far_ < 40.0 ? 40.0 : (p->far_ > 80.0 ? 80.0 : p->far_);
    p->r_far = rf;
    p->H_max = acosh((p->r_far / p->a + 1.0) / p->e);
    p->M_max = p->e * sinh(p->H_max) - p->H_max;
}

/* The probe's position at encounter time t_enc (s from the encounter's
 * start) and its distance from the hole. */
static void bhp_orbit_point(const BhProbe *p, double t_enc, double out[3]) {
    double u = t_enc / p->T;
    if (u < 0.0) u = 0.0; else if (u > 1.0) u = 1.0;
    double M = -p->M_max + 2.0 * p->M_max * u;
    double H = bhp_solve_H(p->e, M);
    double x = p->a * (p->e - cosh(H));
    double y = p->a * sqrt(p->e * p->e - 1.0) * sinh(H);
    double cw = cos(p->argp), sw = sin(p->argp);
    double X = x * cw - y * sw, Y = x * sw + y * cw;   /* the argument of periapsis */
    double ci = cos(p->inc), si = sin(p->inc);
    double cn = cos(p->node), sn = sin(p->node);
    out[0] = X * cn - Y * ci * sn;
    out[1] = X * sn + Y * ci * cn;
    out[2] = Y * si;
}
static double bhp_radius(const BhProbe *p, double t_enc) {
    double q[3];
    bhp_orbit_point(p, t_enc, q);
    return sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
}

/* The camera basis at pos: the forward direction (at the hole), the right
 * axis and the up axis (the world's +Z is the up reference, as the
 * director's camera uses). */
static void bhp_basis(const double pos[3], double f[3], double right[3], double up[3]) {
    double r = sqrt(pos[0] * pos[0] + pos[1] * pos[1] + pos[2] * pos[2]);
    if (r < 1e-9) { f[0] = 0.0; f[1] = 0.0; f[2] = -1.0; }
    else { f[0] = -pos[0] / r; f[1] = -pos[1] / r; f[2] = -pos[2] / r; }
    double ur[3] = { 0.0, 0.0, 1.0 };
    if (fabs(f[2]) > 0.999) { ur[0] = 0.0; ur[1] = 1.0; ur[2] = 0.0; }
    double cr[3] = { f[1] * ur[2] - f[2] * ur[1],
                     f[2] * ur[0] - f[0] * ur[2],
                     f[0] * ur[1] - f[1] * ur[0] };
    double cl = sqrt(cr[0] * cr[0] + cr[1] * cr[1] + cr[2] * cr[2]);
    if (cl < 1e-9) { cr[0] = 1.0; cr[1] = 0.0; cr[2] = 0.0; cl = 1.0; }
    right[0] = cr[0] / cl; right[1] = cr[1] / cl; right[2] = cr[2] / cl;
    up[0] = right[1] * f[2] - right[2] * f[1];
    up[1] = right[2] * f[0] - right[0] * f[2];
    up[2] = right[0] * f[1] - right[1] * f[0];
}

/* The orientation quaternion (x, y, z, w) of a camera at pos that looks at
 * tgt with the world's +Z up. */
static void bhp_q_look_at(double q[4], const double pos[3], const double tgt[3]) {
    double d[3] = { tgt[0] - pos[0], tgt[1] - pos[1], tgt[2] - pos[2] };
    double r = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    double f[3], right[3], up[3];
    if (r < 1e-9) { f[0] = 0.0; f[1] = 0.0; f[2] = -1.0; }
    else { f[0] = d[0] / r; f[1] = d[1] / r; f[2] = d[2] / r; }
    double ur[3] = { 0.0, 0.0, 1.0 };
    if (fabs(f[2]) > 0.999) { ur[0] = 0.0; ur[1] = 1.0; ur[2] = 0.0; }
    double cr[3] = { f[1] * ur[2] - f[2] * ur[1],
                     f[2] * ur[0] - f[0] * ur[2],
                     f[0] * ur[1] - f[1] * ur[0] };
    double cl = sqrt(cr[0] * cr[0] + cr[1] * cr[1] + cr[2] * cr[2]);
    if (cl < 1e-9) { cr[0] = 1.0; cr[1] = 0.0; cr[2] = 0.0; cl = 1.0; }
    right[0] = cr[0] / cl; right[1] = cr[1] / cl; right[2] = cr[2] / cl;
    up[0] = right[1] * f[2] - right[2] * f[1];
    up[1] = right[2] * f[0] - right[0] * f[2];
    up[2] = right[0] * f[1] - right[1] * f[0];
    /* The camera frame: X = right, Y = up, Z = back (= -forward). */
    double m00 = right[0], m01 = up[0], m02 = -f[0];
    double m10 = right[1], m11 = up[1], m12 = -f[1];
    double m20 = right[2], m21 = up[2], m22 = -f[2];
    double tr = m00 + m11 + m22;
    if (tr > 0.0) {
        double s = sqrt(tr + 1.0) * 2.0;
        q[3] = 0.25 * s; q[0] = (m21 - m12) / s; q[1] = (m02 - m20) / s; q[2] = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
        double s = sqrt(1.0 + m00 - m11 - m22) * 2.0;
        q[3] = (m21 - m12) / s; q[0] = 0.25 * s; q[1] = (m01 + m10) / s; q[2] = (m02 + m20) / s;
    } else if (m11 > m22) {
        double s = sqrt(1.0 + m11 - m00 - m22) * 2.0;
        q[3] = (m02 - m20) / s; q[0] = (m01 + m10) / s; q[1] = 0.25 * s; q[2] = (m12 + m21) / s;
    } else {
        double s = sqrt(1.0 + m22 - m00 - m11) * 2.0;
        q[3] = (m10 - m01) / s; q[0] = (m02 + m20) / s; q[1] = (m12 + m21) / s; q[2] = 0.25 * s;
    }
    double n = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (n > 1e-12) for (int i = 0; i < 4; i++) q[i] /= n;
}

/* The shortest-arc blend of two unit quaternions (s in [0, 1]). */
static void bhp_q_slerp(double q[4], const double t[4], double s) {
    double d = q[0] * t[0] + q[1] * t[1] + q[2] * t[2] + q[3] * t[3];
    double u[4] = { t[0], t[1], t[2], t[3] };
    if (d < 0.0) { d = -d; for (int i = 0; i < 4; i++) u[i] = -u[i]; }
    if (d > 0.9999995) {                 /* nearly parallel: a straight blend */
        double n = 0.0;
        for (int i = 0; i < 4; i++) { q[i] = q[i] * (1.0 - s) + u[i] * s; n += q[i] * q[i]; }
        n = sqrt(n);
        if (n > 1e-12) for (int i = 0; i < 4; i++) q[i] /= n;
        return;
    }
    double th0 = acos(d), th = th0 * s;
    double s0 = sin(th0 - th) / sin(th0), s1 = sin(th) / sin(th0);
    for (int i = 0; i < 4; i++) q[i] = q[i] * s0 + u[i] * s1;
}

/* Interpolate two positions on a sphere about the origin: direction slerped,
 * radius lerped. Used for the gap between encounters so the camera never cuts
 * through the hole's neighbourhood while the picture is still partly lit. */
static void bhp_slerp_dir(const double a[3], const double b[3], double s, double out[3]) {
    double ra = sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    double rb = sqrt(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
    double ua[3], ub[3];
    if (ra < 1e-9 || rb < 1e-9) { for (int i = 0; i < 3; i++) out[i] = 0.0; return; }
    for (int i = 0; i < 3; i++) { ua[i] = a[i] / ra; ub[i] = b[i] / rb; }
    double d = ua[0] * ub[0] + ua[1] * ub[1] + ua[2] * ub[2];
    if (d > 1.0) d = 1.0; else if (d < -1.0) d = -1.0;
    double th = acos(d), r = ra * (1.0 - s) + rb * s;
    if (d < -0.999999) {
        /* Antipodal: the great circle is not unique and the plain blend
         * collapses to the origin at s ~ 0.5 (w0, w1 both blow up and the
         * sum cancels). Take the stable path ua -> m -> ub through a
         * perpendicular axis m instead: every output stays on the sphere of
         * the lerped radius, and the endpoints are preserved. */
        double m[3] = { -ua[1], ua[0], 0.0 };
        double mn = sqrt(m[0] * m[0] + m[1] * m[1]);
        if (mn < 1e-9) { m[0] = 1.0; m[1] = 0.0; m[2] = 0.0; }
        else { m[0] /= mn; m[1] /= mn; }
        const double half_pi = 1.5707963267948966;
        if (s < 0.5) {
            double ang = 2.0 * s * half_pi, c = cos(ang), sn = sin(ang);
            for (int i = 0; i < 3; i++) out[i] = (ua[i] * c + m[i] * sn) * r;
        } else {
            double ang = (2.0 * s - 1.0) * half_pi, c = cos(ang), sn = sin(ang);
            for (int i = 0; i < 3; i++) out[i] = (m[i] * c + ub[i] * sn) * r;
        }
        return;
    }
    double w0, w1;
    if (th < 1e-6) { w0 = 1.0 - s; w1 = s; }
    else { w0 = sin((1.0 - s) * th) / sin(th); w1 = sin(s * th) / sin(th); }
    double n = 0.0;
    for (int i = 0; i < 3; i++) { out[i] = ua[i] * w0 + ub[i] * w1; n += out[i] * out[i]; }
    n = sqrt(n);
    if (n > 1e-12) for (int i = 0; i < 3; i++) out[i] = out[i] / n * r;
}

/* Rotate a vector by a unit quaternion. */
static void bhp_q_rotate(const double q[4], const double v[3], double out[3]) {
    double x = q[0], y = q[1], z = q[2], w = q[3];
    double tx = 2.0 * (y * v[2] - z * v[1]);
    double ty = 2.0 * (z * v[0] - x * v[2]);
    double tz = 2.0 * (x * v[1] - y * v[0]);
    out[0] = v[0] + w * tx + (y * tz - z * ty);
    out[1] = v[1] + w * ty + (z * tx - x * tz);
    out[2] = v[2] + w * tz + (x * ty - y * tx);
}

static void bhp_init(BhProbe *p, uint32_t seed, double near_, double far_, double tan_half) {
    memset(p, 0, sizeof *p);
    p->seed = seed;
    p->near_ = near_;
    p->far_ = far_;
    p->tan_half = tan_half > 1e-3 ? tan_half : 1.0;
    p->enc = 0;
    p->t0 = 0.0;
    bhp_plan(p, 0);
    p->expo = 1.0;
}

/* Smooth the camera orientation toward the exact look-at of pos (the hole,
 * or the drifting hotspot when the optional drift is enabled). The factor is
 * alpha = 1 - exp(-k dt), so the result does not depend on the frame rate;
 * dt is clamped, so a long stall cannot jump the camera. */
static void bhp_smooth(BhProbe *p, const double pos[3], double dt) {
    /* Clamp here as well as in bhp_camera: the smoothing is the stateful part,
     * so a caller that hands it a raw frame time (a stall, a VT switch, a long
     * capture) must not be able to snap the camera across the sky. */
    if (dt < 0.0) dt = 0.0;
    if (dt > BH_PROBE_DT_MAX) dt = BH_PROBE_DT_MAX;
    double tgt[3] = { 0.0, 0.0, 0.0 };
#if BH_PROBE_HOTSPOT
    /* Optional (off by default): the look target drifts toward a disk
     * hotspot and back; the slerp absorbs the drift. */
    double u = p->T > 0.0 ? (p->last_t - p->t0) / p->T : 0.0;
    if (u < 0.0) u = 0.0; else if (u > 1.0) u = 1.0;
    double hp = 2.2 * p->rp * sin(M_PI * u);
    tgt[0] = hp * cos(p->node);
    tgt[1] = hp * sin(p->node);
    tgt[2] = 0.0;
#endif
    double qe[4];
    bhp_q_look_at(qe, pos, tgt);
    if (!p->q_ready) {
        for (int i = 0; i < 4; i++) p->q[i] = qe[i];
        p->q_ready = 1;
        return;
    }
    double alpha = 1.0 - exp(-BH_PROBE_K * dt);
    if (alpha > 0.0) bhp_q_slerp(p->q, qe, alpha);
}

/* The probe camera at time t (s, the clock the saver passes in). Fills the
 * eye position, the framing offset (the smoothed look direction), the
 * auto-iris exposure scale and the cross-fade factor. */
static void bhp_camera(BhProbe *p, double t, double out[3], double frame[2],
                       double *expo_scale, double *fade) {
    /* Advance to the encounter that contains t. The boundaries are a pure
     * function of the seed, so the camera never drifts. */
    while (t >= p->t0 + p->T + BH_PROBE_FADE_S) {
        p->t0 += p->T + BH_PROBE_FADE_S;
        p->enc++;
        bhp_plan(p, p->enc);
    }
    double dt = 0.0;
    if (p->have_t) { dt = t - p->last_t; if (dt < 0.0) dt = 0.0; }
    p->last_t = t;
    p->have_t = 1;
    if (dt > BH_PROBE_DT_MAX) dt = BH_PROBE_DT_MAX;

    double t_end = p->t0 + p->T;
    *fade = 1.0;
    if (t > t_end) {
        /* The gap between encounters: the camera crosses over to the next
         * encounter while the image fades through black. */
        double u = (t - t_end) / BH_PROBE_FADE_S;
        if (u > 1.0) u = 1.0;
        double pend[3], pnext[3];
        bhp_orbit_point(p, p->T, pend);
        BhProbe nx = *p;
        bhp_plan(&nx, p->enc + 1);
        bhp_orbit_point(&nx, 0.0, pnext);
        double s = u * u * (3.0 - 2.0 * u);
        /* Cross over on the far sphere, not through it: a straight line between
         * two far points passes close to the hole, and it does so while the
         * image is only part way to black. Interpolating the direction at
         * constant radius keeps the camera at the safe distance all the way. */
        bhp_slerp_dir(pend, pnext, s, out);
        double v = 2.0 * u - 1.0;
        *fade = v * v;
    } else {
        bhp_orbit_point(p, t - p->t0, out);
    }

    /* Auto-iris: the scale follows the distance to the hole, smoothed with a
     * 0.7 s time constant. */
    double r = sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    double rref = p->rp * 2.5;
    double target = pow(r / rref, 0.6);
    if (target < 0.55) target = 0.55; else if (target > 1.4) target = 1.4;
    if (p->expo_ready) {
        double a = 1.0 - exp(-dt / BH_PROBE_TAU);
        p->expo += (target - p->expo) * a;
    } else {
        p->expo = target;
        p->expo_ready = 1;
    }
    *expo_scale = p->expo;

    /* Gimbal: smooth the orientation toward the exact look-at. */
    bhp_smooth(p, out, dt);

    /* The shader always aims along -cam when u_camo.w = 1, so the smoothed
     * look direction is expressed as the framing offset: the angular
     * deviation projected on the camera's right/up axes, divided by
     * tan(fov/2) and clamped to the range the director uses. */
    double f[3], right[3], up[3], fw[3] = { 0.0, 0.0, -1.0 }, fs[3];
    bhp_basis(out, f, right, up);
    bhp_q_rotate(p->q, fw, fs);
    double c = fs[0] * f[0] + fs[1] * f[1] + fs[2] * f[2];
    double a = fs[0] * right[0] + fs[1] * right[1] + fs[2] * right[2];
    double b = fs[0] * up[0] + fs[1] * up[1] + fs[2] * up[2];
    double dx = atan2(a, c), dy = atan2(b, c);
    /* The shader builds each ray as normalize(toWorld(vx, vec3(p.x, p.y, 1)))
     * with p = screen / resolution.y / u_radius + u_drift, so p is already a
     * TANGENT-PLANE coordinate: an offset of tan(angle), not angle divided by
     * tan(fov/2). Dividing by tan_half made the correction wrong by tan(th) and
     * scaled it in the wrong unit.
     *
     * Sign: u_drift is added to the ray's tangent-plane coordinate, so rotating
     * every ray one way makes the subject appear to move the other way: a look
     * that has turned right (+) puts the hole LEFT of centre and therefore needs
     * a POSITIVE drift. The capture under tools/bh-evidence confirms it. */
    double ox = tan(dx), oy = tan(dy);
    if (ox > BH_PROBE_FRAME_X) ox = BH_PROBE_FRAME_X;
    else if (ox < -BH_PROBE_FRAME_X) ox = -BH_PROBE_FRAME_X;
    if (oy > BH_PROBE_FRAME_Y) oy = BH_PROBE_FRAME_Y;
    else if (oy < -BH_PROBE_FRAME_Y) oy = -BH_PROBE_FRAME_Y;
    frame[0] = (float)ox;
    frame[1] = (float)oy;
}
#endif
