/* SPDX-License-Identifier: Apache-2.0 */
/* bh_tde_particles.c - the engine-facing wrapper for the A4.1 particle model.
 *
 * Everything physical is in src/bh_tde_gpu.c (the port of tools/tde-proto/tde.c).
 * This file is the thin layer the Black Hole engine talks to: build once, step
 * and draw each frame, latch a failure so a driver that refuses the program is
 * asked only once.
 */
#include "bh_tde_particles.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef NCZ_TDE_GPU_NO_GL
/* The headless unit test builds without a GL library, as bh_tde_gpu.c does. The
 * frame path cannot reach these calls there: btg_gpu_init fails first. */
#else
#include "ncz_gl.h"
#endif

/* Substeps. A live frame takes a bounded number (the number the per-frame cost
 * report measures the step at) and catches up over later frames. A still has
 * no later frames, so it runs to the requested time, under a ceiling that only
 * stops a runaway. */
enum { BHTDE_MAX_SUBSTEPS = 64, BHTDE_EXACT_SUBSTEPS = 1 << 20 };
/* Frame the box at four tidal radii across. */
static const float BHTDE_FRAME_INV_W = 0.25f;
static const float BHTDE_POINT_SIZE = 2.f;
/* The points' color ramp ends: cool debris where the body was, hot white at
 * the densest particles. The shader ramps between them by particle density. */
static const float BHTDE_RAMP_LO[3] = {0.90f, 0.50f, 0.12f};
static const float BHTDE_RAMP_HI[3] = {1.00f, 0.95f, 0.75f};

int bhtde_init_ratio(BhTdeParticles *p, int preset, double beta, int count,
             uint64_t seed, int potential, double q){
    if(!p) return -1;
    memset(p, 0, sizeof *p);
    if(count <= 0 || count > BTG_MAXN) return -1;
    if(btg_init_ratio(&p->model, preset, beta, count, seed, potential, q) != 0) return -1;
    return 0;
}

int bhtde_init(BhTdeParticles *p, int preset, double beta, int count,
             uint64_t seed, int potential){
    if(preset < 0 || preset >= BTG_BODIES) return -1;
    return bhtde_init_ratio(p, preset, beta, count, seed, potential, btg_bodies[preset].q);
}

void bhtde_destroy(BhTdeParticles *p){
    if(!p) return;
    if(p->ready) btg_gpu_destroy(&p->gpu);
#ifndef NCZ_TDE_GPU_NO_GL
    bvx_gpu_destroy(&p->cubes);
#endif
    bvx_grid_free(&p->vox);
    free(p->vox_inst);
    btg_free(&p->model);
    memset(p, 0, sizeof *p);
}

/* Build the GL program on the first frame that needs it. A failure is latched:
 * a software renderer or a context without transform feedback costs one
 * attempt, not one per frame. */
static int bhtde_begin(BhTdeParticles *p){
    if(p->failed) return -1;
    if(p->ready) return 0;
    char err[256] = {0};
    if(btg_gpu_init(&p->gpu, &p->model, err, (int)sizeof err) != 0){
        fprintf(stderr, "[diag] render=voxel: particle program unavailable (%s)\n",
                err[0] ? err : "no GL context");
        btg_free(&p->model);
        p->failed = 1;
        return -1;
    }
    p->ready = 1;
    p->clock = 0.;
    return 0;
}


static int bhtde_step(BhTdeParticles *p, double bt){
    if(!p || bhtde_begin(p) != 0) return -1;

    double remain = bt - p->clock;
    if(remain < 0.) remain = 0.;
    int steps = 0;
    const int budget = p->exact ? BHTDE_EXACT_SUBSTEPS : BHTDE_MAX_SUBSTEPS;
    while(steps < budget){
        double dt = btg_adaptive_dt(&p->model);
        if(dt > remain) dt = remain;
        if(dt <= 0.) break;
        if(btg_gpu_step(&p->gpu, &p->model, dt) != 0) return -1;
        remain -= dt;
        p->clock += dt;
        steps++;
        if(remain <= 1e-12) break;
    }

    return 0;
}

int bhtde_frame(BhTdeParticles *p, double bt, int w, int h){
    if(bhtde_step(p, bt)) return -1;
#ifndef NCZ_TDE_GPU_NO_GL
    /* A zero-width or zero-height frame (a resize in progress) has no pixels to
     * draw into, and a zero height would divide by zero in the aspect ratio.
     * Skip the frame entirely; the clock has already advanced, so nothing is
     * lost and the next sized frame draws. */
    if (w <= 0 || h <= 0) return 0;
    GLint target;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
    glViewport(0, 0, w, h);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE);              /* additive points */
    glDisable(GL_DEPTH_TEST);

    /* Every location here was looked up once at link time. A -1 (the compiler
     * dropped the uniform) makes the matching glUniform a no-op, which is the
     * correct outcome; nothing below can raise GL_INVALID_OPERATION for it. */
    const BtgGpu *g = &p->gpu;
    glUseProgram(g->draw);
    /* Identity rotation: the model already works in the hole plane. */
    static const float ident[9] = {1.f,0.f,0.f, 0.f,1.f,0.f, 0.f,0.f,1.f};
    glUniformMatrix3fv(g->d_u_rot, 1, GL_FALSE, ident);
    glUniform2f(g->d_u_center, (float)p->model.core_x, (float)p->model.core_y);
    glUniform1f(g->d_u_invw, BHTDE_FRAME_INV_W);
    glUniform1f(g->d_u_aspect, (float)w / (float)h);
    glUniform1f(g->d_u_size, BHTDE_POINT_SIZE);
    glUniform3fv(g->d_u_lo, 1, BHTDE_RAMP_LO);
    glUniform3fv(g->d_u_hi, 1, BHTDE_RAMP_HI);

    glBindVertexArray(g->vao[g->src]);
    glDrawArrays(GL_POINTS, 0, p->model.n);
    glBindVertexArray(0);

    glDisable(GL_BLEND);
    glViewport(0, 0, w, h);
    (void)target;
    /* One check for the whole frame, after the draw: a driver that rejects the
     * pass is latched here, so the next frame falls back to the plain pass
     * instead of repeating a broken draw every frame. */
    GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        fprintf(stderr, "[diag] render=voxel: points draw failed (GL error 0x%x); "
                        "leaving the plain pass\n", (unsigned)err);
        p->failed = 1;
        return -1;
    }
