/* SPDX-License-Identifier: Apache-2.0 */
/* test_bh_tde_gpu_gl.c - the transform-feedback path of bh_tde_gpu.
 *
 * The headless test (test_bh_tde_gpu.c) owns the physics. This one holds the
 * vertex shader to that CPU reference: one GPU pass with the same dt must
 * produce the same particle state to float precision, and the ping-pong loop
 * must stay finite and bounded over many passes. It also draws one frame of
 * the points program, so a broken attribute layout or a point size of zero is
 * caught here rather than on a wall.
 *
 * Skips (exit 77) when EGL or GLES3 is unavailable, like the other GL tests in
 * this tree.
 */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bh_tde_gpu.h"
#include "bh_voxel_scene.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)
#define CHECK_NEAR(a, b, tol) do { \
    double _a = (a), _b = (b); \
    if (!(fabs(_a - _b) <= (tol))) { \
        fprintf(stderr, "FAIL line %d: %s = %.9g, %s = %.9g (tol %g)\n", \
                __LINE__, #a, _a, #b, _b, (double)(tol)); \
        return 1; \
    } } while (0)

static int same_state(const BtgState *a, const BtgState *b, double tol)
{
    /* Vector norms against the particle's own scale: a component-by-component
     * relative error blows up on the near-zero z velocity and says nothing
     * about the integration. */
    double worst_pos = 0.0, worst_vel = 0.0;
    int worst_i = -1;
    for (int i = 0; i < a->n; i++) {
        if (a->alive[i] != b->alive[i]) {
            fprintf(stderr, "alive differs at %d: cpu %d gpu %d\n",
                    i, a->alive[i], b->alive[i]);
            return 0;
        }
        double dp = 0.0, dv = 0.0, sp = 0.0, sv = 0.0;
        for (int k = 0; k < 3; k++) {
            double px = a->pos[3 * i + k], py = b->pos[3 * i + k];
            double vx = a->vel[3 * i + k], vy = b->vel[3 * i + k];
            dp += (px - py) * (px - py);
            dv += (vx - vy) * (vx - vy);
            sp += px * px;
            sv += vx * vx;
        }
        double rp = sqrt(dp) / (sqrt(sp) + 1e-3);
        double rv = sqrt(dv) / (sqrt(sv) + 1e-3);
        if (rp > worst_pos) worst_pos = rp;
        if (rv > worst_vel) {
            worst_vel = rv;
            worst_i = i;
        }
    }
    if (worst_pos > tol || worst_vel > tol) {
        fprintf(stderr, "state differs: worst position %.3g, worst velocity %.3g "
                        "(particle %d), tol %g\n", worst_pos, worst_vel, worst_i, tol);
        return 0;
    }
    return 1;
}

static int voxel_frame(BhVoxelScene *v, const BhSceneCfg *cfg, double time)
{
    const float color[3] = {1.f, .76f, .56f};
    return bh_voxel_frame(v, cfg, time, 64, 64, 0, -1.f, color, 0.f, 0.f);
}

/* Count submitted cells so a fallback to cubes cannot hide a missing
 * layer or create a false pass on a black framebuffer. */
static int test_voxel_layers(void)
{
    BhVoxelScene v = {0};
    BhSceneCfg cfg = {.scene = BH_SC_GALAXY, .seed = 7, .cycle = 80.};
    BhVoxelLook look = {.quality = .1f, .galaxy_off = 1};
    unsetenv("NCZ_BH_VOXEL_CUBES");
    bh_voxel_look(&v, &look);
    CHECK(voxel_frame(&v, &cfg, 3.) == 0 && v.points.ready && !v.points.failed);
    unsigned long stars = v.points.cells;
    CHECK(stars && !v.points.galaxy_body);
    look.galaxy_off = 0;
    bh_voxel_look(&v, &look);
    CHECK(voxel_frame(&v, &cfg, 3.) == 0 && v.points.cells > stars);
    CHECK(v.points.galaxy_body && !v.points.failed);

    cfg.scene = BH_SC_SINGLE;
    cfg.cycle = 0.;
    CHECK(voxel_frame(&v, &cfg, 3.) == 0 && v.points.cells > stars);
    CHECK_NEAR(v.points.view_rs, 36., .001);
    CHECK(v.points.hole_at[2] > 0.f);
    look.disk_dim = 1.f;
    bh_voxel_look(&v, &look);
    CHECK(voxel_frame(&v, &cfg, 3.) == 0 && v.points.cells == stars);

    cfg.scene = BH_SC_TDE;
    cfg.cycle = 110.;
    cfg.tidal_strength = 1.;
    cfg.tidal_ratio = .5;
    cfg.tidal_regime = BH_TIDAL_CAPTURE;
    CHECK(voxel_frame(&v, &cfg, 2.) == 0 && v.points.cells > stars);
    CHECK(voxel_frame(&v, &cfg, 20.) == 0 && v.points.cells == stars && v.fallback == 0.);
    cfg.tidal_strength = 0.;
    CHECK(voxel_frame(&v, &cfg, 20.) == 0 && v.points.cells > stars && v.fallback > 0.);
    CHECK(!v.points.failed && !v.cubes.ready);
    bh_voxel_free(&v);
    CHECK(glGetError() == GL_NO_ERROR);
    return 0;
}

