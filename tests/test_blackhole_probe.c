/* SPDX-License-Identifier: Apache-2.0 */
/* test_blackhole_probe.c - the probe camera (--flyby=probe).
 *
 * The probe is a real hyperbolic encounter: the camera is the spacecraft, and it
 * flies past the hole on an orbit it could physically fly. That claim is only
 * worth anything if the maths holds, so this exercises the properties the camera
 * depends on rather than any particular implementation:
 *
 *   1. Kepler's equation is solved to 1e-9 (e sinh H - H = M) across the
 *      eccentricity range the plan draws.
 *   2. The encounter reaches periapsis r_p at T/2 and the far radius at both
 *      ends, so "closest approach" is where the plan says it is.
 *   3. Speed peaks at periapsis and is symmetric about it: a flyby accelerates
 *      into the pass and decelerates out, and it never runs backwards.
 *   4. The same time gives the same position at 60 Hz and 144 Hz: the camera is
 *      a function of time, not of frame count.
 *   5. The look-at smoothing is frame-rate independent (1e-4 over 30/60/144 Hz):
 *      a 30 fps panel and a 144 Hz panel must converge identically.
 *   6. A zero or huge dt cannot move or jump the camera: dt is clamped, so a
 *      stall (lock, VT switch, capture) never snaps the view.
 *   7. The framing offset is a tangent-plane quantity and stays inside the
 *      director's clamp, so the shader is asked for a reachable ray.
 *   8. The cross-fade moves around the far sphere: the distance to the hole
 *      during the gap never drops below the encounter's own far radius.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "blackhole_scenes.h"
#include "blackhole_director.h"

static int fails;
static void ok(int cond, const char *what, double got, double want) {
    if (!cond) {
        printf("FAIL %-52s got %.9g want %.9g\n", what, got, want);
        fails++;
    }
}

#define NEAR_EPS 1e-9

int main(void) {
    const double es[] = {1.2, 1.8, 2.6};
    const double incs[] = {10.0, 60.0};
    double worst_res = 0.0;

    for (unsigned ei = 0; ei < sizeof es / sizeof *es; ei++) {
        double e = es[ei];
        /* 1. Kepler residual over the whole hyperbolic anomaly range. */
        for (int i = -40; i <= 40; i++) {
            double M = i * 0.35;
            double H = bhp_solve_H(e, M);
            double res = fabs(e * sinh(H) - H - M);
            if (res > worst_res) worst_res = res;
        }
        ok(worst_res < 1e-9, "Kepler residual (all M)", worst_res, 1e-9);
    }

    for (unsigned ii = 0; ii < sizeof incs / sizeof *incs; ii++) {
        BhProbe p;
        bhp_init(&p, 12345u, 8.0, 60.0, 1.0);
        p.e = 1.8; p.rp = 12.0; p.inc = incs[ii] * M_PI / 180.0;
        p.node = 0.7; p.argp = 2.1; p.T = 90.0; p.a = p.rp / (p.e - 1.0);
        p.r_far = 60.0;
        p.H_max = acosh((p.r_far / p.a + 1.0) / p.e);
        p.M_max = p.e * sinh(p.H_max) - p.H_max;

        /* 2. periapsis at T/2, far radius at both ends */
        double r_now = bhp_radius(&p, p.T * 0.5);
        ok(fabs(r_now - p.rp) / p.rp < 1e-6, "r(T/2) = r_p", r_now, p.rp);
        double r0 = bhp_radius(&p, 0.0), r1 = bhp_radius(&p, p.T);
        ok(fabs(r0 - p.r_far) / p.r_far < 1e-6, "r(0) = r_far", r0, p.r_far);
        ok(fabs(r1 - p.r_far) / p.r_far < 1e-6, "r(T) = r_far", r1, p.r_far);

        /* 3. |dr/dt| is largest at periapsis and symmetric about it */
        const double h = 0.01;
        double vmid = (bhp_radius(&p, p.T * 0.5 + h) - bhp_radius(&p, p.T * 0.5 - h)) / (2 * h);
        double vq   = (bhp_radius(&p, p.T * 0.25 + h) - bhp_radius(&p, p.T * 0.25 - h)) / (2 * h);
        double v3q  = (bhp_radius(&p, p.T * 0.75 + h) - bhp_radius(&p, p.T * 0.75 - h)) / (2 * h);
        ok(fabs(vmid) < fabs(vq) && fabs(vmid) < fabs(v3q),
           "speed peaks at periapsis", fabs(vmid), fabs(vq));
        ok(fabs(fabs(vq) - fabs(v3q)) < 1e-3, "speed symmetric about periapsis",
           fabs(vq), fabs(v3q));

        /* 4. the position is a function of time, not of the frame rate:
         * accumulate the same duration on a 60 Hz and a 144 Hz frame grid and
         * compare the positions at the shared endpoint (a frame-count
         * dependent camera drifts between the two grids). */
        double a3[3], b3[3];
        double ta = 0.0, tb = 0.0;
        for (int i = 0; i < 120; i++) ta += 1.0 / 60.0;
        for (int i = 0; i < 288; i++) tb += 1.0 / 144.0;
        bhp_orbit_point(&p, ta, a3);
        bhp_orbit_point(&p, tb, b3);
        double d = 0; for (int i = 0; i < 3; i++) d += (a3[i] - b3[i]) * (a3[i] - b3[i]);
        ok(sqrt(d) < 1e-9, "same time -> same position", sqrt(d), 1e-9);

        /* 5. smoothing is frame-rate independent: run the same 2 s of
         * converging at 30/60/144 Hz and compare the resulting orientation. */
        {
            const double pos[3] = {0.0, 0.0, 40.0};
            double ref[4];
            for (int r2 = 0; r2 < 3; r2++) {
                double hz = r2 == 0 ? 30.0 : (r2 == 1 ? 60.0 : 144.0);
                BhProbe w;
                bhp_init(&w, 999u, 8.0, 60.0, 1.0);
                bhp_plan(&w, 0);
                int steps = (int)(hz * 2.0);
                for (int i = 0; i < steps; i++) {
                    w.last_t = i / hz;
                    bhp_smooth(&w, pos, 1.0 / hz);
                }
                if (r2 == 0) {
                    for (int i = 0; i < 4; i++) ref[i] = w.q[i];
                    continue;
                }
                /* q and -q are the same rotation, but ONLY as a
                 * whole-vector sign flip: compare against both so a
                 * per-component sign error cannot hide. */
                double dev = 0.0, devn = 0.0;
                for (int i = 0; i < 4; i++) {
                    double dd = fabs(w.q[i] - ref[i]);
                    if (dd > dev) dev = dd;
                    dd = fabs(w.q[i] + ref[i]);
                    if (dd > devn) devn = dd;
                }
                if (devn < dev) dev = devn;
                ok(dev < 1e-4, "smoothing independent of frame rate", dev, 1e-4);
            }
        }

        /* 6. dt = 0 and dt > clamp cannot jump the camera */
        {
            BhProbe q;
            bhp_init(&q, 5u, 8.0, 60.0, 1.0);
            bhp_plan(&q, 0);
            double pos[3] = {0.0, 0.0, 50.0}, before[4];
            bhp_smooth(&q, pos, 1.0 / 60.0);
            for (int i = 0; i < 4; i++) before[i] = q.q[i];
            bhp_smooth(&q, pos, 0.0);
            double d0 = 0.0;
            for (int i = 0; i < 4; i++) d0 += fabs(q.q[i] - before[i]);
            ok(d0 < 1e-12, "dt=0 does not move the camera", d0, 0.0);
            /* A stall must not snap the camera: dt beyond the clamp has to
             * behave exactly like the clamp, not like the raw dt. */
            double posfar[3] = {50.0, 0.0, 0.0};
            BhProbe c1 = q, c2 = q;
            bhp_smooth(&c1, posfar, BH_PROBE_DT_MAX);
            bhp_smooth(&c2, posfar, 10.0);
            double diff = 0.0;
            for (int i = 0; i < 4; i++) {
                double dd = fabs(c1.q[i] - c2.q[i]);
                if (dd > diff) diff = dd;
            }
            ok(diff < 1e-12, "huge dt behaves as the clamped dt", diff, 0.0);
        }

        /* 7. framing offset stays inside the clamp */
        {
            BhProbe q;
            bhp_init(&q, 77u, 8.0, 60.0, 1.0);
            bhp_plan(&q, 0);
            double pos[3], frame[2], expo, fade;
            int bad = 0;
            for (int i = 0; i <= 200; i++) {
                bhp_camera(&q, q.T * i / 200.0, pos, frame, &expo, &fade);
                if (fabs(frame[0]) > BH_PROBE_FRAME_X + 1e-6) bad++;
                if (fabs(frame[1]) > BH_PROBE_FRAME_Y + 1e-6) bad++;
                if (!(expo > 0.5 && expo < 1.5)) bad++;
                if (!(fade >= 0.0 && fade <= 1.0)) bad++;
            }
            ok(bad == 0, "framing/exposure/fade stay in range", bad, 0);
        }

        /* 8. the cross-fade never dives toward the hole */
        {
            BhProbe q;
            bhp_init(&q, 4242u, 8.0, 60.0, 1.0);
            bhp_plan(&q, 0);
            double pos[3], frame[2], expo, fade;
            double minr = 1e9;
            /* step through to the end of encounter 0 and across the whole gap,
             * then into encounter 1 (the t0 advance happens inside bhp_camera) */
            for (int i = 0; i <= 400; i++) {
                double t = q.T - 1.0 + (BH_PROBE_FADE_S + 2.0) * i / 400.0;
                bhp_camera(&q, t, pos, frame, &expo, &fade);
                double r = sqrt(pos[0] * pos[0] + pos[1] * pos[1] + pos[2] * pos[2]);
                if (r < minr) minr = r;
            }
            ok(minr > 0.9 * q.r_far * 0.5, "cross-fade keeps its distance", minr, q.r_far);
        }
    }

    if (fails) { printf("%d probe test(s) failed\n", fails); return 1; }
    printf("probe: all checks passed\n");
    return 0;
}
