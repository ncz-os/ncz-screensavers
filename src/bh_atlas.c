/* SPDX-License-Identifier: Apache-2.0 */
/* bh_atlas.c - the shared tiled 2D atlas of cubic slices. See bh_atlas.h.
 *
 * Factored out of the magmasimplex TIER_HIGH_3D atlas code (the tile maths
 * there lived inline in the 3D shaders and the framebuffer pair builder);
 * the voxel path fills the same layout by additive point splats.
 */
#include "bh_atlas.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>

int bhatlas_sq(int n)
{
    if (n <= 0) return 0;
    return (int)ceilf(sqrtf((float)n));
}

int bhatlas_dim(int n)
{
    int sq = bhatlas_sq(n);
    return sq > 0 && n <= INT_MAX / sq ? n * sq : 0;
}

void bhatlas_tile(int n, int z, int *row, int *col)
{
    int sq = bhatlas_sq(n);
    if (sq <= 0) {
        if (row) *row = 0;
        if (col) *col = 0;
        return;
    }
    if (row) *row = z / sq;
    if (col) *col = z % sq;
}

int bhatlas_texel(int n, int x, int y, int z)
{
    int sq = bhatlas_sq(n);
    if (sq <= 0 || n <= 0) return -1;
    if (x < 0 || y < 0 || z < 0 || x >= n || y >= n || z >= n) return -1;
    int r = z / sq, c = z % sq;
    size_t px = (size_t)c * (size_t)n + (size_t)x;
    size_t py = (size_t)r * (size_t)n + (size_t)y;
    int dim = bhatlas_dim(n);
    if (!dim || dim > INT_MAX / dim) return -1;
    if (px >= (size_t)dim || py >= (size_t)dim) return -1;
    return (int)(py * (size_t)dim + px);
}

int bhatlas_pair(GLuint *fbo_a, GLuint *fbo_b, GLuint *tex_a, GLuint *tex_b,
                 int n, GLenum internal, GLenum format, GLenum type)
{
    if (!fbo_a || !fbo_b || !tex_a || !tex_b) return -1;
    int dim = bhatlas_dim(n);
    if (dim <= 0) return -1;

    glGenFramebuffers(1, fbo_a);
    glGenFramebuffers(1, fbo_b);
    glGenTextures(1, tex_a);
    glGenTextures(1, tex_b);
    if (*fbo_a == 0 || *fbo_b == 0 || *tex_a == 0 || *tex_b == 0) {
        bhatlas_pair_free(fbo_a, fbo_b, tex_a, tex_b);
        return -1;
    }

    GLuint fbos[2] = { *fbo_a, *fbo_b };
    GLuint texs[2] = { *tex_a, *tex_b };
    for (int i = 0; i < 2; i++) {
        glBindTexture(GL_TEXTURE_2D, texs[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, internal, dim, dim, 0, format, type, NULL);
        glBindFramebuffer(GL_FRAMEBUFFER, fbos[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, texs[i], 0);
        GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (st != GL_FRAMEBUFFER_COMPLETE) {
            fprintf(stderr, "bh_atlas: FBO %s incomplete 0x%x\n",
                    i == 0 ? "a" : "b", (unsigned)st);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glBindTexture(GL_TEXTURE_2D, 0);
            bhatlas_pair_free(fbo_a, fbo_b, tex_a, tex_b);
            return -1;
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    return 0;
}

void bhatlas_uniforms(int n, float *size, float *slices, float *grid_n)
{
    int dim = bhatlas_dim(n);
    int sq = bhatlas_sq(n);
    if (size) { size[0] = (float)dim; size[1] = (float)dim; }
    if (slices) *slices = (float)sq;
    if (grid_n) *grid_n = (float)n;
}

void bhatlas_pair_free(GLuint *fbo_a, GLuint *fbo_b, GLuint *tex_a, GLuint *tex_b)
{
    if (fbo_a && *fbo_a) { glDeleteFramebuffers(1, fbo_a); *fbo_a = 0; }
    if (fbo_b && *fbo_b) { glDeleteFramebuffers(1, fbo_b); *fbo_b = 0; }
    if (tex_a && *tex_a) { glDeleteTextures(1, tex_a); *tex_a = 0; }
    if (tex_b && *tex_b) { glDeleteTextures(1, tex_b); *tex_b = 0; }
}