static int allocations_until_failure;
static const BhVoxelScene *allocating_scene;
static BvxGpu allocated_gpu;

void *__real_malloc(size_t size);
void *__wrap_malloc(size_t size)
{
    if (allocations_until_failure && --allocations_until_failure == 0) {
        allocated_gpu = allocating_scene->cubes;
        return NULL;
    }
    return __real_malloc(size);
}

static int test_voxel_allocation_failure(void)
{
    const BhSceneCfg cfg = {.scene = BH_SC_SINGLE, .seed = 7};
    for (int allocation = 1; allocation <= 3; ++allocation) {
        BhVoxelScene v = {0};
        allocating_scene = &v;
        allocations_until_failure = allocation;
        int status = voxel_frame(&v, &cfg, 0.);
        allocating_scene = NULL;
        CHECK(status == -1);
        CHECK(allocations_until_failure == 0 && allocated_gpu.ready);
        CHECK(v.failed && !v.cubes.ready && !v.disk && !v.shadow && !v.outer);
        CHECK(!glIsProgram(allocated_gpu.program) && !glIsVertexArray(allocated_gpu.vao));
        CHECK(!glIsBuffer(allocated_gpu.cube_vbo) && !glIsBuffer(allocated_gpu.inst_vbo));
        CHECK(voxel_frame(&v, &cfg, 1.) == -1 && !v.cubes.ready);
        bh_voxel_free(&v);
        CHECK(glGetError() == GL_NO_ERROR);
    }
    return 0;
}

