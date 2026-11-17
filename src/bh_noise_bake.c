/* SPDX-License-Identifier: Apache-2.0 */
/* bh_noise_bake.c - see bh_noise_bake.h.
 *
 * The bake reproduces the shader's value noise as a periodic lattice:
 *
 *   value(p) = mix(mix(h00,h10,fx), mix(h01,h11,fx), fy)
 *   fx = smoothstep(fract(px)), fy = smoothstep(fract(py))
 *
 * with the smoothstep fade the shader uses (f*f*(3-2*f)). The differences
 * from the shader's own hash21/noise/fbm are deliberate and bounded:
 *
 *   1. The lattice is PERIODIC with `cells` cells across the tile, so the
 *      texture repeats seamlessly. The shader's lattice is aperiodic.
 *   2. The lattice hashes come from an integer mix, not from the shader's
 *      float fract() hash, so the PATTERN differs while the statistics
 *      (value range, octave balance, spectral slope) are the same.
 *   3. The fbm's octave ratio is exactly 2 here, not the shader's 2.03.
 *      A ratio of 2 is what makes the tile exactly periodic: octave k
 *      spans 2^k * cells lattice cells across the same tile, and every
 *      octave therefore shares the tile's period. The shader's 2.03 makes
 *      the octaves mutually incommensurate, which no integer lattice can
 *      express. The difference in the rate the fine octaves tighten is
 *      1.5 percent per octave; the octave GAINS are unchanged, so the
 *      amplitude spectrum -- which is what the disk's contrast and
 *      filament scale read -- is identical.
 *
 * The fbm SUM is baked into one channel rather than summed in the shader,
 * so one texture fetch replaces the shader's sixteen hash evaluations.
 */
#include "bh_noise_bake.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define BH_NOISE_MIN_SIZE 16
#define BH_NOISE_MAX_SIZE 4096
#define BH_NOISE_MAX_CELLS 1024
#define BH_NOISE_OCTAVES 4

/* The shader's fbm gains: 0.5, 0.25, 0.125, 0.0625. */
static const float BH_NOISE_GAIN[BH_NOISE_OCTAVES] = {0.5f, 0.25f, 0.125f, 0.0625f};

/* Integer hash: a 64-bit mix of the lattice coordinates and the seed.
 * Pure integer arithmetic, so the result is identical on every host and
 * every compiler. Returns a value in [0, 2^24). */
static uint32_t bh_noise_hash(uint32_t x, uint32_t y, uint32_t seed) {
    uint64_t h = (uint64_t)x * 0x9E3779B97F4A7C15ull;
    h ^= (uint64_t)y * 0xBF58476D1CE4E5B9ull;
    h ^= (uint64_t)seed * 0x94D049BB133111EBull;
    h ^= h >> 30;
    h *= 0xBF58476D1CE4E5B9ull;
    h ^= h >> 27;
    h *= 0x94D049BB133111EBull;
    h ^= h >> 31;
    return (uint32_t)((h >> 40) & 0xFFFFFFu); /* 24 bits */
}

/* The shader's fade: f*f*(3-2*f). */
static float bh_noise_fade(float f) { return f * f * (3.0f - 2.0f * f); }

/* The lattice of one octave: `cells` x `cells` values in [0,1), periodic.
 * Precomputed once per octave so the per-texel work is a lookup, not a
 * hash. */
static float *bh_noise_lattice(int cells, uint32_t seed) {
    float *lat = (float *)malloc((size_t)cells * (size_t)cells * sizeof(float));
    if (!lat) return NULL;
    for (int y = 0; y < cells; y++)
        for (int x = 0; x < cells; x++)
            lat[(size_t)y * (size_t)cells + (size_t)x] =
                (float)bh_noise_hash((uint32_t)x, (uint32_t)y, seed) / 16777216.0f;
    return lat;
}

/* One octave of periodic value noise, sampled at texel (tx,ty) of a
 * `size`x`size` tile whose lattice has `cells` cells across.
 *
 * The tile covers exactly `cells` lattice cells, so texel 0 and texel
 * `size` are the same lattice point: the field wraps without a seam. */
