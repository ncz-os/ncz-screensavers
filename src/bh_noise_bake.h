/* SPDX-License-Identifier: Apache-2.0 */
/* bh_noise_bake.h - deterministic, tileable noise bake for the Black Hole
 * shader.
 *
 * The Black Hole fragment shader used to evaluate a value-noise function and
 * a four-octave fbm PER PIXEL from a hash of the pixel's integer lattice
 * position (vendor/blackhole/blackhole.frag, hash21/noise/fbm). That cost is
 * paid again for every disk crossing, and the disk's turbulence path calls
 * the fbm nine times per sample.
 *
 * This module bakes the same four octaves ONCE on the CPU into a small
 * tileable texture. The shader then reads the four octaves out of the four
 * channels of a single texture fetch instead of re-hashing the lattice, which
 * removes the per-pixel hash arithmetic from the hot path.
 *
 * Layout: RGBA8 (R = octave 0, the base value noise; G = the four-octave
 * fbm sum; B = octave 1; A = octave 2; octave 3 is folded into G). The texture is generated with GL_REPEAT and
 * mipmaps, so the shader can address it in any UV space it likes.
 *
 * Determinism: the bake depends only on (seed, size, cells). The same seed
 * always produces byte-identical pixels, on every host, with no floating
 * point in the hash. The seed is fixed by the caller, NOT drawn per launch,
 * so the noise field is stable across launches of the same build.
 *
 * Tileability: every octave is a periodic value-noise lattice, so the texture
 * wraps seamlessly in both axes. That matters because the shader samples it
 * with GL_REPEAT over a domain that spans many tiles.
 */
#ifndef BH_NOISE_BAKE_H
#define BH_NOISE_BAKE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Default texture edge in texels. 512 = 2^9, so the mip chain is exact down
 * to 1x1 and GL_LINEAR_MIPMAP_LINEAR stays well behaved. */
#define BH_NOISE_TEX_SIZE 512

/* Default number of lattice cells across the tile for octave 0. Each octave
 * doubles the cell count, so octave 3 has 8x the cells of octave 0. */
#define BH_NOISE_CELLS 64

/* The fixed bake seed. Deliberately constant: the noise field is part of the
 * look, not part of the per-launch randomness. */
#define BH_NOISE_SEED 0x5EED1234u

/* Fill `out` with `size*size` RGBA8 texels for the baked noise field.
 *
 * `size`  must be a power of two in [BH_NOISE_MIN_SIZE, BH_NOISE_MAX_SIZE].
 * `cells` is the octave-0 lattice cell count; each octave doubles it, so
 * `cells * 8` must divide `size` for the field to be exactly tileable.
 *
 * Returns 0 on success and -1 if the arguments are out of range. The output
 * is fully written on success and left untouched on failure.
 *
 * The caller owns the buffer and frees it. */
int bh_noise_bake(uint8_t *out, int size, int cells, uint32_t seed);

#ifdef __cplusplus
}
#endif

#endif /* BH_NOISE_BAKE_H */