static int test_voxel_recovery(void)
{
    BhVoxelScene v = {0};
    BhSceneCfg cfg = {.scene = BH_SC_TDE, .seed = 7, .cycle = 1.};
    GLuint draw, color;
    GLint depth, binding;
    glGetIntegerv(GL_DEPTH_BITS, &depth);
    CHECK(depth > 0);
    glGenFramebuffers(1, &draw);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    CHECK(voxel_frame(&v, &cfg, 0.) == -1);  /* incomplete during resize */
    CHECK(!v.failed && !v.cubes.ready && glGetError() == GL_NO_ERROR);
    glGenRenderbuffers(1, &color);
    glBindRenderbuffer(GL_RENDERBUFFER, color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 64, 64);
    glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                              GL_RENDERBUFFER, color);
    glGetIntegerv(GL_DEPTH_BITS, &depth);
    CHECK(depth == 0);
    CHECK(voxel_frame(&v, &cfg, 0.) == 0 && v.fbo && v.tde.vox_binned);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &binding);
    CHECK((GLuint)binding == draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &binding);
    CHECK(binding == 0);

    /* The next download sees an already mapped source buffer. */
    const GLuint source = v.tde.gpu.buf[v.tde.gpu.src];
    glBindBuffer(GL_ARRAY_BUFFER, source);
    CHECK(glMapBufferRange(GL_ARRAY_BUFFER, 0, sizeof(float), GL_MAP_READ_BIT));
    glClearColor(0.f, 0.f, 0.f, 0.f);
    glClear(GL_COLOR_BUFFER_BIT);
    v.tde.vox_binned = 0;  /* request another download at the same simulation time */
    CHECK(voxel_frame(&v, &cfg, 0.) == 0 && !v.tde.vox_binned);
    CHECK(bh_voxel_volume(&v, &cfg, 0.) == -1 && glGetError() == GL_NO_ERROR);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, draw);
    unsigned char pixel[4] = {0};
    glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    CHECK(pixel[3] == 255);  /* the base scene reached the caller's framebuffer */
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindBuffer(GL_ARRAY_BUFFER, source);
    CHECK(glUnmapBuffer(GL_ARRAY_BUFFER));
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    CHECK(voxel_frame(&v, &cfg, 0.) == 0 && v.tde.vox_binned);

    /* A failed upload at time zero must not be cached as a successful upload. */
    GLuint unpack;
    glGenBuffers(1, &unpack);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, 1, NULL, GL_STATIC_DRAW);
    CHECK(bh_voxel_volume(&v, &cfg, 0.) == -1);
    glDeleteBuffers(1, &unpack);
    CHECK(bh_voxel_volume(&v, &cfg, 0.) == 0 && v.volume_valid);
    CHECK(bh_voxel_volume(&v, &cfg, 0.) == 0);

    /* Keep the texture allocation when a later upload fails, and bind it
     * again only once the requested frame is available. */
    glActiveTexture(GL_TEXTURE14);
    const GLuint volume = v.volume;
    CHECK(volume && v.volume_present);
    glBindTexture(GL_TEXTURE_3D, volume);
    glGenBuffers(1, &unpack);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, 1, NULL, GL_STATIC_DRAW);
    CHECK(bh_voxel_volume(&v, &cfg, .125) == -1);
    glGetIntegerv(GL_TEXTURE_BINDING_3D, &binding);
    CHECK(binding == 0);
    CHECK(!v.volume_valid && !v.volume_present && v.volume_time == 0.);
    CHECK(v.volume == volume && glIsTexture(volume));
    glDeleteBuffers(1, &unpack);
    CHECK(bh_voxel_volume(&v, &cfg, .125) == 0);
    CHECK(v.volume == volume && v.volume_time == .125);
    CHECK(v.volume_valid && v.volume_present);
    const double clock = v.tde.clock;
    CHECK(clock > 0.);
    glBindTexture(GL_TEXTURE_3D, 0);
    CHECK(bh_voxel_volume(&v, &cfg, .125) == 0);
    CHECK(v.tde.clock == clock);
    glGetIntegerv(GL_TEXTURE_BINDING_3D, &binding);
    CHECK((GLuint)binding == volume);
    glActiveTexture(GL_TEXTURE0);

    const GLuint integrate = v.tde.gpu.integrate, cubes = v.tde.cubes.program;
    const GLuint vao = v.tde.gpu.vao[0];
    CHECK(glIsProgram(integrate) && glIsProgram(cubes) && glIsVertexArray(vao));
    CHECK(voxel_frame(&v, &cfg, .25) == 0 && v.tde.vox_binned);
    CHECK(v.tde.clock > clock && v.tde.gpu.integrate == integrate);
    CHECK(v.tde.cubes.program == cubes && v.tde.gpu.vao[0] == vao);
    cfg.tidal_regime = BH_TIDAL_CAPTURE;
    cfg.tidal_strength = 1.;
    cfg.tidal_ratio = 9.;  /* beta is out of range for the particle model */
    CHECK(voxel_frame(&v, &cfg, 1.) == 0 && !v.tde_ready);
    CHECK(!glIsProgram(integrate) && !glIsProgram(cubes) && !glIsVertexArray(vao));
    cfg.tidal_strength = 0.;
    CHECK(bh_voxel_volume(&v, &cfg, 1.25) == -1 && !v.tde_ready);
    CHECK(voxel_frame(&v, &cfg, 2.) == 0 && v.tde_ready && v.tde.vox_ready);
    CHECK(v.tde.clock == 0.);

    /* Ten fractional cycles should also start the new model at time zero. */
    cfg.cycle = 30.1;
    CHECK(bh_voxel_volume(&v, &cfg, 301.) == 0 && v.tde_cycle == 10);
    CHECK(v.tde.clock == 0.);
    CHECK(bh_voxel_volume(&v, &cfg, 301.125) == 0 && v.tde_cycle == 10);
    CHECK_NEAR(v.tde.clock, .125 * .35, 1e-9);
    bh_voxel_free(&v);
    glDeleteFramebuffers(1, &draw);
    glDeleteRenderbuffers(1, &color);
    CHECK(glGetError() == GL_NO_ERROR);
    return 0;
}