static float bh_noise_octave(const float *lat, int cells, int size, int tx, int ty) {
    /* Texel centre in lattice coordinates. */
    float px = (float)tx * (float)cells / (float)size;
    float py = (float)ty * (float)cells / (float)size;
    int ix = (int)px;
    int iy = (int)py;
    float fx = bh_noise_fade(px - (float)ix);
    float fy = bh_noise_fade(py - (float)iy);
    int ix1 = ix + 1, iy1 = iy + 1;
    if (ix1 >= cells) ix1 = 0;
    if (iy1 >= cells) iy1 = 0;
    float h00 = lat[(size_t)iy * (size_t)cells + (size_t)ix];
    float h10 = lat[(size_t)iy * (size_t)cells + (size_t)ix1];
    float h01 = lat[(size_t)iy1 * (size_t)cells + (size_t)ix];
    float h11 = lat[(size_t)iy1 * (size_t)cells + (size_t)ix1];
    float vx0 = h00 + (h10 - h00) * fx;
    float vx1 = h01 + (h11 - h01) * fx;
    return vx0 + (vx1 - vx0) * fy;
}

/* Quantise a float to a byte, with a triangular-PDF dither of one LSB.
 *
 * The dither trades a little added noise for the removal of the banding an
 * 8-bit quantisation would otherwise leave in the smooth parts of the
 * field. The dither is deterministic (it comes from the same integer hash),
 * so the bake stays reproducible.
 *
 * The value is clamped, so a NaN (which compares false against
 * everything) lands on 0 rather than wrapping. */
static uint8_t bh_noise_byte(float v, uint32_t dx, uint32_t dy) {
    /* Two independent uniform values in [0,1) -> their difference is
     * triangular on [-1,1]. Scaled to ONE LSB (1/255 of the range), which
     * is what breaks the quantisation steps without touching the field. */
    float a = (float)bh_noise_hash(dx, dy, 0xD1B54A32u) / 16777216.0f;
    float b = (float)bh_noise_hash(dx, dy, 0x9E3779B9u) / 16777216.0f;
    v += (a - b) * (1.0f / 255.0f);
    if (!(v > 0.0f)) return 0;
    if (v >= 1.0f) return 255;
    int b8 = (int)(v * 255.0f + 0.5f);
    if (b8 < 0) b8 = 0;
    if (b8 > 255) b8 = 255;
    return (uint8_t)b8;
}

int bh_noise_bake(uint8_t *out, int size, int cells, uint32_t seed) {
    if (!out || size < BH_NOISE_MIN_SIZE || size > BH_NOISE_MAX_SIZE) return -1;
    if (cells < 1 || cells > BH_NOISE_MAX_CELLS) return -1;
    /* Power of two: the mip chain must halve exactly down to 1x1. */
    if (size & (size - 1)) return -1;
    /* Octave 3 spans 8 * cells lattice cells across the tile; the tile must
     * hold a whole number of them so every octave shares the tile's
     * period exactly. */
    int finest = cells << (BH_NOISE_OCTAVES - 1);
    if (finest > size) return -1;
    if (size % finest != 0) return -1;

    float *lat[BH_NOISE_OCTAVES] = {NULL, NULL, NULL, NULL};
    for (int o = 0; o < BH_NOISE_OCTAVES; o++) {
        int c = cells << o;
        /* A different seed per octave keeps the octaves from correlating
         * (the shader's per-octave lattice offset does the same job). */
        lat[o] = bh_noise_lattice(c, seed + (uint32_t)o * 0x9E3779B9u);
        if (!lat[o]) {
            for (int k = 0; k < o; k++) free(lat[k]);
            return -1;
        }
    }

    /* Channel layout (see bh_noise_bake.h):
     *   R = the base value-noise octave, period `cells` base units.
     *   G = the four-octave fbm SUM, period `cells` base units.
     *   B = the base octave at twice the frequency (period cells/2).
     *   A = the base octave at four times the frequency (period cells/4).
     * The fbm sum's octave 0 uses the same lattice as R, so the two
     * channels agree where they overlap. */
    for (int ty = 0; ty < size; ty++) {
        for (int tx = 0; tx < size; tx++) {
            uint8_t *px = out + ((size_t)ty * (size_t)size + (size_t)tx) * 4u;
            uint32_t dx = (uint32_t)tx, dy = (uint32_t)ty;

            float n0 = bh_noise_octave(lat[0], cells, size, tx, ty);
            float sum = BH_NOISE_GAIN[0] * n0;
            for (int o = 1; o < BH_NOISE_OCTAVES; o++) {
                int c = cells << o;
                sum += BH_NOISE_GAIN[o] * bh_noise_octave(lat[o], c, size, tx, ty);
            }
            px[0] = bh_noise_byte(n0, dx, dy);
            px[1] = bh_noise_byte(sum, dx, dy);
            px[2] = bh_noise_byte(bh_noise_octave(lat[1], cells << 1, size, tx, ty), dx, dy);
            px[3] = bh_noise_byte(bh_noise_octave(lat[2], cells << 2, size, tx, ty), dx, dy);
        }
    }

    for (int o = 0; o < BH_NOISE_OCTAVES; o++) free(lat[o]);
    return 0;
}
