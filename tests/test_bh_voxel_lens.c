/* SPDX-License-Identifier: Apache-2.0 */
/* The geodesic tables of the cell renderer (bvp_lens_table) against what
 * Schwarzschild light paths are known to do: straight lines far from the
 * hole, the critical impact parameter for light that circles it, the weak
 * field deflection 2 r_s / b, and the logarithmic divergence at the ring. */
#include "bh_voxel_points.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
#define CRITICAL 2.598076211353316

static double radius_of(int row)
{
    return 1.02 * pow(64. / 1.02, (double)row / (BVP_LENS_ROWS - 1));
}

int main(void)
{
    enum { NP = BVP_LENS_COLUMNS, NR = BVP_LENS_ROWS };
    float *table = malloc(sizeof(float) * 4 * NR * NP);
    float deflection[2 * BVP_DEFLECTION_SIZE];
    CHECK(table && bvp_lens_table(table, deflection) == 0);
    const double psi_step = 3. * M_PI / (NP - 1);

    for (int i = 0; i < NR * NP; ++i) {
        const float *cell = table + 4 * i;
        CHECK(isfinite(cell[0]) && isfinite(cell[1]) && isfinite(cell[2]));
        CHECK(cell[0] >= 0.f && cell[1] >= -1.f && cell[1] <= 1.f && cell[2] >= 0.f && cell[2] <= 10.f);
    }

    /* Far out and across the line of sight the path is nearly straight:
     * b = r sin(psi), a little more for the bending. */
    for (int row = NR - 6; row < NR; ++row) {
        double r = radius_of(row);
        for (int c = NP / 12; c <= NP / 4; ++c) { /* psi from 45 to 135 degrees */
            double psi = c * psi_step, flat = r * sin(psi), b = table[((size_t)row * NP + c) * 4];
            CHECK(b > flat * .97 && b < flat * 1.12 + 1.5);
        }
    }
    /* A source straight in front of the hole is seen along b = 0. */
    for (int row = 4; row < NR; ++row) CHECK(table[(size_t)row * NP * 4] < .05f * (float)radius_of(row) + .05f);

    /* Light that goes around the back (more than 1.5 turns of pi) left close
     * to the critical impact parameter, from either side, at every radius
     * outside the photon sphere. */
    for (int row = 0; row < NR; ++row) {
        double r = radius_of(row);
        if (r < 1.6) continue;
        for (int c = (int)(2.5 * M_PI / psi_step); c < NP; ++c) {
            double b = table[((size_t)row * NP + c) * 4];
            CHECK(fabs(b - CRITICAL) < .06 * CRITICAL);
        }
        /* and b falls toward it as the turn grows past half a circle */
        int half = (int)(1.2 * M_PI / psi_step), late = (int)(2.2 * M_PI / psi_step);
        CHECK(table[((size_t)row * NP + half) * 4] >= table[((size_t)row * NP + late) * 4] - 1e-3f);
    }

    /* The emission angle: straight out toward the camera in front, and
     * tangential or inward for light that has to turn around the hole. */
    {
        int row = NR / 2;
        CHECK(table[((size_t)row * NP) * 4 + 1] > .99f);
        CHECK(table[((size_t)row * NP + (int)(1.9 * M_PI / psi_step)) * 4 + 1] < .5f);
    }

    /* Deflection of light from infinity. Weak field: 2 r_s / b. */
    const double x0 = -9.2, x1 = 6.9;
    for (int i = BVP_DEFLECTION_SIZE - 40; i < BVP_DEFLECTION_SIZE; ++i) {
        double b = CRITICAL + exp(x0 + (x1 - x0) * i / (BVP_DEFLECTION_SIZE - 1));
        CHECK(fabs(deflection[2 * i] * b / 2. - 1.) < .06);
    }
    /* It only grows inward, and passes a full turn before the ring. */
    for (int i = 1; i < BVP_DEFLECTION_SIZE; ++i) CHECK(deflection[2 * i] <= deflection[2 * (i - 1)] + 1e-4f);
    CHECK(deflection[0] > 2. * M_PI);
    /* Strong field: the deflection grows by one for each factor e in
     * b - b_crit (Darwin's logarithm). */
    {
        int a = 8, b = 40;
        double dx = (x1 - x0) * (b - a) / (BVP_DEFLECTION_SIZE - 1);
        double slope = (deflection[2 * a] - deflection[2 * b]) / dx;
        CHECK(slope > .9 && slope < 1.1);
    }
    /* A known middle value: b = 5 r_s bends light by about 0.55 rad
     * (2/b + 15 pi/16 / b^2 = 0.518 to second order, more exactly). */
    {
        double x = log(5. - CRITICAL);
        int i = (int)((x - x0) / (x1 - x0) * (BVP_DEFLECTION_SIZE - 1) + .5);
        CHECK(deflection[2 * i] > .50 && deflection[2 * i] < .62);
    }
    free(table);
    puts("bh-voxel-lens: ok");
    return 0;
}
