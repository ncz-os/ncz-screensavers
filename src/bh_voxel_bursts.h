/* SPDX-License-Identifier: Apache-2.0 */
/* The gas of the supernova remnant and the Type Ia supernova for the fine-cell
 * renderer (core collapse and the gamma-ray burst are in bh_voxel_collapse.h): several hundred thousand cells placed on the filaments of a
 * turbulent flow, and the same cells binned into a voxel volume that gives the
 * diffuse gas between them and its shade. Free expansion keeps the pattern and
 * only scales it, so both are built once. */
#ifndef BH_VOXEL_BURSTS_H
#define BH_VOXEL_BURSTS_H
#include "bh_autotour_subject.h"
#include "bh_exotic_bursts.h"

enum { BVB_LAYERS = 6, BVB_PROGRAMS = 17 };

struct BvbJob; /* cells in the making (bh_voxel_collapse.h) */

typedef struct {
    int ready, scene, variant; /* variant: the kind of star or burst built */
    uint32_t seed;
    unsigned program[BVB_PROGRAMS], vao[BVB_LAYERS], vbo[BVB_LAYERS], empty;
    int count[BVB_LAYERS];
    unsigned volume, noise, fbo, color;
    int width, height;
    struct BvbJob *job;
    int whole;           /* wait for all cells before the frame: a still, not a run */
    float wash;          /* 0..1: the gamma-ray flash over the whole picture */
    int hot;             /* the device is warm: a dimmer wash */
} BhVoxelBursts;

/* The part of the scene time that lies in the current cycle. */
static inline double bvb_time(const BhSceneCfg *cfg, double time) {
    double T = cfg->cycle > 0. ? cfg->cycle : BH_SC_CYCLE[cfg->scene];
    return time - floor(time / T) * T;
}
/* Which cycle that is. */
static inline long bvb_cycle(const BhSceneCfg *cfg, double time) {
    double T = cfg->cycle > 0. ? cfg->cycle : BH_SC_CYCLE[cfg->scene];
    return (long)floor(time / T);
}
/* Camera of the scene: position, view rows (right, up, forward), projection. */
void bvb_camera(const BhSceneCfg *cfg, double time, int w, int h, float jx, float jy,
                const BhTourCamera *tour, /* autotour view, NULL: the scene's own camera */
                float position[3], float view[9], float proj[4]);
/* Builds the scene's programs and gas ahead of the first frame. Returns 0, or
 * -1 when this GPU cannot. */
int bvb_prepare(BhVoxelBursts *v, const BhSceneCfg *cfg, uint32_t seed);
/* Adds the scene to the bound linear float target. Returns 0, or -1 when this
 * GPU cannot. gain scales the light (0.25 for the eight-bit target). */
int bvb_draw(BhVoxelBursts *v, const BhSceneCfg *cfg, double time, int w, int h,
             const float position[3], const float view[9], const float proj[4],
             float quality, float gain, int half_float, unsigned long *cells);
void bvb_free(BhVoxelBursts *v);
#endif
