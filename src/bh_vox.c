/* SPDX-License-Identifier: Apache-2.0 */
/* bh_vox.c - the shared voxel grid and instanced-cube path (design step A4.2).
 *
 * See bh_vox.h for the contract. Everything here is additive: the engine's
 * ray-marched defaults do not touch this module until a scene asks for the
 * voxel look.
 */
#include "bh_vox.h"
#include "bh_atlas.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NCZ_VOX_NO_GL
#include <GLES3/gl3.h>
#endif

/* ---------------------------------------------------------------- the grid */

static int cell_index(const BvxGrid *g, int ix, int iy, int iz)
{
    return (iz * g->res + iy) * g->res + ix;
}

/* Center a cube on the input box and use its longest side for the cell edge. */
static int grid_bounds(BvxGrid *g, int res, const float lo[3], const float hi[3])
{
    float c[3], half = 0.0f;
    for (int k = 0; k < 3; k++) {
        if (!isfinite(lo[k]) || !isfinite(hi[k])) return -1;
        c[k] = 0.5f * (lo[k] + hi[k]);
        float d = 0.5f * fabsf(hi[k] - lo[k]);
        if (d > half) half = d;
    }
    for (int k = 0; k < 3; k++) {
        g->lo[k] = c[k] - half;
        g->hi[k] = c[k] + half;
        if (!isfinite(g->lo[k]) || !isfinite(g->hi[k]) || g->lo[k] >= g->hi[k])
            return -1;
    }
    g->cell = (g->hi[0] - g->lo[0]) / (float)res;
    return isfinite(g->cell) && g->cell > 0.0f ? 0 : -1;
}

int bvx_grid_init(BvxGrid *g, int res, const float lo[3], const float hi[3])
{
    if (!g || !lo || !hi) return -1;
    memset(g, 0, sizeof *g);
    if (res < 1) res = 1;
    if (res > BVX_MAX_RES) res = BVX_MAX_RES;
    if (grid_bounds(g, res, lo, hi)) return -1;
    g->res = res;
    g->cells = res * res * res;
    g->mass = calloc((size_t)g->cells, sizeof *g->mass);
    g->vel = calloc((size_t)g->cells * 3u, sizeof *g->vel);
    g->occ = calloc((size_t)g->cells, sizeof *g->occ);
    if (!g->mass || !g->vel || !g->occ) {
        bvx_grid_free(g);
        return -1;
    }
    g->occupied = 0;
    return 0;
}

int bvx_grid_fit(BvxGrid *g, int res, const float *xyz, int n,
                 const unsigned char *alive, float margin)
{
    if (!g || !xyz || n <= 0) return -1;
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    int used = 0;
    for (int i = 0; i < n; i++) {
        if (alive && !alive[i]) continue;
        for (int k = 0; k < 3; k++) {
            float v = xyz[3 * i + k];
            if (!isfinite(v)) continue;
            if (v < lo[k]) lo[k] = v;
            if (v > hi[k]) hi[k] = v;
        }
        used++;
    }
    if (used < 1 || !(hi[0] >= lo[0])) return -1;
    if (!(margin > 0.0f)) margin = 0.0f;
    float wide = 0.0f;
    for (int k = 0; k < 3; k++) {
        float d = hi[k] - lo[k];
        if (d > wide) wide = d;
    }
    if (!(wide > 0.0f)) wide = 1e-6f;
    float pad = 0.5f * margin * wide;
    float c[3], half = 0.5f * wide + pad;
    for (int k = 0; k < 3; k++) c[k] = 0.5f * (lo[k] + hi[k]);
    for (int k = 0; k < 3; k++) {
        lo[k] = c[k] - half;
        hi[k] = c[k] + half;
    }
    return bvx_grid_init(g, res, lo, hi);
}

void bvx_grid_free(BvxGrid *g)
{
    if (!g) return;
    free(g->mass);
    free(g->vel);
    free(g->occ);
    g->mass = NULL;
    g->vel = NULL;
    g->occ = NULL;
    g->cells = 0;
    g->occupied = 0;
}

void bvx_grid_clear(BvxGrid *g)
{
    if (!g || g->cells <= 0) return;
    memset(g->mass, 0, (size_t)g->cells * sizeof *g->mass);
    memset(g->vel, 0, (size_t)g->cells * 3u * sizeof *g->vel);
    memset(g->occ, 0, (size_t)g->cells * sizeof *g->occ);
    g->occupied = 0;
}

