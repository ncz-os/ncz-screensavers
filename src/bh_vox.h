/* SPDX-License-Identifier: Apache-2.0 */
/* bh_vox.h - the shared voxel grid and instanced-cube path.
 *
 * Design step A4.2 of docs/BLACKHOLE-VOXEL-DESIGN.md: one grid builder and one
 * cube renderer that any particle scene can feed, so the tidal-disruption
 * debris (the first scene) does not grow its own private voxelizer.
 *
 * The grid is a cubic lattice over a world box. Two ways fill it:
 *
 * 1. The CPU bin (bvx_grid_bin) deposits each particle's mass and velocity
 *    into its cell. That is the reference and the software path.
 * 2. The GPU splat fill (bvx_gpu_splat_fill) is the path the design names:
 *    every live particle is an additive point splat (density plus velocity)
 *    written into the grid's slice in the tiled 2D atlas of src/bh_atlas.[ch],
 *    the same layout the magmasimplex TIER_HIGH_3D tier simulates on. The
 *    splat program atomically adds into that atlas; the draw path then reads
 *    the occupied cells back once per frame and packs the cubes.
 *
 * A cell carries the mean velocity of what fell into it; that is what the
 * kinematic tint reads.
 *
 * The draw path is OpenGL ES 3.0 instancing: a 36-vertex unit cube plus one
 * vec4 (center and size) and one vec4 (color) per occupied cell. Depth testing
 * is on, so a dense cell hides what is behind it - the difference between this
 * and the 0.1.8 flat squares. Cells the vertex shader sees with zero density
 * are collapsed to a point outside the clip volume, so empty cells cost one
 * degenerate triangle and no fragments.
 *
 * Colour comes from the existing Black Hole look code: the palette ramp ends
 * (src/blackhole_palette.h) and the thermal Planck color at the debris
 * temperature (src/blackhole_thermal.h). The per-instance point-lens shift is
 * the prototype's (tools/tde-proto/tde.c), applied to the primary image only:
 * no secondary image, no shadow.
 */
#ifndef BH_VOX_H
#define BH_VOX_H

#include <stdint.h>
#include "blackhole_thermal.h"

enum {
    BVX_MAX_RES = 64,
    /* center xyz, size, rgba */
    BVX_INSTANCE_FLOATS = 8,
    /* The splat atlas stores one RGBA16F texel per grid cell:
     * r = density (particle count), g/b/a = the summed velocity. */
    BVX_SPLAT_CHANNELS = 4
};

typedef struct {
    int res;         /* cells per side */
    int cells;       /* res^3 */
    int occupied;    /* cells with mass > 0 */
    float lo[3], hi[3];
    float cell;      /* edge length */
    float *mass;     /* cells, mass fraction (sums to the binned fraction) */
    float *vel;      /* cells * 3, mass-weighted mean velocity */
    unsigned char *occ;
} BvxGrid;

/* The look: the palette ramp ends, the thermal range the debris spans, and
 * how strongly speed dims a cell (the kinematic tint). Speed 0 disables the
 * tint. The ends are in linear space, as the palette stores them. */
typedef struct {
    float lo_rgb[3], hi_rgb[3];
    /* Thermal color at the coldest and hottest debris, from the shared
     * Planck LUT (bh_thermal_bake); the cell color is the palette ramp
     * multiplied by the thermal color at its temperature. */
    float kelvin_lo, kelvin_hi;
    float size;       /* cube edge / cell edge, clamped to 0.05 .. 1 */
    float speed_ref;  /* speed that halves the brightness; 0 disables */
    float alpha;
} BvxStyle;

/* A cubic box from lo to hi; res is clamped to 1 .. BVX_MAX_RES. Returns 0, or
 * -1 on a bad box (degenerate or non-finite) or allocation failure. */
int bvx_grid_init(BvxGrid *g, int res, const float lo[3], const float hi[3]);
/* Fit a cubic box around the live points, with margin as a fraction of the
 * longest side (0.1 is a sane default), then init. */
int bvx_grid_fit(BvxGrid *g, int res, const float *xyz, int n,
                 const unsigned char *alive, float margin);
void bvx_grid_free(BvxGrid *g);
/* Zero the cells but keep the box. */
void bvx_grid_clear(BvxGrid *g);

/* Bin particles: xyz[n*3], vel[n*3] (may be NULL), alive[n] (may be NULL).
 * Each live particle adds 1/n of the body's mass. Points outside the box are
 * dropped and counted in the return value (the number binned); -1 on a bad
 * argument. Call bvx_grid_clear first for a fresh bin. */
int bvx_grid_bin(BvxGrid *g, const float *xyz, const float *vel, int n,
                 const unsigned char *alive);

/* The CPU-side splat the GPU program mirrors: add w into cell (x, y, z)'s
 * density and vel[3] * w into its velocity sum. Exposed so the GL test can
 * hold the shader to it. */
