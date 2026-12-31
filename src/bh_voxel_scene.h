/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_VOXEL_SCENE_H
#define BH_VOXEL_SCENE_H

#include "bh_tde_particles.h"
#include "blackhole_scenes.h"
#include "bh_voxel_points.h"

/* The body/hole mass ratio of the cube tidal disruption. A sun-like star around
 * a million-sun hole (q = 1e-6) is 0.01 tidal radii wide: after pericenter its
 * debris stays in a few cells, leaves the frame and does not come back within a
 * cycle. The cube view is artistic, so it uses a much lighter hole: the bound
 * half returns and wraps around it in view. */
#define BH_VOXEL_TDE_RATIO 0.01

typedef struct {
    BvxGpu cubes;
    BhTdeParticles tde;
    unsigned fbo, color, depth;
    int width, height, failed;
    float *disk, *shadow, *outer;
    int disk_count, shadow_count, outer_count;
    int tde_attempted, tde_ready;
    int exact; /* offline capture: advance the debris to the requested time */
    long tde_cycle;
    double fallback;
    unsigned volume;
    unsigned char *volume_data;
    float volume_origin[4], volume_min[3], volume_max[3];
    double volume_time;
    int volume_valid, volume_present;
    /* The fine-cell renderer and the look the host last set for it. The
     * cube fields above serve the fallback when it is unavailable. */
    BhVoxelPoints points;
    BhVoxelLook look;
    int look_set;
} BhVoxelScene;

/* Palette, jets, companion and quality for the frames that follow. */
void bh_voxel_look(BhVoxelScene *voxel, const BhVoxelLook *look);
int bh_voxel_frame(BhVoxelScene *voxel, const BhSceneCfg *config,
                   double time, int width, int height, int jets, float inclination,
                   const float color[3], float jitter_x, float jitter_y);
/* Bind the requested frame's volume on the active texture unit. On failure,
 * clear the 3D texture binding and return -1. */
int bh_voxel_volume(BhVoxelScene *voxel, const BhSceneCfg *config, double time);
void bh_voxel_free(BhVoxelScene *voxel);

#endif