void bvx_splat_add(float *mass, float *vel, int res,
                   int x, int y, int z, float w, const float v[3])
{
    if (!mass || !vel || res <= 0) return;
    if (x < 0 || y < 0 || z < 0 || x >= res || y >= res || z >= res) return;
    if (!(w > 0.0f)) return;
    int id = (z * res + y) * res + x;
    mass[id] += w;
    if (v)
        for (int k = 0; k < 3; k++) vel[3 * id + k] += v[k] * w;
}

int bvx_grid_bin(BvxGrid *g, const float *xyz, const float *vel, int n,
                 const unsigned char *alive)
{
    if (!g || !g->mass || !xyz || n <= 0) return -1;
    float per = 1.0f / (float)n;
    int binned = 0;
    for (int i = 0; i < n; i++) {
        if (alive && !alive[i]) continue;
        int ix[3];
        int inside = 1;
        for (int k = 0; k < 3; k++) {
            float v = xyz[3 * i + k];
            if (!isfinite(v)) { inside = 0; break; }
            float f = (v - g->lo[k]) / g->cell;
            int c = (int)floorf(f);
            if (c < 0 || c >= g->res) { inside = 0; break; }
            ix[k] = c;
        }
        if (!inside) continue;
        int id = cell_index(g, ix[0], ix[1], ix[2]);
        if (!g->occ[id]) {
            g->occ[id] = 1;
            g->occupied++;
        }
        g->mass[id] += per;
        if (vel)
            for (int k = 0; k < 3; k++) g->vel[3 * id + k] += vel[3 * i + k] * per;
        binned++;
    }
    /* Mass-weighted means. */
    for (int id = 0; id < g->cells; id++) {
        if (!g->occ[id] || !(g->mass[id] > 0.0f)) continue;
        for (int k = 0; k < 3; k++) g->vel[3 * id + k] /= g->mass[id];
    }
    return binned;
}

void bvx_style_from_palette(BvxStyle *st, const float ramp_lo[3],
                            const float ramp_hi[3],
                            float kelvin_lo, float kelvin_hi)
{
    if (!st) return;
    memcpy(st->lo_rgb, ramp_lo, sizeof st->lo_rgb);
    memcpy(st->hi_rgb, ramp_hi, sizeof st->hi_rgb);
    if (kelvin_hi < kelvin_lo) {
        float k = kelvin_lo;
        kelvin_lo = kelvin_hi;
        kelvin_hi = k;
    }
    st->kelvin_lo = kelvin_lo;
    st->kelvin_hi = kelvin_hi;
    st->size = 0.85f;
    st->speed_ref = 0.0f;
    st->alpha = 1.0f;
}

void bvx_style_default(BvxStyle *st)
{
    if (!st) return;
    /* The thermal-ish ramp the scene uses for warm debris, with a cool end for
     * the thin stream and the hot end for the dense core. The thermal range
     * spans the debris' own temperatures: cool where the body was, hot where
     * it is compressed near pericenter. */
    float lo[3] = {0.42f, 0.24f, 0.10f};
    float hi[3] = {1.00f, 0.86f, 0.55f};
    bvx_style_from_palette(st, lo, hi, 3000.0f, 12000.0f);
}

/* The thermal color at temperature t, linear RGB, from the shared Planck LUT
 * (src/blackhole_thermal.h). The LUT is baked once by the caller. */
static void bvx_thermal_at(const float thermal[BH_THERMAL_SIZE][3],
                           float t, float out[3])
{
    if (t < 0.0f) t = 0.0f;
    if (t > BH_THERMAL_MAX) t = BH_THERMAL_MAX;
    double x = (double)t * (BH_THERMAL_SIZE - 1) / BH_THERMAL_MAX;
    int i = (int)x;
    int j = i < BH_THERMAL_SIZE - 1 ? i + 1 : i;
    for (int k = 0; k < 3; k++)
        out[k] = thermal[i][k] + (float)(x - i) * (thermal[j][k] - thermal[i][k]);
}