void bvx_splat_add(float *mass, float *vel, int res,
                   int x, int y, int z, float w, const float v[3]);

/* The style the tidal-disruption scene uses: the palette ramp ends of the
 * scene's object, the thermal range across the debris, and the prototype's
 * sun-like debris colors as the ramp's ends. */
void bvx_style_default(BvxStyle *st);
/* Build a style from a palette ramp (linear ends 0 and 4, as the palette
 * stores them) and a thermal temperature range. */
void bvx_style_from_palette(BvxStyle *st, const float ramp_lo[3],
                            const float ramp_hi[3],
                            float kelvin_lo, float kelvin_hi);

/* Pack one instance per occupied cell: out[count*8], returns the count, or -1
 * if cap is too small. Instances are written in cell order (z-major), so the
 * output is deterministic for a given grid. Colour is the palette ramp times
 * the thermal color at the cell's temperature (the density ramp drives both). */
int bvx_pack_instances(const BvxGrid *g, const BvxStyle *st, float *out, int cap,
                       const float thermal[BH_THERMAL_SIZE][3]);

/* The unit cube, 36 vertices, corner xyz then normal xyz per vertex. */
const float *bvx_cube_vertices(void);

const char *bvx_vertex_shader(void);
const char *bvx_fragment_shader(void);
/* The splat-fill program: one additive point per particle into the atlas.
 * u_atlas_size/u_atlas_slices/u_grid_n come from bhatlas_uniforms. */
const char *bvx_splat_vertex_shader(void);
const char *bvx_splat_fragment_shader(void);

/* The GL path. bvx_gpu_init needs a current ES 3.0 context; cap is the largest
 * instance count the draw will accept. bvx_gpu_draw enables depth testing and
 * leaves it on: the caller owns the framebuffer and the viewport. */
typedef struct {
    unsigned program, vao, cube_vbo, inst_vbo;
    int ready, cap;
    int u_mvp, u_light;
    /* The lens uniforms of the vertex shader (all cached at link time). */
    int u_center, u_invw, u_bh, u_ein, u_lens;
    /* The splat-fill program and its point buffer. */
    unsigned splat_program, splat_vao, splat_vbo;
    int splat_valid;
    int s_u_rot, s_u_center, s_u_invw, s_u_aspect, s_u_size,
        s_u_bh, s_u_ein, s_u_lens,
        s_u_atlas_slices, s_u_grid_n,
        s_u_box_lo, s_u_box_cell;
    /* The atlas pair the splat fill writes into, and the grid resolution it
     * was built for. */
    unsigned splat_fbo_a, splat_fbo_b, splat_tex_a, splat_tex_b;
    int splat_res;
} BvxGpu;

int bvx_gpu_init(BvxGpu *g, int cap, char *err, int errlen);
int bvx_gpu_draw(BvxGpu *g, const float *inst, int count,
                 const float mvp[16], const float light[3]);
/* The lens state the draw path carries per frame: the hole's view-plane
 * position and the Einstein radius, in the shifted frame's units. Set with
 * bvx_gpu_lens_set before bvx_gpu_draw; the default (never set) is "no
 * shift", which is what the unit GL test uses. */
void bvx_gpu_lens_set(BvxGpu *g, const float bh[2], float einstein);
void bvx_gpu_destroy(BvxGpu *g);

/* The atlas splat fill. The atlas pair (two ping-pong RGBA16F textures and
 * framebuffers of bhatlas_dim(res) square texels) is created here and kept in
 * the gpu state. lo and hi describe the input box. The same expansion as in
 * bvx_grid_init gives the cubic grid used for binning.
 * bvx_gpu_splat_fill clears one side of the atlas, then draws one additive
 * point splat per particle: pos[n*3] (world space, the grid's box), vel[n*3]
 * (may be NULL), alive[n] (may be NULL), n points. The splat
 * lands in the cell containing the point with weight 1 (the density channel)
 * and vel * 1 into the velocity channels, so after the pass a cell holds
 * (count, sum of velocities). w <= 0 or a dead particle is skipped.
 * bvx_gpu_splat_read reads the atlas back (glReadPixels of one side), divides
 * the velocity channels by the density channel, and fills the grid's mass,
 * vel and occ arrays. It returns the number of occupied cells, or -1 if the
 * last fill failed, the output grid is incompatible, or readback fails.
 * The readback is once per frame, CPU-side, and the instance pack follows it. */
int bvx_gpu_splat_fill(BvxGpu *g, int res, const float lo[3], const float hi[3],
                       const float *pos, const float *vel,
                       const unsigned char *alive, int n,
                       const float rot[9], const float center[2],
                       float invw, float aspect, float point_size,
                       float einstein, int lens);
int bvx_gpu_splat_read(BvxGpu *g, BvxGrid *grid);
void bvx_gpu_splat_free(BvxGpu *g);

#endif /* BH_VOX_H */
