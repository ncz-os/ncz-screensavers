/* SPDX-License-Identifier: Apache-2.0 */
#include "bh_voxel_scene.h"
#include "ncz_gl.h"
#include <stdio.h>
#include <stdlib.h>
#include "bh_voxel_disk_density.h"
#include "bh_compact.h"

enum {
    DISK_RADIUS = 13, VOXEL_DISK = 720, VOXEL_SHADOW = 320,
    VOXEL_OUTER = 900, VOXEL_STARS = 220, VOXEL_JETS = 280, VOXEL_COMPACT = 640
};

static void cube(float *out, int i, float x, float y, float z, float size,
                 float r, float g, float b)
{
    float *cell = out + BVX_INSTANCE_FLOATS * i;
    cell[0] = x; cell[1] = y; cell[2] = z; cell[3] = size;
    /* The voxel target writes display colors directly. Bake a gamma-2
     * transfer into the instance colors to keep cool cells visible. */
    cell[4] = sqrtf(r); cell[5] = sqrtf(g); cell[6] = sqrtf(b); cell[7] = 1.f;
}

static int build_scene(BhVoxelScene *v, const BhSceneCfg *cfg, const float color[3])
{
    char error[256] = {0};
    if (bvx_gpu_init(&v->cubes, VOXEL_OUTER, error, sizeof error)) {
        fprintf(stderr, "blackhole: voxel program: %s\n", error);
        return -1;
    }
    v->disk = malloc(VOXEL_DISK * BVX_INSTANCE_FLOATS * sizeof(float));
    v->shadow = malloc(VOXEL_SHADOW * BVX_INSTANCE_FLOATS * sizeof(float));
    v->outer = malloc(VOXEL_OUTER * BVX_INSTANCE_FLOATS * sizeof(float));
    if (!v->disk || !v->shadow || !v->outer) {
        fprintf(stderr, "[diag] blackhole voxel scene instance allocation failed\n");
        free(v->disk);
        free(v->shadow);
        free(v->outer);
        v->disk = v->shadow = v->outer = NULL;
        bvx_gpu_destroy(&v->cubes);
        return -1;
    }

    float phase_seed = (float)(cfg->seed % 8191u);
    float planck[BH_THERMAL_SIZE][3];
    bh_thermal_bake(planck);
    for (int y = -DISK_RADIUS; y <= DISK_RADIUS; ++y)
        for (int x = -DISK_RADIUS; x <= DISK_RADIUS; ++x) {
            float r = hypotf(x, y) / DISK_RADIUS;
            if (r < .28f || r > 1.f) continue;
            float phi = atan2f(y, x);
            float density = 1.f + diskStructClumps(13.f*r, phi, phase_seed, 1.f, 0.f) +
                            diskStructStreams(13.f*r, phi, phase_seed, 1.f, 0.f);
            float lane = fminf(1.05f, .53f * density);
            float noise = (float)bhs_u(cfg->seed, y, x + DISK_RADIUS);
            if (noise > .52f + .43f * lane) continue;
            float z = (noise - .5f) * (.08f + .18f * r);
            int heat = (int)((BH_THERMAL_SIZE - 1) * (.1f + .64f * (.28f / r)));
            float brightness = fmaxf(1.f, fmaxf(planck[heat][0],
                                               fmaxf(planck[heat][1], planck[heat][2])));
            float glow = (.23f + .76f * powf(.28f / r, 1.1f)) * lane *
                         (.72f + .40f*noise) / brightness;
            cube(v->disk, v->disk_count++, (float)x / DISK_RADIUS, (float)y / DISK_RADIUS,
                 z, .97f / DISK_RADIUS,
                 glow * color[0] * planck[heat][0],
                 glow * color[1] * planck[heat][1],
                 glow * color[2] * planck[heat][2]);
        }
    for (int z = -3; z <= 3; ++z)
        for (int y = -3; y <= 3; ++y)
            for (int x = -3; x <= 3; ++x)
                if (x*x + y*y + z*z <= 13)
                    cube(v->shadow, v->shadow_count++, x*.067f, y*.067f,
                         z*.067f, .068f, 0.f, 0.f, 0.f);

    int outer_count = cfg->scene == BH_SC_GALAXY ? VOXEL_OUTER :
                      VOXEL_STARS + (cfg->scene == BH_SC_QUASAR ? VOXEL_JETS : bhc_scene(cfg->scene) ? VOXEL_COMPACT : 0);
    for (int i = 0; i < outer_count; ++i) {
        float u = (float)bhs_u(cfg->seed, i, 90);
        float a = (float)bhs_u(cfg->seed, i, 91);
        float q = (float)bhs_u(cfg->seed, i, 92);
        if (bhc_scene(cfg->scene) && i < VOXEL_COMPACT) {
            float c[7];
            bhc_cube(cfg, i, c);
            cube(v->outer, v->outer_count++, c[0], c[1], c[2], c[3], c[4], c[5], c[6]);
        } else if (cfg->scene == BH_SC_GALAXY) {
            float r = .08f + .91f * u;
            float theta = 6.2831853f * (i % 3) / 3.f + 5.7f * r + .8f * (a - .5f);
            float l = .18f + .36f * q * (1.f - r);
            cube(v->outer, v->outer_count++, r * cosf(theta), r * sinf(theta),
                 (a - .5f) * (.10f + .07f * r), .016f + .01f * q,
                 l * (.65f + .35f * a), l * .60f, l);
        } else if (cfg->scene == BH_SC_QUASAR && i < VOXEL_JETS) {
            float z = .21f + 1.12f * u;
            float r = (.028f + .105f * u) * sqrtf(q);
            float theta = 6.2831853f * a + 12.f * u;
            float l = (.2f + .65f * (1.f - u)) * (.4f + .6f * q);
            cube(v->outer, v->outer_count++, r * cosf(theta), r * sinf(theta),
                 i % 2 ? z : -z, .026f, .46f * l, .74f * l, l);
        } else {
            float l = .12f + .40f * q * q;
            cube(v->outer, v->outer_count++, (u - .5f) * 4.7f, (a - .5f) * 2.7f,
                 -3.f, .004f + .009f * q, .76f * l, .84f * l, l);
        }
    }
    return 0;
}