int bvx_pack_instances(const BvxGrid *g, const BvxStyle *st, float *out, int cap,
                       const float thermal[BH_THERMAL_SIZE][3])
{
    if (!g || !g->mass || !out) return -1;
    BvxStyle def;
    if (!st) {
        bvx_style_default(&def);
        st = &def;
    }
    /* The thermal LUT is optional: without it the color is the palette ramp
     * alone, which is what the unit tests use. */
    const float (*thermal_lut)[3] = thermal;
    if (g->occupied > cap) return -1;
    float size = st->size;
    if (size < 0.05f) size = 0.05f;
    if (size > 1.0f) size = 1.0f;
    float alpha = st->alpha;
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    float mmax = 0.0f;
    for (int id = 0; id < g->cells; id++)
        if (g->mass[id] > mmax) mmax = g->mass[id];
    float inv = mmax > 0.0f ? 1.0f / mmax : 0.0f;
    int w = 0;
    for (int iz = 0; iz < g->res; iz++) {
        for (int iy = 0; iy < g->res; iy++) {
            for (int ix = 0; ix < g->res; ix++) {
                int id = cell_index(g, ix, iy, iz);
                if (!g->occ[id] || !(g->mass[id] > 0.0f)) continue;
                float *o = out + (size_t)w * BVX_INSTANCE_FLOATS;
                o[0] = g->lo[0] + ((float)ix + 0.5f) * g->cell;
                o[1] = g->lo[1] + ((float)iy + 0.5f) * g->cell;
                o[2] = g->lo[2] + ((float)iz + 0.5f) * g->cell;
                o[3] = g->cell * size;
                /* sqrt of the density fraction: mass per cell is dominated by
                 * the body's inner profile, and a linear ramp would make every
                 * outer cell black. */
                float t = sqrtf(g->mass[id] * inv);
                float r = st->lo_rgb[0] + (st->hi_rgb[0] - st->lo_rgb[0]) * t;
                float gg = st->lo_rgb[1] + (st->hi_rgb[1] - st->lo_rgb[1]) * t;
                float b = st->lo_rgb[2] + (st->hi_rgb[2] - st->lo_rgb[2]) * t;
                /* The thermal color at the cell's temperature: the density
                 * ramp drives it from the cool end to the hot end, and the
                 * Planck color from the shared LUT tints the cube. The LUT
                 * is optional; without one the color is the ramp alone, so
                 * the tint never scales it below the ramp's own ends. */
                if (thermal_lut) {
                    float kelvin = st->kelvin_lo + (st->kelvin_hi - st->kelvin_lo) * t;
                    float th[3];
                    bvx_thermal_at(thermal_lut, kelvin, th);
                    r *= th[0]; gg *= th[1]; b *= th[2];
                }
                if (st->speed_ref > 0.0f) {
                    float vx = g->vel[3 * id], vy = g->vel[3 * id + 1];
                    float vz = g->vel[3 * id + 2];
                    float sp = sqrtf(vx * vx + vy * vy + vz * vz);
                    float dim = 1.0f / (1.0f + sp / st->speed_ref);
                    r *= dim; gg *= dim; b *= dim;
                }
                o[4] = r;
                o[5] = gg;
                o[6] = b;
                o[7] = alpha;
                w++;
            }
        }
    }
    return w;
}

/* ------------------------------------------------------------ cube + GLSL */

/* The unit cube's 36 vertices: corner xyz (-0.5 .. 0.5), then the face normal.
 * Six quads, two triangles each, wound counter-clockwise seen from outside. */
static const float BVX_CUBE[36 * 6] = {
    /* -z */ -0.5f,-0.5f,-0.5f, 0,0,-1,  0.5f,-0.5f,-0.5f, 0,0,-1,  0.5f,0.5f,-0.5f, 0,0,-1,
    /* -z */ -0.5f,-0.5f,-0.5f, 0,0,-1,  0.5f,0.5f,-0.5f, 0,0,-1, -0.5f,0.5f,-0.5f, 0,0,-1,
    /* +z */ -0.5f,-0.5f, 0.5f, 0,0,1,   0.5f,0.5f, 0.5f, 0,0,1,   0.5f,-0.5f, 0.5f, 0,0,1,
    /* +z */ -0.5f,-0.5f, 0.5f, 0,0,1,  -0.5f,0.5f, 0.5f, 0,0,1,   0.5f,0.5f, 0.5f, 0,0,1,
    /* -x */ -0.5f,-0.5f,-0.5f,-1,0,0,  -0.5f,0.5f,-0.5f,-1,0,0,  -0.5f,0.5f, 0.5f,-1,0,0,
    /* -x */ -0.5f,-0.5f,-0.5f,-1,0,0,  -0.5f,0.5f, 0.5f,-1,0,0,  -0.5f,-0.5f, 0.5f,-1,0,0,
    /* +x */  0.5f,-0.5f,-0.5f, 1,0,0,   0.5f,-0.5f, 0.5f, 1,0,0,   0.5f,0.5f, 0.5f, 1,0,0,
    /* +x */  0.5f,-0.5f,-0.5f, 1,0,0,   0.5f,0.5f, 0.5f, 1,0,0,   0.5f,0.5f,-0.5f, 1,0,0,
    /* -y */ -0.5f,-0.5f,-0.5f,0,-1,0,  -0.5f,-0.5f, 0.5f,0,-1,0,  0.5f,-0.5f, 0.5f,0,-1,0,
    /* -y */ -0.5f,-0.5f,-0.5f,0,-1,0,   0.5f,-0.5f, 0.5f,0,-1,0,  0.5f,-0.5f,-0.5f,0,-1,0,
    /* +y */ -0.5f, 0.5f,-0.5f,0,1,0,    0.5f, 0.5f,-0.5f,0,1,0,   0.5f, 0.5f, 0.5f,0,1,0,
    /* +y */ -0.5f, 0.5f,-0.5f,0,1,0,    0.5f, 0.5f, 0.5f,0,1,0,  -0.5f, 0.5f, 0.5f,0,1,0,
};