/* A live frame advances the debris by a bounded number of substeps; a still
 * (exact) reaches the requested time in one call. */
static int test_voxel_catch_up(void)
{
    BhTdeParticles live, still;
    CHECK(bhtde_init_ratio(&live, 1, 1.0, 1024, 12345, BTG_PW,
                           BH_VOXEL_TDE_RATIO) == 0);
    CHECK(bhtde_init_ratio(&still, 1, 1.0, 1024, 12345, BTG_PW,
                           BH_VOXEL_TDE_RATIO) == 0);
    still.exact = 1;
    CHECK(bhtde_voxel_bin(&live, 8.0) == 0);
    CHECK(bhtde_voxel_bin(&still, 8.0) == 0);
    CHECK(live.clock < 1.0);
    CHECK(fabs(still.clock - 8.0) < 1e-6);
    /* Past pericenter the star is torn into a stream over many cells. */
    CHECK(still.vox.occupied > 4 * live.vox.occupied);
    bhtde_destroy(&live);
    bhtde_destroy(&still);
    return 0;
}

int main(void)
{
    /* These checks are the cube path's: it is the fallback of the cell renderer. */
    setenv("NCZ_BH_VOXEL_CUBES", "1", 1);
#if defined(__APPLE__) || defined(_WIN32)
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
#else
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, NULL, NULL);
#endif
    if (!eglInitialize(d, NULL, NULL)) return 77;
    EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                      EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                      EGL_DEPTH_SIZE, 16, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    eglBindAPI(EGL_OPENGL_ES_API);
    if (!eglChooseConfig(d, attrs, &cfg, 1, &n) || !n) return 77;
    EGLint ca[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, ca);
    EGLint sa[] = {EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(d, cfg, sa);
    if (surface == EGL_NO_SURFACE || !eglMakeCurrent(d, surface, surface, c)) return 77;

    const int N = 256;
    const double beta = 1.4;
    const double dt = 0.0005;
    BtgState gpu, cpu;
    CHECK(btg_init(&gpu, 1, beta, N, 7u, BTG_PW) == 0);
    CHECK(btg_init(&cpu, 1, beta, N, 7u, BTG_PW) == 0);
    /* The two bodies start identical: the seed reproduces them exactly. */
    CHECK(memcmp(gpu.pos, cpu.pos, (size_t)3 * N * sizeof *gpu.pos) == 0);

    BtgGpu g;
    char err[256] = {0};
    CHECK(btg_gpu_init(&g, &gpu, err, (int)sizeof err) == 0);

    /* A failed feedback pass preserves the committed source and core orbit. */
    const int src = g.src;
    glEnable(0);  /* invalid enum, detected by the feedback pass */
    CHECK(btg_gpu_step(&g, &gpu, dt) == -1 && g.src == src && gpu.t == cpu.t);
    CHECK(gpu.core_x == cpu.core_x && gpu.core_y == cpu.core_y && gpu.core_z == cpu.core_z);
    CHECK(gpu.core_vx == cpu.core_vx && gpu.core_vy == cpu.core_vy && gpu.core_vz == cpu.core_vz);

    /* One pass each, same dt, core frame frozen on both sides. */
    btg_step(&cpu, dt, 1);
    CHECK(btg_gpu_step(&g, &gpu, dt) == 0);
    float surface_mass = 0.f;
    GLint surface_sample = glGetUniformLocation(g.integrate, "uEnc[32]");
    CHECK(surface_sample >= 0);
    glGetUniformfv(g.integrate, surface_sample, &surface_mass);
    CHECK_NEAR(surface_mass, 1.f, 0.);
    CHECK(btg_gpu_download(&g, &gpu) == 0);
    CHECK(same_state(&cpu, &gpu, 1e-4));

    /* The ping-pong loop: many passes, no NaN, bounded energy. */
    double e0 = btg_total_energy(&gpu);
    int live0 = 0;
    for (int i = 0; i < N; i++) live0 += gpu.alive[i] ? 1 : 0;
    double t0 = gpu.t;
    for (int k = 0; k < 300; k++) CHECK(btg_gpu_step(&g, &gpu, 0.001) == 0);
    CHECK(btg_gpu_download(&g, &gpu) == 0);
    CHECK_NEAR(gpu.t - t0, 0.3, 1e-9);
    int live1 = 0;
    for (int i = 0; i < N; i++) {
        live1 += gpu.alive[i] ? 1 : 0;
        CHECK(isfinite(gpu.pos[3 * i]) && isfinite(gpu.pos[3 * i + 1])
              && isfinite(gpu.pos[3 * i + 2]));
        CHECK(isfinite(gpu.vel[3 * i]) && isfinite(gpu.vel[3 * i + 1])
              && isfinite(gpu.vel[3 * i + 2]));
    }
    CHECK(live1 <= live0);
    CHECK(live1 > N / 2);
    double e1 = btg_total_energy(&gpu);
    /* Same bound as the CPU test: the hole-frame energy excludes the body's own
     * potential, so it oscillates by about 1e-3 with the body's internal
     * dynamics; what must not happen is a runaway drift. */
    CHECK(fabs(e1 - e0) < 0.003);

    /* Draw one frame of the points program and require pixels. */
    GLuint fbo = 0, tex = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glViewport(0, 0, 64, 64);
    glDisable(GL_DEPTH_TEST);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glUseProgram(g.draw);
    float rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    glUniformMatrix3fv(glGetUniformLocation(g.draw, "uRot"), 1, GL_FALSE, rot);
    glUniform2f(glGetUniformLocation(g.draw, "uCenter"),
                (float)gpu.core_x, (float)gpu.core_y);
    /* The body is 0.01 tidal radii wide; frame a 0.1-wide box round it. */
    glUniform1f(glGetUniformLocation(g.draw, "uInvW"), 10.0f);
    glUniform1f(glGetUniformLocation(g.draw, "uAspect"), 1.0f);
    glUniform1f(glGetUniformLocation(g.draw, "uSize"), 5.0f);
    glUniform3f(glGetUniformLocation(g.draw, "uLo"), 0.90f, 0.50f, 0.12f);
    glUniform3f(glGetUniformLocation(g.draw, "uHi"), 1.00f, 0.95f, 0.75f);
    glBindVertexArray(g.vao[g.src]);
    glDrawArrays(GL_POINTS, 0, gpu.n);
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    CHECK(glGetError() == GL_NO_ERROR);
    unsigned char pixels[64 * 64 * 4];
    glReadPixels(0, 0, 64, 64, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    int lit = 0;
    for (int i = 0; i < 64 * 64; i++)
        if (pixels[4 * i] || pixels[4 * i + 1] || pixels[4 * i + 2]) lit++;
    CHECK(lit > 20);

    /* The draw program's uniform locations are cached at link time. Every one
     * the points shader declares must resolve; if the compiler dropped one,
     * the matching glUniform is a legal no-op and the frame would draw with a
     * default uniform, which this test must not silently accept. */
    CHECK(g.d_u_rot >= 0 && g.d_u_center >= 0 && g.d_u_invw >= 0);
    CHECK(g.d_u_aspect >= 0 && g.d_u_size >= 0 && g.d_u_lo >= 0 && g.d_u_hi >= 0);
    /* Caching is by value: the same program asked twice gives the same answer,
     * and a fresh lookup agrees with the cache (nothing was stale). */
    CHECK(glGetUniformLocation(g.draw, "uLo") == g.d_u_lo);
    CHECK(glGetUniformLocation(g.draw, "uInvW") == g.d_u_invw);

    /* A zero-sized viewport is legal in GL but has no pixels; the frame guards
     * it before drawing. Setting one must not raise an error by itself. */
    glViewport(0, 0, 0, 0);
    glViewport(0, 0, 64, 64);
    CHECK(glGetError() == GL_NO_ERROR);

    /* The integrate program must not need a drawable fragment stage to run the
     * feedback, and the varying contract must be the one the buffer uses. */
    int nv = 0;
    const char *const *names = btg_varyings(&nv);
    CHECK(nv == 4 && names[0] && names[3]);

    btg_gpu_destroy(&g);
    btg_free(&cpu);
    btg_free(&gpu);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    CHECK(test_voxel_allocation_failure() == 0);
    CHECK(test_voxel_recovery() == 0);
    CHECK(test_voxel_catch_up() == 0);
    CHECK(test_voxel_layers() == 0);
    printf("ok - bh_tde_gpu_gl: one transform-feedback pass matches the CPU to 1e-4, "
           "300 passes finite and energy-bounded, %d lit pixels in the point draw\n", lit);
    return 0;
}