static int target(BhVoxelScene *v, int w, int h)
{
    if (!v->fbo) glGenFramebuffers(1, &v->fbo);
    if (!v->color) glGenRenderbuffers(1, &v->color);
    if (!v->depth) glGenRenderbuffers(1, &v->depth);
    glBindFramebuffer(GL_FRAMEBUFFER, v->fbo);
    if (v->width == w && v->height == h) return 0;
    v->width = v->height = 0;
    glBindRenderbuffer(GL_RENDERBUFFER, v->color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, v->color);
    glBindRenderbuffer(GL_RENDERBUFFER, v->depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, v->depth);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (glGetError() != GL_NO_ERROR || status != GL_FRAMEBUFFER_COMPLETE) return -1;
    v->width = w;
    v->height = h;
    return 0;
}

static void matrix(float m[16], float sx, float sy, float scale, float angle,
                   float tilt, float x, float y, float z)
{
    float sn = sinf(angle), cs = cosf(angle), st = sinf(tilt), ct = cosf(tilt);
    const float packed[] = {
        sx*cs*scale, sy*sn*ct*scale, -.18f*sn*st*scale, 0,
        -sx*sn*scale, sy*cs*ct*scale, -.18f*cs*st*scale, 0,
        0, -sy*st*scale, -.18f*ct*scale, 0,
        sx*x, sy*y, -.18f*z, 1
    };
    memcpy(m, packed, sizeof packed);
}

static int tde_scene(BhVoxelScene *v, const BhSceneCfg *cfg,
                     const BhSceneFrame *scene, double time, double *model_time)
{
    double duration = cfg->cycle > 0. ? cfg->cycle : BH_SC_CYCLE[BH_SC_TDE];
    long cycle = (long)floor(time / duration);
    /* Use the same cycle for initialization and elapsed time. At a fractional
     * boundary, fmod can return nearly a full cycle after division rounds up. */
    *model_time = fmax(0., time - (double)cycle * duration) * .35;
    int capture = cfg->tidal_strength > 0. && cfg->tidal_regime == BH_TIDAL_CAPTURE;
    if (!capture && v->tde_attempted && cycle == v->tde_cycle) {
        v->tde.exact = v->exact;
        return v->tde_ready ? 0 : -1;
    }
    bhtde_destroy(&v->tde);
    v->tde_attempted = 1;
    v->tde_cycle = cycle;
    v->fallback = 0.;
    if (capture) {
        v->tde_ready = v->volume_valid = v->volume_present = 0;
        return -1;
    }
    double beta = scene->tidal_beta > 0. ? scene->tidal_beta : 1.0;
    v->tde_ready = bhtde_init_ratio(&v->tde, 1, beta, 1024, cfg->seed, BTG_PW,
                                    BH_VOXEL_TDE_RATIO) == 0;
    v->tde.exact = v->exact;
    return v->tde_ready ? 0 : -1;
}

/* Upload density and the density-weighted cell velocity in a compact RGBA8
 * volume. Segment traversal also receives
 * the bounds of occupied cells so empty rays skip it before any texture read. */