const float *bvx_cube_vertices(void)
{
    return BVX_CUBE;
}

const char *bvx_vertex_shader(void)
{
    return
        "#version 300 es\n"
        "precision highp float;\n"
        "layout(location = 0) in vec3 a_corner;\n"
        "layout(location = 1) in vec3 a_normal;\n"
        "layout(location = 2) in vec4 a_inst;\n"
        "layout(location = 3) in vec4 a_color;\n"
        "uniform mat4 u_mvp;\n"
        "uniform vec2 u_center;\n"
        "uniform float u_invw;\n"
        "uniform vec2 u_bh;\n"
        "uniform float u_ein;\n"
        "uniform float u_lens;\n"
        "out vec3 v_normal;\n"
        "out vec4 v_color;\n"
        "void main() {\n"
        "    vec3 p = a_corner * a_inst.w + a_inst.xyz;\n"
        "    /* Empty cells collapse here: the packer never writes a zero-size\n"
        "     * instance, but a caller may, and a collapsed cube is one\n"
        "     * degenerate triangle outside the clip volume - no fragments,\n"
        "     * no depth write. */\n"
        "    if (a_inst.w <= 0.0) {\n"
        "        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);\n"
        "        v_normal = a_normal;\n"
        "        v_color = vec4(0.0);\n"
        "        return;\n"
        "    }\n"
        "    vec4 clip = u_mvp * vec4(p, 1.0);\n"
        "    /* The per-instance point-lens shift of tools/tde-proto/tde.c,\n"
        "     * primary image only: the point is pushed radially away from the\n"
        "     * hole's view-plane position by the Einstein radius, scaled by\n"
        "     * the depth along the view axis. No secondary image. */\n"
        "    if (u_lens > 0.5) {\n"
        "        vec4 center = u_mvp * vec4(a_inst.xyz, 1.0);\n"
        "        vec2 q = center.xy / center.w - u_bh;\n"
        "        float r = length(q);\n"
        "        float e2 = u_ein * max(center.z / center.w, 0.0);\n"
        "        float rp = 0.5 * (r + sqrt(r * r + 4.0 * e2));\n"
        "        if (r > 1e-5) clip.xy += q / r * (rp - r) * clip.w;\n"
        "    }\n"
        "    gl_Position = clip;\n"
        "    v_normal = a_normal;\n"
        "    v_color = a_color;\n"
        "}\n";
}

const char *bvx_fragment_shader(void)
{
    return
        "#version 300 es\n"
        "precision mediump float;\n"
        "in vec3 v_normal;\n"
        "in vec4 v_color;\n"
        "uniform vec3 u_light;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "    float l = max(dot(normalize(v_normal), normalize(u_light)), 0.0);\n"
        "    o = vec4(v_color.rgb * (0.35 + 0.65 * l), v_color.a);\n"
        "}\n";
}

/* ------------------------------------------------------------------- GL */

#ifndef NCZ_VOX_NO_GL

/* The splat-fill program: one additive point splat per particle into the
 * atlas. The atlas geometry is the shared one of src/bh_atlas.[ch]: an
 * n x n grid of cells lives in n slices of n x n texels, tiled row-major
 * into a (n*sq) x (n*sq) atlas with sq = ceil(sqrt(n)).
 *
 * The vertex stage rotates the particle into the frame the engine draws
 * (identity for the tidal scene), applies the prototype's point-lens shift
 * (primary image only), maps the shifted position into the grid's cell, and
 * places the point at the center of that cell's atlas texel. The fragment
 * adds one unit of density and the particle's velocity into the texel:
 * blend is one-to-one additive on the RGBA16F attachment, so a cell with k
 * splats ends up with (k, sum of the k velocities). A dead particle and a
 * particle outside the box are culled in the vertex stage, so they never
 * reach a fragment.
 */
