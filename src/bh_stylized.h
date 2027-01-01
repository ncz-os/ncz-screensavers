/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_STYLIZED_H
#define BH_STYLIZED_H

#include <math.h>

/* The stylized palette for the cell renderer: the same seeded sub-palette, hue
 * phase and hue drift the ray marcher's palette() draws, sampled where the disk
 * shows. The stop table mirrors paletteStops() in blackhole.frag. */
static const float bh_stylized_stops[6][4][3] = {
    {{.085f,.85f,.10f}, {.085f,.90f,.42f}, {.07f,.95f,.72f}, {.04f,.75f,.98f}},
    {{.62f,.80f,.08f}, {.55f,.95f,.34f}, {.48f,.85f,.66f}, {.52f,.60f,.98f}},
    {{.97f,.95f,.06f}, {.05f,.98f,.32f}, {.10f,.95f,.62f}, {.13f,.80f,.97f}},
    {{.72f,.90f,.06f}, {.78f,.80f,.30f}, {.82f,.70f,.58f}, {.86f,.55f,.96f}},
    {{.42f,.65f,.10f}, {.50f,.95f,.36f}, {.86f,.85f,.62f}, {.92f,.90f,.96f}},
    {{.00f,.90f,.10f}, {.18f,.95f,.40f}, {.55f,.95f,.66f}, {.82f,.90f,.98f}},
};

static inline float bh_fract(float x) { return x - floorf(x); }

/* Linear RGB of palette(t), t from the cool outer gas to the hot rim. */
static inline void bh_stylized_color(int sub, float hue_shift, float t, float rgb[3])
{
    const float (*s)[3] = bh_stylized_stops[sub < 0 ? 0 : sub > 5 ? 5 : sub];
    int i = t < .33f ? 0 : t < .66f ? 1 : 2;
    float k = t < .33f ? t / .33f : t < .66f ? (t - .33f) / .33f : t < .90f ? (t - .66f) / .24f : 1.f;
    float h0 = bh_fract(s[i][0] + hue_shift), h1 = bh_fract(s[i + 1][0] + hue_shift);
    float d = h1 - h0;
    d -= floorf(d + .5f); /* the short way round the hue circle */
    float h = h0 + d * k, sat = s[i][1] + (s[i + 1][1] - s[i][1]) * k, l = s[i][2] + (s[i + 1][2] - s[i][2]) * k;
    float c = (1.f - fabsf(2.f * l - 1.f)) * sat;
    for (int n = 0; n < 3; ++n) {
        float p = fabsf(bh_fract(h + (float[]){0.f, 2.f / 3.f, 1.f / 3.f}[n]) * 6.f - 3.f) - 1.f;
        rgb[n] = l + c * (fminf(1.f, fmaxf(0.f, p)) - .5f);
    }
}

/* Five stops in the form BhVoxelLook.ramp takes (decoded there by pow 2.2),
 * in steps of 1/255 so that a slow drift only rebuilds the ramp now and then. */
static inline void bh_stylized_ramp(int sub, float phase, float rate, float time, float ramp[5][3])
{
    /* The ray marcher reads t from heat plus a radius term, so even its outer
     * disk starts well up the ramp. */
    static const float at[5] = {.40f, .50f, .62f, .75f, .90f};
    for (int i = 0; i < 5; ++i) {
        float rgb[3];
        bh_stylized_color(sub, phase + time * rate, at[i], rgb);
        for (int k = 0; k < 3; ++k) ramp[i][k] = floorf(powf(fmaxf(rgb[k], 0.f), 1.f / 2.2f) * 255.f + .5f) / 255.f;
    }
}

#endif
