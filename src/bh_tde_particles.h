/* SPDX-License-Identifier: Apache-2.0 */
/* bh_tde_particles.h - the engine-facing face of design steps A4.1 and A4.2,
 * tidal disruption physics on the GPU for the Black Hole engine.
 *
 * The particle model itself (Lane-Emden body, the ten body types, shape modes,
 * core self-gravity on the CPU, the pseudo-Newtonian acceleration, energy
 * classification, fallback rate) lives in src/bh_tde_gpu.[ch], the port of
 * tools/tde-proto/tde.c. This header is the only name the engine calls: one
 * step-and-draw entry for the render=voxel scene. It exists so the engine never
 * reaches into the model's arrays, and so the option gate, the program build
 * and the failure latch stay in one place.
 *
 * The draw has two looks, both behind render=voxel:
 *
 * - points (the A4.1 physics view): additive points, one per particle.
 * - voxel cubes (the A4.2 look): the debris binned into the shared voxel grid
 *   of src/bh_vox.[ch] by additive point splats into the tiled 2D atlas, then
 *   drawn as shaded instanced cubes with depth testing. This is a styled view:
 *   the physics underneath is the same, the picture is the voxel look
 *   (docs/BLACKHOLE-FIDELITY.md).
 *
 * Default is off. With render=raymarch (the default) the engine does not call
 * any of this, and a scene renders exactly as it did before A4.1.
 */
#ifndef BH_TDE_PARTICLES_H
#define BH_TDE_PARTICLES_H
#include <stdint.h>
#include "bh_tde_gpu.h"
#include "bh_vox.h"

/* Engine-side state for the points path: the model, its GPU program, and a
 * clock. Zero-initialized means "not built"; the engine keeps it in its own
 * State and only ever passes the pointer. */
typedef struct {
    BtgState model;
    BtgGpu gpu;
    int ready;      /* the program built and the buffers uploaded */
    int failed;     /* particle program setup or points draw failed */
    double clock;   /* scene time advanced so far, seconds of scene time */
    int exact;      /* offline capture: no per-frame substep budget */
    /* The A4.2 voxel look: the shared grid, the cube path, and the style.
     * vox_ready marks a usable cube program and instance buffer. vox_failed
     * latches cube program setup failure for this particle model. */
    BvxGrid vox;
    BvxGpu cubes;
    BvxStyle style;
    float thermal[BH_THERMAL_SIZE][3];
    int vox_ready, vox_failed, vox_binned;
    double vox_time;
    /* The packed instances, heap-allocated once and reused. */
    float *vox_inst;
} BhTdeParticles;

/* Body and potential for the scene. The preset picks one of the ten bodies,
 * beta the penetration factor (1.4 is the prototype's sun-like default, 1 the
 * marginal-disruption value the bound-fraction test uses). potential is BTG_PW
 * (the Paczynski-Wiita form the shader runs) or BTG_NEWTON. seed makes a run
 * repeat. Returns 0 on success. */
int bhtde_init(BhTdeParticles *p, int preset, double beta, int count,
             uint64_t seed, int potential);
/* The same with an explicit body/hole mass ratio (btg_init_ratio). */
int bhtde_init_ratio(BhTdeParticles *p, int preset, double beta, int count,
             uint64_t seed, int potential, double q);
/* Free the GL program and buffers and the particle arrays. Safe on a zeroed
 * struct and safe to call twice. */
void bhtde_destroy(BhTdeParticles *p);

/* Advance by the scene time between two frames and draw the debris as additive
 * points at w x h pixels. Returns 0 when it drew, -1 when the program is not
 * available (software renderer, context that refuses the shader): the caller
 * then leaves the plain pass standing, so the frame is the base's frame.
 *
 * The step is the model's adaptive step, bounded to a fixed number of substeps
 * per frame; if the clock falls behind it catches up over the next frames
 * rather than stalling one. */
int bhtde_frame(BhTdeParticles *p, double bt, int w, int h);

/* Advance the GPU model, bin live particles and draw depth-tested cubes. */
int bhtde_voxel_bin(BhTdeParticles *p, double bt);
int bhtde_draw_voxel(BhTdeParticles *p, double bt, const float mvp[16]);

/* Telemetry for the scene's readout: [time, bound, unbound, fallback],
 * [beta, core, peak, index]. The engine's overlay reads texels, so this is the
 * model's own packing. Returns 0 on success. */
int bhtde_telemetry(const BhTdeParticles *p,
                  float out[BTG_TELEMETRY_TEXELS][4]);

/* The model, for the unit tests and the GL test that hold the physics. */
const BtgState *bhtde_model(const BhTdeParticles *p);
BtgState *bhtde_model_mut(BhTdeParticles *p);

#endif