const char *bvx_splat_vertex_shader(void)
{
    return
        "#version 300 es\n"
        "precision highp float;\n"
        "layout(location = 0) in vec3 a_pos;\n"
        "layout(location = 1) in vec3 a_vel;\n"
        "layout(location = 2) in float a_alive;\n"
        "uniform mat3 u_rot;\n"
        "uniform vec2 u_center;\n"
        "uniform float u_invw;\n"
        "uniform float u_aspect;\n"
        "uniform float u_size;\n"
        "uniform vec2 u_bh;\n"
        "uniform float u_ein;\n"
        "uniform float u_lens;\n"
        "uniform vec3 u_box_lo;\n"
        "uniform vec3 u_box_cell;\n"
        "uniform float u_grid_n;\n"
        "uniform float u_atlas_slices;\n"
        "out vec3 v_vel;\n"
        "void main() {\n"
        "    if (a_alive < 0.5) {\n"
        "        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);\n"
        "        v_vel = vec3(0.0);\n"
        "        return;\n"
        "    }\n"
        "    vec3 q = u_rot * (a_pos - vec3(u_center, 0.0));\n"
        "    if (u_lens > 0.5) {\n"
        "        vec2 b = q.xy - u_bh;\n"
        "        float r = max(length(b), 1e-5);\n"
        "        float e2 = u_ein * max(q.z, 0.0);\n"
        "        float rp = 0.5 * (r + sqrt(r * r + 4.0 * e2));\n"
        "        q.xy = u_bh + b / r * rp;\n"
        "    }\n"
        "    vec3 cellf = floor((q - u_box_lo) / u_box_cell);\n"
        "    if (any(lessThan(cellf, vec3(0.0))) ||\n"
        "        any(greaterThanEqual(cellf, vec3(u_grid_n)))) {\n"
        "        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);\n"
        "        v_vel = vec3(0.0);\n"
        "        return;\n"
        "    }\n"
        "    /* The cell's atlas texel: slice z tiles at row z/sq, column\n"
        "     * z mod sq; inside the tile the cell's xy is the texel. */\n"
        "    float zi = cellf.z;\n"
        "    float tile_row = floor(zi / u_atlas_slices);\n"
        "    float tile_col = zi - tile_row * u_atlas_slices;\n"
        "    vec2 texel = vec2(tile_col * u_grid_n + cellf.x + 0.5,\n"
        "                      tile_row * u_grid_n + cellf.y + 0.5);\n"
        "    vec2 atlas_ndc = texel / (u_grid_n * u_atlas_slices) * 2.0 - 1.0;\n"
        "    gl_Position = vec4(atlas_ndc, 0.0, 1.0);\n"
        "    gl_PointSize = u_size;\n"
        "    v_vel = a_vel;\n"
        "}\n";
}

const char *bvx_splat_fragment_shader(void)
{
    return
        "#version 300 es\n"
        "precision highp float;\n"
        "in vec3 v_vel;\n"
        "layout(location = 0) out vec4 o;\n"
        "void main() {\n"
        "    /* One unit of density in the red channel, the velocity in\n"
        "     * gba: the additive blend accumulates both across splats. */\n"
        "    o = vec4(1.0, v_vel);\n"
        "}\n";
}