int bh_voxel_volume(BhVoxelScene *v, const BhSceneCfg *cfg, double time)
{
    if (v->volume_valid && v->volume_time == time &&
        !(cfg->tidal_strength > 0. && cfg->tidal_regime == BH_TIDAL_CAPTURE)) {
        glBindTexture(GL_TEXTURE_3D, v->volume);
        return 0;
    }
    v->volume_valid = 0;
    v->volume_present = 0;
    BhSceneFrame scene;
    bh_scene_frame(cfg, time, &scene);
    double model_time;
    if (tde_scene(v, cfg, &scene, time, &model_time) ||
        bhtde_voxel_bin(&v->tde, model_time)) goto unavailable;
    const BvxGrid *grid = &v->tde.vox;
    float unit = (float)(1. / v->tde.model.rs);
    int n = grid->res;
    if (!v->volume_data) {
        v->volume_data = malloc((size_t)grid->cells * 4);
        if (!v->volume_data) goto unavailable;
    }
    int low[3] = {n,n,n}, high[3] = {0,0,0};
    /* The model uses GM = tidal radius = 1. Convert speed into units of c. */
    float velocity_unit = sqrtf((float)v->tde.model.rs * .5f);
    for (int i = 0; i < grid->cells; ++i) {
        float mass = grid->mass[i];
        unsigned char *cell_data = v->volume_data + 4*(size_t)i;
        cell_data[0] = (unsigned char)(255.f * fminf(1.f, sqrtf(mass * 24.f)));
        for (int k = 0; k < 3; ++k) {
            float speed = fmaxf(-1.f, fminf(1.f, grid->vel[3*i+k] * velocity_unit));
            cell_data[k+1] = (unsigned char)(127.5f * (1.f + speed) + .5f);
        }
        if (!cell_data[0]) continue;
        int cell[3] = {i % n, i / n % n, i / (n*n)};
        for (int k = 0; k < 3; ++k) {
            if (cell[k] < low[k]) low[k] = cell[k];
            if (cell[k]+1 > high[k]) high[k] = cell[k]+1;
        }
    }
    v->fallback = btg_fallback_rate(&v->tde.model, v->tde.model.t);

    if (!v->volume) {
        glGenTextures(1, &v->volume);
        glBindTexture(GL_TEXTURE_3D, v->volume);
        glTexStorage3D(GL_TEXTURE_3D, 1, GL_RGBA8, n, n, n);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        if (glGetError() != GL_NO_ERROR) {
            glDeleteTextures(1, &v->volume);
            v->volume = 0;
            goto unavailable;
        }
    } else {
        glBindTexture(GL_TEXTURE_3D, v->volume);
    }
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, n, n, n,
                   GL_RGBA, GL_UNSIGNED_BYTE, v->volume_data);
    if (glGetError() != GL_NO_ERROR) goto unavailable;
    for (int k = 0; k < 3; ++k) {
        v->volume_origin[k] = grid->lo[k] * unit;
        v->volume_min[k] = (grid->lo[k] + low[k] * grid->cell) * unit;
        v->volume_max[k] = (grid->lo[k] + high[k] * grid->cell) * unit;
    }
    v->volume_origin[3] = 1.f / (grid->cell * unit);
    v->volume_present = grid->occupied > 0;
    v->volume_time = time;
    v->volume_valid = 1;
    return 0;

unavailable:
    glBindTexture(GL_TEXTURE_3D, 0);
    return -1;
}

