/* SPDX-License-Identifier: Apache-2.0 */
/* bh_atlas.h - the shared tiled 2D atlas of cubic slices.
 *
 * A 3D grid of n^3 cells does not fit a 2D texture, so the grid is stored as
 * n slices of n x n texels, tiled row-major into a (n*sq) x (n*sq) atlas with
 * sq = ceil(sqrt(n)). Slice z lives at tile row z/sq, column z%sq; a texel
 * inside tile (r, c) is grid cell (c*n + (px mod n), r*n + (py mod n)).
 *
 * This is the layout the magmasimplex 3D tier (TIER_HIGH_3D) simulates on and
 * the voxel path (src/bh_vox.[ch]) fills by additive point splats. It lives
 * here once so both use one geometry: the same tile maths, the same texture
 * parameters, and the same ping-pong framebuffer pair.
 *
 * The helpers are pure layout plus GL resource management. The shaders that
 * read or write an atlas stay with their owners; they take the geometry from
 * these functions (bhatlas_tile, bhatlas_texel, ...) and the uniform values
 * bhatlas_size/bhatlas_slices/bhatlas_grid_n return.
 */
#ifndef BH_ATLAS_H
#define BH_ATLAS_H

#include <GLES3/gl3.h>

/* sq = ceil(sqrt(n)); the atlas is (n*sq) x (n*sq) texels. */
int bhatlas_sq(int n);
int bhatlas_dim(int n);
/* Tile row and column of slice z (both in 0 .. sq-1). */
void bhatlas_tile(int n, int z, int *row, int *col);
/* Atlas texel of grid cell (x, y, z), each in 0 .. n-1. Returns the linear
 * texel index in row-major order, or -1 for an out-of-range cell. */
int bhatlas_texel(int n, int x, int y, int z);

/* One ping-pong pair of atlas textures and framebuffers. internal/format/type
 * are the glTexImage2D arguments (GL_RGBA16F + GL_HALF_FLOAT + GL_HALF_FLOAT
 * or GL_RGBA8 + GL_UNSIGNED_BYTE + GL_UNSIGNED_BYTE, as the magmasimplex 3D
 * tier picks). The textures are CLAMP_TO_EDGE with LINEAR filtering, the
 * framebuffers are checked for completeness, and nothing is left bound.
 * Returns 0 on success, -1 on a GL failure or an incomplete framebuffer. */
int bhatlas_pair(GLuint *fbo_a, GLuint *fbo_b, GLuint *tex_a, GLuint *tex_b,
                 int n, GLenum internal, GLenum format, GLenum type);

/* The uniform values the atlas shaders need:
 *   size    = (n*sq, n*sq), the atlas texture dimensions in texels
 *   slices  = sq, the tiles per atlas row
 *   grid_n  = n, the cells per side
 * Writes through out pointers that may be NULL for any value not needed. */
void bhatlas_uniforms(int n, float *size, float *slices, float *grid_n);

/* Delete the textures and framebuffers of a pair. Safe on zeroed ids and safe
 * to call twice. */
void bhatlas_pair_free(GLuint *fbo_a, GLuint *fbo_b, GLuint *tex_a, GLuint *tex_b);

#endif /* BH_ATLAS_H */