static unsigned vox_shader(GLenum type, const char *src, char *err, int errlen)
{
    GLuint sh = glCreateShader(type);
    GLint ok = 0;
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        if (err && errlen > 0) {
            char log[512] = {0};
            glGetShaderInfoLog(sh, (GLsizei)sizeof log, NULL, log);
            snprintf(err, (size_t)errlen, "voxel shader: %s", log);
        }
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static unsigned vox_program(const char *vs, const char *fs, char *err, int errlen)
{
    unsigned v = vox_shader(GL_VERTEX_SHADER, vs, err, errlen);
    if (!v) return 0;
    unsigned f = vox_shader(GL_FRAGMENT_SHADER, fs, err, errlen);
    if (!f) {
        glDeleteShader(v);
        return 0;
    }
    unsigned p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        if (err && errlen > 0) {
            char log[512] = {0};
            glGetProgramInfoLog(p, (GLsizei)sizeof log, NULL, log);
            snprintf(err, (size_t)errlen, "voxel program: %s", log);
        }
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

int bvx_gpu_init(BvxGpu *g, int cap, char *err, int errlen)
{
    if (!g) return -1;
    memset(g, 0, sizeof *g);
    if (cap < 1) return -1;
    g->program = vox_program(bvx_vertex_shader(), bvx_fragment_shader(), err, errlen);
    if (!g->program) return -1;
    g->u_mvp = glGetUniformLocation(g->program, "u_mvp");
    g->u_light = glGetUniformLocation(g->program, "u_light");
    /* The lens uniforms of the vertex shader, cached at link time so a frame
     * cannot raise GL_INVALID_OPERATION from a lookup. */
    g->u_center = glGetUniformLocation(g->program, "u_center");
    g->u_invw = glGetUniformLocation(g->program, "u_invw");
    g->u_bh = glGetUniformLocation(g->program, "u_bh");
    g->u_ein = glGetUniformLocation(g->program, "u_ein");
    g->u_lens = glGetUniformLocation(g->program, "u_lens");
    glGenVertexArrays(1, &g->vao);
    glGenBuffers(1, &g->cube_vbo);
    glGenBuffers(1, &g->inst_vbo);
    glBindVertexArray(g->vao);
    glBindBuffer(GL_ARRAY_BUFFER, g->cube_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof BVX_CUBE, BVX_CUBE,
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void *)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                          (void *)(3 * sizeof(float)));
    glBindBuffer(GL_ARRAY_BUFFER, g->inst_vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 (GLsizeiptr)((size_t)cap * BVX_INSTANCE_FLOATS * sizeof(float)),
                 NULL, GL_DYNAMIC_DRAW);
    for (int a = 0; a < 2; a++) {
        glEnableVertexAttribArray((GLuint)(2 + a));
        glVertexAttribPointer((GLuint)(2 + a), 4, GL_FLOAT, GL_FALSE,
                              BVX_INSTANCE_FLOATS * sizeof(float),
                              (void *)((size_t)a * 4 * sizeof(float)));
        glVertexAttribDivisor((GLuint)(2 + a), 1);
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    if (glGetError() != GL_NO_ERROR) {
        bvx_gpu_destroy(g);
        return -1;
    }
    g->cap = cap;
    g->ready = 1;
    return 0;
}

int bvx_gpu_draw(BvxGpu *g, const float *inst, int count,
                 const float mvp[16], const float light[3])
{
    if (!g || !g->ready || !inst || count < 0 || count > g->cap) return -1;
    if (count == 0) return 0;
    glBindBuffer(GL_ARRAY_BUFFER, g->inst_vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0,
                    (GLsizeiptr)((size_t)count * BVX_INSTANCE_FLOATS * sizeof(float)),
                    inst);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glUseProgram(g->program);
    if (mvp) glUniformMatrix4fv(g->u_mvp, 1, GL_FALSE, mvp);
    if (light) glUniform3f(g->u_light, light[0], light[1], light[2]);
    /* The lens state is whatever bvx_gpu_lens_set last wrote; the uniforms
     * were zeroed at init, so an unset lens means "no shift". */
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glBindVertexArray(g->vao);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 36, count);
    glBindVertexArray(0);
    return glGetError() == GL_NO_ERROR ? 0 : -1;
}

/* The lens state the draw path carries per frame: the hole's view-plane
 * position and the Einstein radius. Set with bvx_gpu_lens_set; the default
 * (zeroed) is "no shift", which is what the unit GL test uses. */
void bvx_gpu_lens_set(BvxGpu *g, const float bh[2], float einstein)
{
    if (!g || !g->ready) return;
    glUseProgram(g->program);
    if (g->u_bh >= 0) glUniform2f(g->u_bh, bh[0], bh[1]);
    if (g->u_ein >= 0) glUniform1f(g->u_ein, einstein);
    if (g->u_lens >= 0) glUniform1f(g->u_lens, 1.0f);
}

void bvx_gpu_destroy(BvxGpu *g)
{
    if (!g) return;
    if (g->splat_vbo) glDeleteBuffers(1, &g->splat_vbo);
    if (g->splat_vao) glDeleteVertexArrays(1, &g->splat_vao);
    if (g->splat_program) glDeleteProgram(g->splat_program);
    bvx_gpu_splat_free(g);
    if (g->inst_vbo) glDeleteBuffers(1, &g->inst_vbo);
    if (g->cube_vbo) glDeleteBuffers(1, &g->cube_vbo);
    if (g->vao) glDeleteVertexArrays(1, &g->vao);
    if (g->program) glDeleteProgram(g->program);
    memset(g, 0, sizeof *g);
}

/* ------------------------------------------------------- the splat fill */

int bvx_gpu_splat_fill(BvxGpu *g, int res, const float lo[3], const float hi[3],
                       const float *pos, const float *vel,
                       const unsigned char *alive, int n,
                       const float rot[9], const float center[2],
                       float invw, float aspect, float point_size,
                       float einstein, int lens)
{
    if (!g) return -1;
    g->splat_valid = 0;
    if (!g->ready || !lo || !hi || !pos || n <= 0) return -1;
    if (res < 1 || res > BVX_MAX_RES) return -1;
    BvxGrid bounds;
    if (grid_bounds(&bounds, res, lo, hi)) return -1;
    if (!g->splat_program) {
        g->splat_program = vox_program(bvx_splat_vertex_shader(),
                                       bvx_splat_fragment_shader(),
                                       NULL, 0);
        if (!g->splat_program) return -1;
        g->s_u_rot = glGetUniformLocation(g->splat_program, "u_rot");
        g->s_u_center = glGetUniformLocation(g->splat_program, "u_center");
        g->s_u_invw = glGetUniformLocation(g->splat_program, "u_invw");
        g->s_u_aspect = glGetUniformLocation(g->splat_program, "u_aspect");
        g->s_u_size = glGetUniformLocation(g->splat_program, "u_size");
        g->s_u_bh = glGetUniformLocation(g->splat_program, "u_bh");
        g->s_u_ein = glGetUniformLocation(g->splat_program, "u_ein");
        g->s_u_lens = glGetUniformLocation(g->splat_program, "u_lens");
        g->s_u_atlas_slices = glGetUniformLocation(g->splat_program, "u_atlas_slices");
        g->s_u_grid_n = glGetUniformLocation(g->splat_program, "u_grid_n");
        g->s_u_box_lo = glGetUniformLocation(g->splat_program, "u_box_lo");
        g->s_u_box_cell = glGetUniformLocation(g->splat_program, "u_box_cell");
        glGenVertexArrays(1, &g->splat_vao);
        glGenBuffers(1, &g->splat_vbo);
        glBindVertexArray(g->splat_vao);
        glBindBuffer(GL_ARRAY_BUFFER, g->splat_vbo);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), (void *)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float),
                              (void *)(3 * sizeof(float)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 7 * sizeof(float),
                              (void *)(6 * sizeof(float)));
        glVertexAttribDivisor(0, 0);
        glBindVertexArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    /* The atlas pair: created once at the grid's resolution. */
    int dim = bhatlas_dim(res);
    if (dim <= 0) return -1;
    if (!g->splat_tex_a || g->splat_res != res) {
        bvx_gpu_splat_free(g);
        if (bhatlas_pair(&g->splat_fbo_a, &g->splat_fbo_b,
                         &g->splat_tex_a, &g->splat_tex_b,
                         res, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT) != 0)
            return -1;
        g->splat_res = res;
    }

    /* Upload the points: pos, vel, alive interleaved. */
    float *buf = malloc((size_t)n * 7 * sizeof(float));
    if (!buf) return -1;
    for (int i = 0; i < n; i++) {
        buf[7 * i + 0] = pos[3 * i + 0];
        buf[7 * i + 1] = pos[3 * i + 1];
        buf[7 * i + 2] = pos[3 * i + 2];
        buf[7 * i + 3] = vel ? vel[3 * i + 0] : 0.0f;
        buf[7 * i + 4] = vel ? vel[3 * i + 1] : 0.0f;
        buf[7 * i + 5] = vel ? vel[3 * i + 2] : 0.0f;
        buf[7 * i + 6] = alive ? (alive[i] ? 1.0f : 0.0f) : 1.0f;
    }
    glBindBuffer(GL_ARRAY_BUFFER, g->splat_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)n * 7 * sizeof(float)),
                 buf, GL_STREAM_DRAW);
    free(buf);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    /* Clear one side of the atlas, then splat into it. */
    glBindFramebuffer(GL_FRAMEBUFFER, g->splat_fbo_a);
    glViewport(0, 0, dim, dim);
    glDisable(GL_DEPTH_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE);
    glUseProgram(g->splat_program);
    if (g->s_u_rot >= 0 && rot) glUniformMatrix3fv(g->s_u_rot, 1, GL_FALSE, rot);
    if (g->s_u_center >= 0 && center) glUniform2f(g->s_u_center, center[0], center[1]);
    if (g->s_u_invw >= 0) glUniform1f(g->s_u_invw, invw);
    if (g->s_u_aspect >= 0) glUniform1f(g->s_u_aspect, aspect);
    if (g->s_u_size >= 0) glUniform1f(g->s_u_size, point_size);
    if (g->s_u_bh >= 0) glUniform2f(g->s_u_bh, 0.0f, 0.0f);
    if (g->s_u_ein >= 0) glUniform1f(g->s_u_ein, einstein);
    if (g->s_u_lens >= 0) glUniform1f(g->s_u_lens, lens ? 1.0f : 0.0f);
    if (g->s_u_grid_n >= 0) glUniform1f(g->s_u_grid_n, (float)res);
    if (g->s_u_atlas_slices >= 0)
        glUniform1f(g->s_u_atlas_slices, (float)bhatlas_sq(res));
    /* The box: lo and the cell edge, as two vec3s. */
    if (g->s_u_box_lo >= 0) glUniform3fv(g->s_u_box_lo, 1, bounds.lo);
    if (g->s_u_box_cell >= 0)
        glUniform3f(g->s_u_box_cell, bounds.cell, bounds.cell, bounds.cell);
    glBindVertexArray(g->splat_vao);
    glDrawArrays(GL_POINTS, 0, n);
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (glGetError() != GL_NO_ERROR) return -1;
    g->splat_valid = 1;
    return 0;
}