#else
    (void)w; (void)h;   /* unreachable: the program never builds without GL */
#endif
    return 0;
}

int bhtde_telemetry(const BhTdeParticles *p,
                  float out[BTG_TELEMETRY_TEXELS][4]){
    if(!p || !out) return -1;
    btg_pack_telemetry(&p->model, out);
    return 0;
}

/* The cheap cube path downloads the small feedback buffer once and bins on
 * the CPU. The GPU atlas path remains available for dense field sources. */
enum { BHTDE_VOX_RES = 24 };

int bhtde_voxel_bin(BhTdeParticles *p, double bt)
{
    if (!p) return -1;
#ifndef NCZ_TDE_GPU_NO_GL
    if (p->vox_binned && p->vox_time == bt) return 0;
    p->vox_binned = 0;
    if (bhtde_step(p, bt) || btg_gpu_download(&p->gpu, &p->model)) return -1;
    if (!p->vox.mass) {
        const float lo[3] = {-5.f, -5.f, -5.f}, hi[3] = {5.f, 5.f, 5.f};
        if (bvx_grid_init(&p->vox, BHTDE_VOX_RES, lo, hi)) return -1;
    }
    bvx_grid_clear(&p->vox);
    const BtgState *model = &p->model;
    if (bvx_grid_bin(&p->vox, model->pos, model->vel, model->n, model->alive) < 0)
        return -1;
    p->vox_time = bt;
    p->vox_binned = 1;
    return 0;

#else
    (void)bt;
    return -1;
#endif
}

#ifndef NCZ_TDE_GPU_NO_GL
/* The thermal table is linear and can exceed 1, and the cube target stores
 * display values: unconverted, the dense core clips to white and the thin
 * stream is black. Keep the hue, take the brightness from the cell's size on
 * the density ramp with a floor for the stream, and apply the disk's gamma-2
 * transfer. */
static void bhtde_display_colors(float *inst, int count){
    float densest = 0.f;
    for(int i = 0; i < count; i++){
        const float *c = inst + (size_t)i * BVX_INSTANCE_FLOATS + 4;
        float m = fmaxf(c[0], fmaxf(c[1], c[2]));
        if(m > densest) densest = m;
    }
    for(int i = 0; i < count; i++){
        float *c = inst + (size_t)i * BVX_INSTANCE_FLOATS + 4;
        float m = fmaxf(c[0], fmaxf(c[1], c[2]));
        if(!(m > 0.f)) continue;
        float light = .25f + .75f * sqrtf(m / densest);
        for(int k = 0; k < 3; k++) c[k] = sqrtf(c[k] / m * light);
    }
}
#endif

int bhtde_draw_voxel(BhTdeParticles *p, double bt, const float mvp[16])
{
    if (!p || p->vox_failed || bhtde_voxel_bin(p, bt)) return -1;
#ifndef NCZ_TDE_GPU_NO_GL
    if (!p->vox_ready) {
        const int cap = p->vox.cells;
        char error[256] = {0};
        p->vox_inst = malloc((size_t)cap * BVX_INSTANCE_FLOATS * sizeof(float));
        if (!p->vox_inst) return -1;
        if (bvx_gpu_init(&p->cubes, cap, error, sizeof error)) {
            free(p->vox_inst);
            p->vox_inst = NULL;
            p->vox_failed = 1;
            return -1;
        }
        const BtgBody *body = &btg_bodies[p->model.preset];
        bvx_style_from_palette(&p->style, body->lo, body->hi, 3000.f, 12000.f);
        p->style.size = .71f;
        bh_thermal_bake(p->thermal);
        p->vox_ready = 1;
    }
    int count = bvx_pack_instances(&p->vox, &p->style, p->vox_inst, p->vox.cells, p->thermal);
    bhtde_display_colors(p->vox_inst, count);
    const float light[3] = {.3f, .55f, .78f}, hole[2] = {0.f, 0.f};
    bvx_gpu_lens_set(&p->cubes, hole, (float)(2. * p->model.rs));
    return bvx_gpu_draw(&p->cubes, p->vox_inst, count, mvp, light);
#else
    (void)mvp;
    return -1;
#endif
}

const BtgState *bhtde_model(const BhTdeParticles *p){
    return p ? &p->model : NULL;
}

BtgState *bhtde_model_mut(BhTdeParticles *p){
    return p ? &p->model : NULL;
}
