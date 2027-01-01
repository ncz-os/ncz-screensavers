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
#include "bh_exotic_binaries.h"
#include "bh_voxel_bursts.h"
#include "bh_autotour_subject.h"
#include "bh_jet_class.h"

typedef struct {
    int shape, arms;
    float scale, pitch; /* RS, radians at one scale length */
} BhGalaxyGeometry;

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
    float disk_inner;    /* inner disk edge in r_s (the ISCO for the spin), 0 = 3 */
    float mini_tilt;     /* tilt of each hole's own disk in degrees, -1 = per hole, 0 = flat */
    /* The ray marcher's eye and lens for this frame, so both engines fly the
     * same path: 0 the cells' own camera, 1 looking at the centre, 2 with
     * eye_right/up/forward given. */
    int eye_mode;
    float eye[3], eye_lens, eye_right[3], eye_up[3], eye_forward[3];
    float disk_dim;      /* 1 minus the disk-emission setting */
    float disk_thick;    /* disk height, 0 = 1 */
    float companion_phase; /* radians added to the companion's orbit */
    int own_jet;           /* the record has a jet: draw it with or without a companion */
    int dormant;           /* the record has no accretion: no gas stream from the companion */
    int companion_feed;    /* BHC_FEED_* of bh_companion.h */
    int stellar_look;      /* 1..3: the X-ray binary disk style, 0: not stellar */
    float jet_scale;     /* jet length, 0 = 1 */
    int jet_class;       /* BHJ_* of bh_jet_class.h, 0 = plain */
    float star_gain;     /* background star brightness, 0 = 1 */
    float star_tint[3];  /* all zero = white */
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
    int variant;         /* colliding-winds: 0 the pinwheel, 1 the nested arcs */
    int touring;         /* the autotour owns the camera: tour is this frame's view */
    BhTourCamera tour;
} BhVoxelLook;

enum { BVP_PROGRAMS = 10, BVP_GALAXY_SHAPES = 21, BVP_LAYERS = 9, BVP_UNIFORM_CACHE = 40 };

struct BhVoxelBake;

struct BhCompact;
typedef struct BhVoxelBinaries BhVoxelBinaries; /* bh_voxel_binaries.h */

typedef struct {
    int ready, failed, lines;
    int broken;          /* a program did not build */
    unsigned program[BVP_PROGRAMS];
    const char *uniform_name[BVP_PROGRAMS + 5][BVP_UNIFORM_CACHE];
    int uniform_location[BVP_PROGRAMS + 5][BVP_UNIFORM_CACHE];
    int uniform_count[BVP_PROGRAMS + 5];
    unsigned post[5]; /* the three glow passes, then the bent sky and its blocks */
    unsigned lens_fbo, lens_color;
    int lens_w, lens_h;
    unsigned vao[BVP_LAYERS], vbo[BVP_LAYERS], line_vbo[BVP_LAYERS], empty_vao;
    int pairs[BVP_LAYERS];
    int count[BVP_LAYERS];
    unsigned lens, deflection, ramp;
    unsigned fbo, color, bloom_fbo[2], bloom_color[2];
    int at_x, at_y; /* where the picture goes in the target */
    int width, height, bloom_width, bloom_height, half_float; /* width, height: of the output */
    int buffer_width, buffer_height, picture_width, picture_height;
    float budget, scale_limit; /* bvp_limits */
    long pixel_limit;
    struct BhVoxelBake *disk_bake, *galaxy_bake;
    int disk_cells;      /* made; 0 while they are */
    int disk_shown, galaxy_shown; /* taken into the picture so far */
    int ramp_palette;
    float ramp_stops[5][3]; /* the palette's own stops in the current ramp */
    long galaxy_key;
    int galaxy_body, galaxy_cluster;
    BhGalaxyGeometry galaxy;
    /* The tipped galaxy plane of the last true-size draw: screen height per
     * unit of depth, and the sine that adds perspective. */
    float galaxy_k, galaxy_lean;
    unsigned long cells; /* submitted in the last frame, every image order */
    /* The view of the heaviest hole, for the overlays: its place on screen and
     * shadow radius in half screen heights and the camera range in r_s (zero
     * when it is not in view); the range, the focal factor and the tilt. */
    float hole_at[4], view_rs, view_lens, view_inclination;
    float eye_units; /* drawn camera to what it frames, in the scene's own units */
    struct BhCompact *compact; /* the neutron star scenes, bh_compact_draw.h */
    BhVoxelBinaries *binaries;
    float view_unit;     /* half screen heights per scene unit at the subject, exotic binaries only */
    /* Colliding winds only: where the parts to be named are on screen (-1..1,
     * y up): the star with the stronger wind, the one with the weaker wind,
     * the shock front and the dust. mark_n is 0 in every other scene. */
    float mark[4][2];
    int mark_n;
    int skip;            /* measurement aid: layers left out */
    BhVoxelBursts bursts; /* supernova remnant and Type Ia */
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
/* The light of a sky with no disk, in the palette's color; 0 and untouched for
 * the default palette. */
int bvp_sky_tint(const BhVoxelLook *look, float tint[3]);
/* Draw one frame into the bound draw framebuffer. Returns 0, or -1 when the
 * renderer is unavailable (the caller picks what to draw instead). */
int bvp_frame(BhVoxelPoints *p, const BhSceneCfg *config, const BhVoxelLook *look,
              double time, int width, int height, float inclination,
              float jitter_x, float jitter_y);
/* Programs of the exotic binary scenes, ahead of their first frame. 0 or -1. */
int bvp_binaries_prepare(BhVoxelPoints *p);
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