int bvx_gpu_splat_read(BvxGpu *g, BvxGrid *grid)
{
    if (!g || !g->splat_valid || !grid || !grid->mass || !grid->vel || !grid->occ)
        return -1;
    if (g->splat_res != grid->res) return -1;
    int res = grid->res;
    int dim = bhatlas_dim(res);
    bvx_grid_clear(grid);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, g->splat_fbo_a);
    float *px = malloc((size_t)dim * dim * BVX_SPLAT_CHANNELS * sizeof(float));
    if (!px) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        return -1;
    }
    glReadPixels(0, 0, dim, dim, GL_RGBA, GL_FLOAT, px);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    if (glGetError() != GL_NO_ERROR) {
        free(px);
        return -1;
    }
    /* Row-major readback: glReadPixels returns texel row 0 first, which is
     * the bottom of the texture, and the atlas layout puts slice z at tile
     * row z/sq with the cell's y inside the tile, so the readback row of
     * cell (x, y, z) is (z/sq)*n + y. */
    int sq = bhatlas_sq(res);
    for (int z = 0; z < res; z++) {
        int tr = z / sq;
        for (int y = 0; y < res; y++) {
            int row = tr * res + y;
            for (int x = 0; x < res; x++) {
                int col = (z % sq) * res + x;
                const float *t = px + ((size_t)row * dim + col) * BVX_SPLAT_CHANNELS;
                float dens = t[0];
                if (!(dens > 0.0f)) continue;
                int id = (z * res + y) * res + x;
                grid->mass[id] = dens;
                grid->vel[3 * id + 0] = t[1] / dens;
                grid->vel[3 * id + 1] = t[2] / dens;
                grid->vel[3 * id + 2] = t[3] / dens;
                grid->occ[id] = 1;
                grid->occupied++;
            }
        }
    }
    free(px);
    return grid->occupied;
}