int bh_voxel_frame(BhVoxelScene *v, const BhSceneCfg *cfg,
                   double time, int w, int h, int jets, float inclination,
                   const float color[3], float jitter_x, float jitter_y)
{
    if (v->failed || w < 1 || h < 1) return -1;
    if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        return -1;
    if (!v->points.failed && !getenv("NCZ_BH_VOXEL_CUBES")) {
        BhVoxelLook look = v->look;
        if (!v->look_set) look.palette = 1;
        if (!jets && cfg->scene != BH_SC_JETS && cfg->scene != BH_SC_QUASAR)
            look.jet = 0.f; /* in those two the jets are the subject */
        look.whole = v->exact;
        if (!bvp_frame(&v->points, cfg, &look, time, w, h, inclination, jitter_x, jitter_y)) {
            if (cfg->scene == BH_SC_TDE) {
                BhSceneFrame scene;
                bh_scene_frame(cfg, time, &scene);
                double tau = scene.tde2[0];
                int capture = cfg->tidal_strength > 0. && cfg->tidal_regime == BH_TIDAL_CAPTURE;
                v->fallback = !capture && tau > 0. ? pow(1. + tau / 8., -5. / 3.) : 0.;
            }
            return 0;
        }
    }
    /* The cube view is only for a host that asks for it. */
    if (v->look_set && !v->look.cubes && !getenv("NCZ_BH_VOXEL_CUBES")) return -1;
    GLint draw, read, depth;
    glGetIntegerv(GL_DEPTH_BITS, &depth);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    if (!v->cubes.ready && build_scene(v, cfg, color)) {
        v->failed = 1;
        goto fail;
    }
    if (!depth && target(v, w, h)) goto fail;
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glClearColor(.012f, .016f, .029f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    BhSceneFrame scene;
    bh_scene_frame(cfg, time, &scene);
    float sx = fminf(1.f, (float)h / w);
    float sy = fminf(1.f, (float)w / h);
    float tilt = inclination >= 0.f ? inclination : 1.02f + .22f * sinf((float)time * .067f);
    float m[16];
    const float dx = -2.f * jitter_x / w, dy = -2.f * jitter_y / h;
    const float light[3] = {.3f, .55f, .78f};
    float spin = (float)fmod(time * .24, 6.283185307);
    float zoom = cfg->scene == BH_SC_GALAXY ?
                 .77f + .75f * (1.f + sinf((float)time * .085f - 1.f)) : 1.f;
    {
        int jet = cfg->scene == BH_SC_QUASAR;
        int galaxy = cfg->scene == BH_SC_GALAXY;
        matrix(m, sx, sy, galaxy ? zoom : 1.f, galaxy ? spin * .23f : 0.f,
               galaxy ? tilt : 0.f, dx / sx, dy / sy, galaxy ? -1.f : 0.f);
        int skip = jet ? VOXEL_JETS : bhc_scene(cfg->scene) ? VOXEL_COMPACT : 0;
        if (!(galaxy && v->look.galaxy_off) &&
            bvx_gpu_draw(&v->cubes, v->outer + skip * BVX_INSTANCE_FLOATS,
                         v->outer_count - skip, m, light)) goto fail;
        if (jet || bhc_scene(cfg->scene)) {
            matrix(m, sx, sy, 1.f, spin, tilt, dx / sx, dy / sy, 0);
            if (bvx_gpu_draw(&v->cubes, v->outer, skip, m, light)) goto fail;
        }
    }

    int multiple = cfg->scene == BH_SC_BINARY || cfg->scene == BH_SC_MERGER ||
                   cfg->scene == BH_SC_THREE;
    /* The neutron star scenes have no hole and no disk. */
    for (int i = 0; i < (multiple ? 3 : bhc_scene(cfg->scene) ? 0 : 1); ++i) {
        const float *hole = scene.holes + 4*i;
        if (multiple && hole[3] <= .025f) continue;
        float scale = multiple ? .38f * sqrtf(hole[3]) :
                      cfg->scene == BH_SC_GALAXY ? .25f * zoom : .78f;
        float x = multiple ? .060f * hole[0] : 0.f;
        float y = multiple ? .060f * hole[1] * cosf(tilt) : 0.f;
        float z = multiple ? .060f * hole[1] * sinf(tilt) : 0.f;
        matrix(m, sx, sy, scale, spin + i, tilt, x + dx / sx, y + dy / sy, z);
        if ((v->look.disk_dim < 1.f && bvx_gpu_draw(&v->cubes, v->disk, v->disk_count, m, light)) ||
            bvx_gpu_draw(&v->cubes, v->shadow, v->shadow_count, m, light)) goto fail;
    }

    double model_time;
    if (cfg->scene == BH_SC_TDE && !tde_scene(v, cfg, &scene, time, &model_time)) {
        matrix(m, sx, sy, .19f, -.40f, tilt * .54f, dx / sx, dy / sy, 0);
        /* Keep the base scene visible while the debris pass is unavailable. */
        if (!bhtde_draw_voxel(&v->tde, model_time, m))
            v->fallback = btg_fallback_rate(&v->tde.model, v->tde.model.t);
    }

    if (!depth) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, v->fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw);
        glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read);
    }
    glDisable(GL_DEPTH_TEST);
    glUseProgram(0);
    if (glGetError() == GL_NO_ERROR) return 0;

fail:
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw);
    glViewport(0, 0, w, h);
    glDisable(GL_DEPTH_TEST);
    glUseProgram(0);
    return -1;
}

void bh_voxel_look(BhVoxelScene *v, const BhVoxelLook *look)
{
    v->look = *look;
    v->look_set = 1;
}

void bh_voxel_free(BhVoxelScene *v)
{
    bvp_free(&v->points);
    bhtde_destroy(&v->tde);
    bvx_gpu_destroy(&v->cubes);
    free(v->volume_data);
    if (v->volume) glDeleteTextures(1, &v->volume);
    if (v->depth) glDeleteRenderbuffers(1, &v->depth);
    if (v->color) glDeleteRenderbuffers(1, &v->color);
    if (v->fbo) glDeleteFramebuffers(1, &v->fbo);
    free(v->disk);
    free(v->shadow);
    free(v->outer);
}
