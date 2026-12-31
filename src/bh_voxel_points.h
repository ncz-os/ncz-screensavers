/* SPDX-License-Identifier: Apache-2.0 */
/* bh_voxel_points.h - the fine-grained voxel renderer.
 *
 * The scene is drawn as several hundred thousand one- to three-pixel additive
 * cells. Each cell is placed by the vertex shader: an orbit around its hole,
 * then the direction its light reaches the camera from, read from a table of
 * Schwarzschild null geodesics baked at start-up. The first three image
 * orders are drawn, so the far side of a disk arches over the shadow, the
 * second image runs under it, and the third piles up into the photon ring.
 * Cell brightness follows the lens magnification and the relativistic
 * Doppler and gravitational shift of the emitting gas.
 *
 * Nothing is ray marched and the fragment shader is a few instructions, so
 * the cost is set by the cell count, not by the pixel count. bh_voxel_pace.h
 * decides the count, the picture size and the frame rate from the measured
 * load; bvp_limits bounds the memory.
 *
 * A scene added here draws (int)(layer cells * Frame.quality) cells of each
 * layer, from its start, and divides the gain by the share it drew; bakes its
 * cells in random order, once; and takes sizes from the shared emit().
 */
#ifndef BH_VOXEL_POINTS_H
#define BH_VOXEL_POINTS_H

#include "blackhole_scenes.h"

/* What the host knows about the look. Zero-initialized is a usable default. */
typedef struct {
    int palette;         /* index into BH_PALETTES */
    int has_ramp;        /* ramp[] holds the palette's own five stops */
    float ramp[5][3];    /* sRGB, outer disk to inner rim */
    float jet;           /* jet strength, 0 = no jets */
    float wind, wind_speed; /* wind of a quasar without jets, 0 = none */
    float companion;     /* companion star strength, 0 = none */
    float companion_kelvin, companion_size;
    float disk_outer;    /* outer disk radius in r_s, 0 = default */
    float disk_dim;      /* 1 minus the disk-emission setting */
    int galaxy_off;      /* omit the host, retaining the nuclear disk */
    float quality;       /* share of the full cell budget to draw, 0 = full */
    float scale;         /* picture size per side, a share of the output, 0 = full */
    int whole;           /* make all cells before the frame: a still, not a run */
    float exposure;      /* 0 = 1 */
    float beaming;       /* Doppler beaming strength, negative = default 1 */
    float bloom;         /* negative = default 1 */
    float spin_sign;     /* disk rotation sense, 0 = +1 */
    int galaxy_type;     /* a shape, see bvp_galaxy_shape */
    int cubes;           /* the old cube view may stand in when the cells fail */
    int galaxy_host;     /* 0 none, 1 cygnus-a, 2 m87, 3 3c-273, 4 centaurus-a, 5 ton-618 */
} BhVoxelLook;

enum { BVP_PROGRAMS = 10, BVP_GALAXY_SHAPES = 21, BVP_LAYERS = 8, BVP_UNIFORM_CACHE = 40 };

struct BhVoxelBake;

typedef struct {
    int ready, failed, lines;
    int broken;          /* a program did not build */
    unsigned program[BVP_PROGRAMS];
    const char *uniform_name[BVP_PROGRAMS + 3][BVP_UNIFORM_CACHE];
    int uniform_location[BVP_PROGRAMS + 3][BVP_UNIFORM_CACHE];
    int uniform_count[BVP_PROGRAMS + 3];
    unsigned post[3];
    unsigned vao[BVP_LAYERS], vbo[BVP_LAYERS], line_vbo[BVP_LAYERS], empty_vao;
    int pairs[BVP_LAYERS];
    int count[BVP_LAYERS];
    unsigned lens, deflection, ramp;
    unsigned fbo, color, bloom_fbo[2], bloom_color[2];
    int width, height, bloom_width, bloom_height, half_float; /* width, height: of the output */
    int buffer_width, buffer_height, picture_width, picture_height;
    float budget, scale_limit; /* bvp_limits */
    long pixel_limit;
    struct BhVoxelBake *disk_bake, *galaxy_bake;
    int disk_cells;      /* made; 0 while they are */
    int disk_shown, galaxy_shown; /* taken into the picture so far */
    int ramp_palette;
    long galaxy_key;
    int galaxy_body, galaxy_cluster;
    unsigned long cells; /* submitted in the last frame, every image order */
    /* The view of the heaviest hole, for the overlays: its place on screen and
     * shadow radius in half screen heights and the camera range in r_s (zero
     * when it is not in view); the range, the focal factor and the tilt. */
    float hole_at[4], view_rs, view_lens, view_inclination;
    int skip;            /* measurement aid: layers left out */
} BhVoxelPoints;

/* The most this session may use, before bvp_prepare: the share of the cell
 * budget (what is made and kept), the picture size per side and in pixels.
 * 0 = no limit. */
void bvp_limits(BhVoxelPoints *p, float cells, float scale, long pixels);
/* The picture size for a scale, inside the limits. */
void bvp_picture(const BhVoxelPoints *p, int out_w, int out_h, float scale, int *w, int *h);
/* Cells are still being made: frame times say little yet. */
int bvp_filling(const BhVoxelPoints *p);
/* Build the programs and the targets ahead of the first frame. Returns 0, or
 * -1 when this GPU cannot (then every bvp_frame fails too). */
int bvp_prepare(BhVoxelPoints *p, int width, int height);
/* Draw one frame into the bound draw framebuffer. Returns 0, or -1 when the
 * renderer is unavailable (the caller picks what to draw instead). */
int bvp_frame(BhVoxelPoints *p, const BhSceneCfg *config, const BhVoxelLook *look,
              double time, int width, int height, float inclination,
              float jitter_x, float jitter_y);
void bvp_free(BhVoxelPoints *p);
/* Galaxy shapes by name: the nine --galaxy-type values in their order, then
 * multi-arm, weak-bar, ringed-bar, starburst and e0 to e7. -1 if unknown. */
int bvp_galaxy_shape(const char *name);
const char *bvp_galaxy_name(int shape);

/* The geodesic table, exposed for the unit test: impact parameter (r_s) of
 * the image of order-continued angle psi for an emitter at radius r (r_s),
 * the cosine of the emission angle from the outward radial direction, and
 * the magnification. rows * columns * 4 floats; returns 0 or -1. */
enum { BVP_LENS_COLUMNS = 256, BVP_LENS_ROWS = 64, BVP_DEFLECTION_SIZE = 256 };
int bvp_lens_table(float *table, float *deflection);

#endif