void bvx_gpu_splat_free(BvxGpu *g)
{
    if (!g) return;
    bhatlas_pair_free(&g->splat_fbo_a, &g->splat_fbo_b,
                      &g->splat_tex_a, &g->splat_tex_b);
    g->splat_res = 0;
    g->splat_valid = 0;
}

#else

int bvx_gpu_init(BvxGpu *g, int cap, char *err, int errlen)
{
    (void)g; (void)cap; (void)err; (void)errlen;
    return -1;
}

int bvx_gpu_draw(BvxGpu *g, const float *inst, int count,
                 const float mvp[16], const float light[3])
{
    (void)g; (void)inst; (void)count; (void)mvp; (void)light;
    return -1;
}

void bvx_gpu_lens_set(BvxGpu *g, const float bh[2], float einstein)
{
    (void)g; (void)bh; (void)einstein;
}

void bvx_gpu_destroy(BvxGpu *g)
{
    (void)g;
}

int bvx_gpu_splat_fill(BvxGpu *g, int res, const float lo[3], const float hi[3],
                       const float *pos, const float *vel,
                       const unsigned char *alive, int n,
                       const float rot[9], const float center[2],
                       float invw, float aspect, float point_size,
                       float einstein, int lens)
{
    (void)g; (void)res; (void)lo; (void)hi; (void)pos; (void)vel; (void)alive; (void)n;
    (void)rot; (void)center; (void)invw; (void)aspect; (void)point_size;
    (void)einstein; (void)lens;
    return -1;
}

int bvx_gpu_splat_read(BvxGpu *g, BvxGrid *grid)
{
    (void)g; (void)grid;
    return -1;
}


#endif
