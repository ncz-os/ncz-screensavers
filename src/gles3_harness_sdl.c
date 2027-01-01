/* SPDX-License-Identifier: Apache-2.0 */
/* SDL3 window, ANGLE context and presentation for the Black Hole engine. */

#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "ncz_linux_relaunch.h"
extern char **environ;
#include <SDL3/SDL_events.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_process.h>
#include <math.h>
#include <SDL3/SDL_video.h>
#include <SDL3/SDL_main.h>
#include <errno.h>
#include <inttypes.h>

#include "ncz_sdl_args.h"
#include "ncz_hack_shim.h"
#include "ncz_preset_io.h"
#include "ncz_harness_cfg.h"
#include "gles3_harness_hooks.h"
#include "ncz_audio_layer.h"
#ifdef NCZ_SDL
/* The engine half of the shader warm-up: the multi-variant pass the harness
 * starts once its context is live. Declared here so the harness and the engine
 * cannot drift apart. */
#include "ncz_sdl_warm.h"
void ncz_bh_warm_all(const NczWarmPlan *plan);
#endif
#define NCZ_RELAY_ENGINE 1
#include "ncz_saver_relay.h"
#include "blackhole_about.h"
#ifdef BH_APP_VIEW
#include "bh_app_host.h"
#endif
#include "blackhole_overlay.h"

#include "ncz_render.h"
#include "blackhole_readback.h"

/* This harness serves Black Hole and, built with NCZ_COLLECTION, the other
 * savers, which carry none of Black Hole's name, menus or about text. */
#ifdef NCZ_COLLECTION
#define HARNESS_IS_BLACKHOLE 0
#else
#define HARNESS_IS_BLACKHOLE 1
#endif

static const char *window_title(void)
{
    if (HARNESS_IS_BLACKHOLE) return "Black Hole";
    const char *name = SDL_getenv("NCZ_WINDOW_TITLE");
    return name && *name ? name : "NCZ Screensavers";
}
#ifndef NCZ_NO_PNG
#include "gles3_harness_png.h"
#endif


#ifndef GL_FRAMEBUFFER_SRGB_EXT
#define GL_FRAMEBUFFER_SRGB_EXT 0x8DB9
#endif

extern struct xscreensaver_function_table HACK_TABLE;
extern void ncz_hack_preinit(int argc, char **argv) __attribute__((weak));
extern int ncz_hack_fixed_render_size(int w, int h, int *rw, int *rh) __attribute__((weak));
extern double ncz_hack_scale_floor(void) __attribute__((weak));
extern double ncz_hack_scene_start_scale(int native_w, int native_h) __attribute__((weak));
/* Frames a second this scene asks for, below the usual 60; 0 = no wish. */
extern int ncz_hack_frame_rate(void) __attribute__((weak));
/* Text at drawable resolution: the hack leaves its overlay for a pass after the
 * upscale (announce the drawable size before the draw, collect after the blit). */
extern void ncz_hack_overlay_native_target(int native_w, int native_h) __attribute__((weak));
extern void ncz_hack_overlay_native_draw(void) __attribute__((weak));
extern int ncz_hack_cover_native_draw(int w, int h) __attribute__((weak));

static const struct xscreensaver_function_table *const hack = &HACK_TABLE;
static struct {
    SDL_Window *window;
    SDL_GLContext context;
    ModeInfo mi;
    bool configured;
    int native_w, native_h;
    GLuint scaled_fbo, scaled_color;
    NczRenderScale controller;
    double scale, thermal_scale;
    /* Frames left whose time is not fed to the render-scale controller: a
     * frame that presented shader-bake progress (ncz_harness_splash_present)
     * measures the compile, not the scene, and the first frames after it
     * still pay for first use of the new program. Fed to the controller, those
     * stalls tripped the severe-overload path and dropped the scale to its
     * floor on every scene change. */
    unsigned compile_skip;
    const char *renderer;
    const char *dump_dir;
    unsigned long dump_every;
} app;

static void kill_children(void);

static void app_fini(void)
{
    kill_children();
    if (app.configured) {
        app.configured = false;
        if (hack->free_cb) hack->free_cb(&app.mi);
    }
    if (app.context) {
        if (app.scaled_fbo) glDeleteFramebuffers(1, &app.scaled_fbo);
        if (app.scaled_color) glDeleteRenderbuffers(1, &app.scaled_color);
        SDL_GL_DestroyContext(app.context);
    }
    if (app.window) SDL_DestroyWindow(app.window);
    if (ncz_relay_active()) ncz_relay_close(1);
    ncz_audio_layer_shutdown();
    SDL_Quit();
}

/* On Windows SDL and the C library each keep their own copy of the environment:
 * what SDL_setenv_unsafe sets, the engine's getenv does not see. Set both. */
static void put_env(const char *name, const char *value)
{
    SDL_setenv_unsafe(name, value, 1);
    setenv(name, value, 1);
}

/* On Windows the Direct3D compiler cannot be stopped, and closing the context
 * waits for every shader build still running: a dismissed saver would stay on
 * the screen for half a minute or longer. Close what the user sees and end the
 * process; Windows takes back the rest. */
static void leave_at_once(int code)
{
    (void)code;
}

void ncz_harness_die(int code)
{
    leave_at_once(code);
    app_fini();
    exit(code);
}

static void sdl_failed(const char *operation)
{
    fprintf(stderr, "gles3_harness_sdl: %s: %s\n", operation, SDL_GetError());
    ncz_harness_die(1);
}

static void hack_init_once(void)
{
    g_harness_initialized = 1;
    xs_compat_apply_var_defaults(hack->opts, hack->defaults_str);
    xs_compat_apply_mode_defaults(&app.mi);
    init_GL(&app.mi);
    app.configured = true;
    hack->init_cb(&app.mi);
    if (hack->reshape_cb)
        hack->reshape_cb(&app.mi, g_harness_width, g_harness_height);
}

#define NCZ_GPU_DUTY_FRAME_NS (33ull * SDL_NS_PER_MS)
/* Render-scale target. On macOS the panels refresh at 60 Hz or more, so the
 * scale is steered to 60 fps. The target also has to stay below the GPU duty
 * cap: the controller only shrinks above 1.10 x target, and frames over the
 * cap draw a rest the controller never sees. */
#define NCZ_HARNESS_WORK 0
#define NCZ_HARNESS_TARGET_MS NCZ_RENDER_TARGET_MS
#define NCZ_HARNESS_PACED_SHARE 800.0
#define NCZ_GPU_DUTY_REST_MAX_NS (100ull * SDL_NS_PER_MS)

static void apply_render_size(int nw, int nh)
{
    int explicit_cap, w, h;
    int cap = ncz_cfg_max_render_height(&explicit_cap);
    if (!explicit_cap) cap = ncz_render_platform_cap(app.renderer, nh);
    ncz_render_size(nw, nh, app.scale, cap, &w, &h);
    if (ncz_hack_fixed_render_size) ncz_hack_fixed_render_size(nw, nh, &w, &h);

    if (app.thermal_scale > 0.0 && app.thermal_scale < 1.0) {
        int tw, th;
        ncz_render_size(nw, nh, app.thermal_scale, cap, &tw, &th);
        if (th < h || tw < w) { w = tw; h = th; }
    }
    bool scaled = w != nw || h != nh;
    bool resized = g_harness_width != w || g_harness_height != h;
    if (scaled && (!app.scaled_fbo || resized)) {
        if (!app.scaled_fbo) {
            glGenFramebuffers(1, &app.scaled_fbo);
            glGenRenderbuffers(1, &app.scaled_color);
        }
        while (glGetError() != GL_NO_ERROR) {}
        glBindFramebuffer(GL_FRAMEBUFFER, app.scaled_fbo);
        glBindRenderbuffer(GL_RENDERBUFFER, app.scaled_color);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                  GL_RENDERBUFFER, app.scaled_color);
        GLenum fb_status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        GLenum fb_error = glGetError();
        if (fb_status != GL_FRAMEBUFFER_COMPLETE || fb_error != GL_NO_ERROR) {
            fprintf(stderr, "gles3_harness_sdl: cannot allocate %dx%d render target (status 0x%x, error 0x%x)\n", w, h, fb_status, fb_error);
            ncz_harness_die(1);
        }
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
    } else if (!scaled && app.scaled_fbo) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &app.scaled_fbo);
        glDeleteRenderbuffers(1, &app.scaled_color);
        app.scaled_fbo = app.scaled_color = 0;
    }
    app.native_w = nw;
    app.native_h = nh;
    g_harness_width = app.mi.xgwa.width = w;
    g_harness_height = app.mi.xgwa.height = h;
    ncz_harness_attach_frame_size(w, h);
    if (!app.configured) hack_init_once();
    else if (resized && hack->reshape_cb) hack->reshape_cb(&app.mi, w, h);
    fprintf(stderr, "[diag] render size %dx%d (window %dx%d, scale %.3f)\n",
            w, h, nw, nh, app.scale);
}

static void adapt_render(double frame_ms, unsigned long frame)
{
    if (app.compile_skip) {
        app.compile_skip--;
        return;
    }
    /* While the hack sizes its own picture, draw at the configured size. */
    static bool own;
    static double before;
    bool now = ncz_hack_sizes_itself && ncz_hack_sizes_itself();
    if (now != own && (own || ncz_cfg_scale_auto())) {
        own = now;
        if (now) before = app.scale;
        if (ncz_render_scale_restart(&app.controller, now ? 1.0 : before)) {
            app.scale = ncz_render_scale_value(&app.controller);
            apply_render_size(app.native_w, app.native_h);
        }
    }
    if (now) return;
    if (ncz_cfg_scale_auto() && ncz_render_scale_update(&app.controller, frame_ms, frame)) {
        app.scale = ncz_render_scale_value(&app.controller);
        apply_render_size(app.native_w, app.native_h);
    }
}

static void configure_dump(void)
{
    const char *dir = ncz_path_env("NCZ_FRAME_DUMP");
    if (!dir || !*dir || !strcmp(dir, "0")) return;
#ifdef NCZ_NO_PNG
    fprintf(stderr, "[dump] NCZ_FRAME_DUMP needs a build with libpng\n");
#else
    if (!SDL_CreateDirectory(dir)) sdl_failed("create frame dump directory");
    app.dump_dir = dir;
    app.dump_every = 60;
    const char *interval = getenv("NCZ_FRAME_DUMP_EVERY");
    if (interval && *interval) {
        char *end;
        errno = 0;
        unsigned long every = strtoul(interval, &end, 10);
        if (!errno && interval[0] != '-' && !*end && every > 0) app.dump_every = every;
        else fprintf(stderr, "[dump] invalid NCZ_FRAME_DUMP_EVERY, using 60\n");
    }
#endif
}

static void report_framebuffer(unsigned long frame)
{
    const int w = app.native_w, h = app.native_h;
    if ((size_t)w > SIZE_MAX / 4 / (size_t)h) ncz_harness_die(1);
    size_t count = (size_t)w * h;
    GLenum error = glGetError();
    unsigned char *pixels = malloc(count * 4);
    if (!pixels || !bh_read_draw_pixels(0, 0, w, h, GL_UNSIGNED_BYTE, pixels)) {
        fprintf(stderr, "gles3_harness_sdl: framebuffer sample failed\n");
        free(pixels);
        ncz_harness_die(1);
    }
    size_t nonblack = 0;
    uint64_t hash = UINT64_C(1469598103934665603);
    for (size_t i = 0; i < count; i++) {
        unsigned char *p = pixels + 4 * i;
        if (p[0] || p[1] || p[2]) nonblack++;
        for (int c = 0; c < 3; c++) hash = (hash ^ p[c]) * UINT64_C(1099511628211);
    }
    fprintf(stderr, "[diag] framebuffer frame=%lu pixels=%zu nonblack=%zu hash=%016" PRIx64
                    " gl_error=0x%x\n", frame, count, nonblack, hash, (unsigned)error);
#ifndef NCZ_NO_PNG
    if (app.dump_dir) {
        size_t stride = (size_t)w * 4;
        unsigned char *row = malloc(stride);
        char *path = NULL;
        if (!row || SDL_asprintf(&path, "%s/frame_%08lx.png", app.dump_dir, frame) < 0)
            ncz_harness_die(1);
        for (int y = 0; y < h / 2; y++) {
            unsigned char *bottom = pixels + (size_t)y * stride;
            unsigned char *top = pixels + (size_t)(h - 1 - y) * stride;
            memcpy(row, top, stride);
            memcpy(top, bottom, stride);
            memcpy(bottom, row, stride);
        }
        int failed = ncz_write_png_rgba(path, pixels, (unsigned)w, (unsigned)h);
        if (!failed) fprintf(stderr, "[dump] wrote %s\n", path);
        free(row);
        SDL_free(path);
        if (failed) ncz_harness_die(1);
    }
#endif
    free(pixels);
}

static bool saver_mode;
/* Shader warm-up (see ncz_sdl_warm.h). --warm-cache keeps its old meaning: the
 * engine compiles the program of this launch and exits. A warm-up that lists
 * scenes compiles them one after another in this process, in a window that is
 * never shown, so the pass cannot cover the screen. */
static NczWarmArgs warm_args;
static NczWarmMode warm_mode = NCZ_WARM_OFF;
static NczWarmPlan warm_plan;
static bool warm_hidden;     /* a warm-up window must stay hidden */
/* Frame relay (macOS saver): render at relay_w x relay_h in a hidden window and
 * hand every finished frame to the saver view through shared memory, instead
 * of showing a window. See ncz_saver_relay.h. */
static const char *relay_path;
static int relay_w = 1920, relay_h = 1080, relay_fps = 60;
static bool about_open;
static int about_scroll;

#define ABOUT_MAX_LINES 128
static int about_lines(char lines[ABOUT_MAX_LINES][BH_CAPTION_MAX + 1])
{
    const char *p = blackhole_about_text();
    int n = 0;
    while (*p && n < ABOUT_MAX_LINES) {
        const char *end = strchr(p, '\n');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if (!len && n < ABOUT_MAX_LINES) lines[n++][0] = 0; /* blank source line */
        while (len && n < ABOUT_MAX_LINES) {
            size_t take = len > 76 ? 76 : len;
            if (take < len) {
                size_t split = take;
                while (split && p[split] != ' ') split--;
                if (split) take = split;
            }
            memcpy(lines[n], p, take);
            lines[n++][take] = 0;
            p += take;
            len -= take;
            while (len && *p == ' ') { p++; len--; }
        }
        p = end ? end + 1 : p + len;
    }
    return n;
}

static void draw_about(int w, int h)
{
    static char lines[ABOUT_MAX_LINES][BH_CAPTION_MAX + 1];
    int total = about_lines(lines), visible = 30;
    int max_scroll = total > visible ? total - visible : 0;
    if (about_scroll > max_scroll) about_scroll = max_scroll;
    glClearColor(0.015f, 0.02f, 0.035f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);
    bho_layout layout = { .font = BHO_FONT_CLASSIC };
    /* Scale the bitmap face so 30 lines fill about 80% of the window height
     * and a 76-column line still fits the width. */
    int fh = bho_font_height(layout.font) + BHO_LINE_GAP, fw = bho_font_width(layout.font);
    int s = (int)(h * 0.8f / (float)(visible * fh));
    if (s * fw * 76 > w * 0.95f) s = (int)(w * 0.95f / (float)(fw * 76));
    if (s < 1) s = 1;
    int cellw = fw * s;
    int pitch = fh * s;
    int count = total - about_scroll;
    if (count > visible) count = visible;
    for (int i = 0; i < count; i++) {
        int block = i / BHO_BLOCK_LINES, row = i % BHO_BLOCK_LINES;
        if (block >= BHO_QINKS) break;
        bho_block *b = &layout.b[block];
        if (row == 0) {
            b->q = BHO_Q_NONE; b->px = bho_font_height(layout.font) * s; b->line_count = 0;
            layout.n = block + 1;
        }
        snprintf(b->lines[row], sizeof b->lines[row], "%s", lines[about_scroll + i]);
        b->line_count = row + 1;
        b->max_chars = 76;
        b->pitch = pitch;
        b->w = 76 * cellw;
        b->x = (w - b->w) / 2.f;
        b->y = (h - visible * pitch) / 2.f + block * BHO_BLOCK_LINES * pitch;
    }
    bho_draw(&layout, w, h);
}
static ncz_sdl_window_args window_args = { .fullscreen = true, .mode = NCZ_DISP_ALL };
static bool watch_parent;
static pid_t parent_at_start;

static bool parent_gone(void)
{
    return watch_parent && getppid() != parent_at_start;
}
#define MAX_CHILD_DISPLAYS 15
static SDL_Process *child_procs[MAX_CHILD_DISPLAYS];
static int n_children;

static bool children_alive_all(void)
{
    for (int i = 0; i < n_children; i++) {
        int code;
        if (SDL_WaitProcess(child_procs[i], false, &code)) return false;
    }
    return true;
}


static void kill_children(void)
{
    for (int i = 0; i < n_children; i++) {
        if (!child_procs[i]) continue;
        int code;
        if (!SDL_WaitProcess(child_procs[i], false, &code)) {
            /* Windows graceful stop may only post WM_CLOSE. Don't block our
             * own exit: the child also watches our process handle. */
            SDL_KillProcess(child_procs[i], false);
            SDL_WaitProcess(child_procs[i], true, &code);
        }
        SDL_DestroyProcess(child_procs[i]);
        child_procs[i] = NULL;
    }
    n_children = 0;
}

static SDL_DisplayID pick_display(void)
{
    int count = 0, idx = 0;
    SDL_DisplayID *ids = SDL_GetDisplays(&count);
    SDL_DisplayID id = 0;
    if (ids && count > 0) {
        ncz_disp_rect rects[64];
        int m = count < 64 ? count : 64;
        for (int i = 0; i < m; i++) {
            SDL_Rect b = { 0, 0, 0, 0 };
            SDL_GetDisplayBounds(ids[i], &b);
            rects[i] = (ncz_disp_rect){ b.x, b.y, b.w, b.h };
        }
        idx = window_args.index;
        if (window_args.have_rect) {
            idx = ncz_disp_match_rect(rects, m, &window_args.rect);
            if (idx < 0) idx = 0;
        } else if (idx < 0 || idx >= m) {
            idx = 0;
        }
        id = ids[idx];
        fprintf(stderr, "[diag] display %d of %d (id %u)\n", idx, count, (unsigned)id);
    }
    SDL_free(ids);
    return id;
}

/* One engine process per display: this process takes the first display and
 * re-launches itself for each other one. */
static void spawn_other_displays(int argc, char **argv)
{
    int count = 0, plan[MAX_CHILD_DISPLAYS + 1], roles[MAX_CHILD_DISPLAYS + 1];
    SDL_DisplayID *ids = SDL_GetDisplays(&count);
    int n = ncz_disp_plan(NCZ_DISP_ALL, -1, count, plan, MAX_CHILD_DISPLAYS + 1);
    /* Several displays: the primary renders the scene, the others show the data panel
     * (NCZ_SECOND_SCREEN=data, the default; mirror and scene both start a scene on each
     * display; off covers the primary only). One display: nothing changes. */
    /* NCZ_SECOND_SCREEN (data, mirror, scene, off) wins when set; otherwise the
     * data-screen setting (default on) picks data or off. */
    const char *ss = SDL_getenv("NCZ_SECOND_SCREEN");
    int mode;
    if (ss && *ss) {
        mode = ncz_ss_parse(ss);
        if (mode == NCZ_SS_INVALID) mode = NCZ_SS_DATA;
    } else {
        const ncz_opts *o = ncz_harness_opts();
        mode = (o && ncz_opts_get(o, "data-screen") && !ncz_opts_get_bool(o, "data-screen")) ? NCZ_SS_OFF
                                                                                             : NCZ_SS_DATA;
    }
    fprintf(stderr, "[diag] second screen mode %d\n", mode);
    int split = 0;
    if (n > 1 && ids) {
        SDL_DisplayID primary = SDL_GetPrimaryDisplay();
        int pidx = 0;
        for (int i = 0; i < count; i++) if (ids[i] == primary) pidx = i;
        n = ncz_ss_assign(plan, roles, n, pidx, mode);
        split = 1;
    } else {
        for (int i = 0; i < n; i++) roles[i] = NCZ_ROLE_SCENE;
    }
    SDL_free(ids);
    if (split && mode == NCZ_SS_MIRROR && !SDL_getenv("NCZ_BLACKHOLE_FIXED_SEED")) {
        /* mirror: every process uses the same launch seed (children inherit the environment) */
        char seed[16];
        snprintf(seed, sizeof seed, "%u", (unsigned)(SDL_GetTicksNS() % 2147483646u) + 1u);
        put_env("NCZ_BLACKHOLE_FIXED_SEED", seed);
    }
    char session[64] = "", role_arg[64] = "";
    if (split && mode == NCZ_SS_DATA) {
        /* The scene process (this one) and its data children share this id through the
         * environment; the engine reads it when its own session option is empty. */
        /* Keep an id set earlier: the scene latches it on its first frame, so data
         * screens started later (re-entering fullscreen) must read the same feed. */
        const char *have = SDL_getenv("NCZ_SESSION_AUTO");
        if (have && *have) snprintf(session, sizeof session, "%s", have);
        else snprintf(session, sizeof session, "sdl%llx", (unsigned long long)SDL_GetTicksNS());
        put_env("NCZ_SESSION_AUTO", session);
        put_env("NCZ_BLACKHOLE_FACT_LAYOUT", "dual");   /* the data screen carries the facts */
        snprintf(role_arg, sizeof role_arg, "--screen-role=data");
    }
    for (int k = 1; k < n; k++) {
        char dopt[32];
        snprintf(dopt, sizeof dopt, "--display=%d", plan[k]);
        /* --fullscreen last: a parent started with --windowed must not pass that on. */
        const char **args = ncz_sdl_child_argv_ex(argc, argv, dopt, roles[k] == NCZ_ROLE_DATA ? role_arg : NULL, "--fullscreen");
        if (!args) { fprintf(stderr, "[diag] out of memory launching display %d\n", plan[k]); break; }
        SDL_Process *p = SDL_CreateProcess(args, false);
        free(args);
        if (!p) { fprintf(stderr, "[diag] could not start engine for display %d: %s\n", plan[k], SDL_GetError()); continue; }
        child_procs[n_children++] = p;
    }
    window_args.index = n ? plan[0] : 0;
}
static Uint64 saver_start_ns;
static float saver_mx, saver_my;
static bool saver_moved;

static int launch_settings(void)
{
    char exe[1024];
    const char *base = SDL_GetBasePath();
    if (!base) return 1;
    snprintf(exe, sizeof exe, "%sblackhole_settings", base);
    const char *args[] = { exe, NULL };
    SDL_Process *p = SDL_CreateProcess(args, false);
    if (!p) return 1;
    SDL_DestroyProcess(p);
    return 0;
}

/* Started by the store app's idle watcher (the app), not by the system screen
 * saver: the window takes the input that ends it, so no click reaches the apps below. */
static bool idle_viewer(void)
{
    const char *v = SDL_getenv("NCZ_IDLE_VIEWER");
    return saver_mode && v && !strcmp(v, "1");
}

static bool saver_exit_event(const SDL_Event *e)
{
    if (!saver_mode) return false;
    if (SDL_GetTicksNS() - saver_start_ns < 1500ull * 1000000ull) return false;
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_FINGER_DOWN:
        return true;
    case SDL_EVENT_MOUSE_MOTION:
        if (!saver_moved) { saver_mx = e->motion.x; saver_my = e->motion.y; saver_moved = true; return false; }
        return fabsf(e->motion.x - saver_mx) + fabsf(e->motion.y - saver_my) > 12.f;
    default:
        return false;
    }
}

static bool saver_hid_exit(void) { return false; }


int ncz_harness_splash_frame(int *w, int *h)
{
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ||
            (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) ||
            saver_exit_event(&event))
            return 0;
    }
    if (saver_hid_exit()) return 0;
    if (parent_gone()) return 0;
    if (n_children && !children_alive_all()) return 0;
    if (!SDL_GetWindowSizeInPixels(app.window, w, h) || *w <= 0 || *h <= 0) {
        *w = app.native_w;
        *h = app.native_h;
    }
    return 1;
}

/* Frames skipped by the render-scale controller after a bake frame. */
#define NCZ_COMPILE_SKIP_FRAMES 3u

void ncz_harness_splash_present(void)
{
    app.compile_skip = NCZ_COMPILE_SKIP_FRAMES;
    if (relay_path) {
        /* Bake progress frames go to the saver view (it has no window of ours to look at). */
        glFinish();
        ncz_relay_set_state(NCZ_RELAY_STATE_COMPILING);
        ncz_relay_capture_now();
        return;
    }
    glFinish();
    SDL_GL_SwapWindow(app.window);
}

/* A scene that asks for fewer frames than the display refreshes: hold the
 * finished frame until its turn, so that the interval stays even. The turns
 * keep their own clock, because a swap returns at an uneven delay. At 30 a
 * second a turn is a whole number of refreshes (two at 60 Hz, four at 120), so
 * the clock does not drift against the display; 24 show for two and three
 * refreshes in turn at 60 Hz, as a film does. */
static int g_scene_fps;
static Uint64 g_frame_begin, g_frame_busy, g_next_turn;
/* Work time of the last frame, without waits; 0 before the first one, and where
 * the resolution is steered by the interval. */
double ncz_harness_frame_work_ms(void)
{
    return NCZ_HARNESS_WORK ? (double)g_frame_busy * 1e-6 : 0.0;
}
/* Whether the resolution has nothing left to give. */
int ncz_harness_scale_at_floor(void)
{
    return !NCZ_HARNESS_WORK || !ncz_cfg_scale_auto() || app.scale <= app.controller.min_scale + 1e-6;
}
static Uint64 pace_turn_ns(void)
{
    const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(app.window));
    double hz = m ? m->refresh_rate : 0.0;
    if (g_scene_fps >= 30 && hz >= 1.8 * g_scene_fps)
        return (Uint64)((double)SDL_NS_PER_SECOND * floor(hz / g_scene_fps + 0.5) / hz);
    return SDL_NS_PER_SECOND / (Uint64)g_scene_fps;
}
static void pace_before_swap(void)
{
    Uint64 t = SDL_GetTicksNS();
    g_frame_busy = t - g_frame_begin;
    if (!g_scene_fps) return;
    Uint64 turn = pace_turn_ns();
    g_next_turn += turn;
    if (g_next_turn + turn < t || g_next_turn > t + 2 * turn) g_next_turn = t;
    if (t < g_next_turn) SDL_DelayPrecise(g_next_turn - t);
}

static void draw_and_swap(unsigned long frame)
{
    glBindFramebuffer(GL_FRAMEBUFFER, app.scaled_fbo);
    ncz_harness_attach_frame_size(g_harness_width, g_harness_height);
    ncz_audio_layer_tick();
    if (app.scaled_fbo && ncz_hack_overlay_native_target)
        ncz_hack_overlay_native_target(app.native_w, app.native_h);
    hack->draw_cb(&app.mi);
    if (app.scaled_fbo) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, app.scaled_fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, g_harness_width, g_harness_height,
                          0, 0, app.native_w, app.native_h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (app.scaled_fbo && ncz_hack_overlay_native_draw)
        ncz_hack_overlay_native_draw();
    if (ncz_hack_cover_native_draw)
        ncz_hack_cover_native_draw(app.native_w, app.native_h);
#ifdef BH_APP_VIEW
    bh_app_draw(app.window, app.native_w, app.native_h);
#endif
    if (ncz_diag_sample_frame(frame, 60) ||
        (app.dump_dir && frame > 0 && frame % app.dump_every == 0))
        report_framebuffer(frame);
    if (relay_path) {
        if (g_scene_fps) { glFinish(); pace_before_swap(); }
        /* NCZ_RELAY_NOCAPTURE=1 renders without publishing (cost comparison). */
        if (getenv("NCZ_RELAY_NOCAPTURE")) { glFinish(); ncz_relay_count_only(); }
        else ncz_relay_capture();
        if (!g_scene_fps) g_frame_busy = SDL_GetTicksNS() - g_frame_begin;
        ncz_relay_set_state(NCZ_RELAY_STATE_RUNNING);
        return;
    }
    glFinish();
    pace_before_swap();
    if (!SDL_GL_SwapWindow(app.window)) sdl_failed("swap window");
#ifdef BH_APP_VIEW
    bh_app_presented(app.window);
#endif
}

static char **g_relaunch_argv, **g_relaunch_env;
static size_t g_last_slot;

/* Replace this process with a fresh copy of itself (same pid and arguments), used by
 * scene=random to move on to another scene. Returns only on failure. */
int ncz_harness_relaunch(void)
{
    if (!g_relaunch_env) return 0;
    const char *exe = "/proc/self/exe";
    char values[3][128];
    if (!ncz_relaunch_update(g_relaunch_env + g_last_slot, values)) return 0;
    execve(exe, g_relaunch_argv, g_relaunch_env);
    perror("gles3_harness_sdl: relaunch");
    g_relaunch_env[g_last_slot] = NULL;
    return 0;
}

int main(int argc, char **argv)
{
#ifdef BH_APP_VIEW
    bh_app_args(&argc, &argv);
#endif
    for (int i = 1; i < argc; i++) {
        if (HARNESS_IS_BLACKHOLE && !strcmp(argv[i], "--about")) {
            fputs(blackhole_about_text(), stdout);
            return 0;
        }
    }
    char **engine = ncz_sdl_parser_argv(argc, argv);
    if (!engine) { fprintf(stderr, "gles3_harness_sdl: cannot allocate engine arguments\n"); return 1; }
    int n = 1;
    for (int i = 1; i < argc; i++) {
        int consumed = ncz_sdl_window_arg(&window_args, argv[i]);
        if (consumed < 0) {
            fprintf(stderr, "gles3_harness_sdl: invalid display option '%s'\n", argv[i]);
            free(engine);
            return 2;
        }
        if (consumed) continue;
        if (!strcmp(argv[i], "--watch-parent")) watch_parent = true;
        else if (!strncmp(argv[i], "--saver-relay=", 14)) relay_path = argv[i] + 14;
        else if (!strncmp(argv[i], "--relay-size=", 13)) {
            int rw = 0, rh = 0;
            if (sscanf(argv[i] + 13, "%dx%d", &rw, &rh) == 2 && rw >= 64 && rh >= 64 && rw <= 8192 && rh <= 8192) { relay_w = rw; relay_h = rh; }
        } else if (!strncmp(argv[i], "--relay-fps=", 12)) {
            int f = atoi(argv[i] + 12);
            if (f >= 1 && f <= 120) relay_fps = f;
        }
        else if (!strcmp(argv[i], "--warm-cache") || !strncmp(argv[i], "--warm-cache=", 13)) {
            int rc = ncz_sdl_warm_arg(&warm_args, &warm_mode, argv[i]);
            if (rc < 0) {
                fprintf(stderr, "gles3_harness_sdl: malformed warm-cache option '%s'\n", argv[i]);
                free(engine);
                return 2;
            }
            if (rc) {
                /* The engine reads NCZ_BLACKHOLE_WARM for its own pass. */
                put_env("NCZ_BLACKHOLE_WARM", "1");
                continue;
            }
        }
        else if (!strncmp(argv[i], "/p", 2) || !strncmp(argv[i], "/P", 2)) { free(engine); return 0; }
        else if (!strncmp(argv[i], "/c", 2) || !strncmp(argv[i], "/C", 2) || !strcmp(argv[i], "--configure")) { free(engine); return launch_settings(); }
        else engine[n++] = argv[i];
    }
    engine[n] = NULL;
    bool fullscreen = window_args.fullscreen;
    saver_mode = window_args.saver;
    if (relay_path) { fullscreen = false; saver_mode = false; watch_parent = true; }
    if (saver_mode && window_args.have_rect) watch_parent = true;
    if (warm_mode == NCZ_WARM_ALL) {
        /* A warm-up pass compiles shaders; it never shows a window and never
         * covers the screen with the splash. */
        warm_hidden = true;
        if (ncz_warm_plan_init(&warm_plan, warm_mode, warm_args.light, warm_args.lite,
                               warm_args.scenes)) {
            fprintf(stderr, "gles3_harness_sdl: cannot build the warm-cache plan "
                            "(use --warm-cache=all, --warm-cache=light, --warm-cache=lite "
                            "or a scene list)\n");
            free(engine);
            return 2;
        }
        put_env("NCZ_BLACKHOLE_WARM", "1");
        put_env("NCZ_BLACKHOLE_SPLASH", "off");
        fullscreen = false;
        saver_mode = false;
        window_args.mode = NCZ_DISP_SINGLE;
    }
    if (warm_mode == NCZ_WARM_ONE) {
        /* The long-standing single-program warm-cache mode also never shows a
         * window: it compiles one program and exits. */
        warm_hidden = true;
        put_env("NCZ_BLACKHOLE_SPLASH", "off");
    }
    if (watch_parent) {
        parent_at_start = getppid();
    }
    saver_start_ns = SDL_GetTicksNS();
    if (ncz_hack_preinit) {
        g_relaunch_argv = argv;
        g_relaunch_env = ncz_linux_relaunch_env(environ, &g_last_slot);
        if (!g_relaunch_env) fprintf(stderr, "gles3_harness_sdl: cannot save relaunch environment\n");
        ncz_hack_preinit(n, engine);
    }
    int early = ncz_harness_cfg_init(n, engine);
    free(engine);
    if (early >= 0) return early;

    ncz_audio_layer_configure_optin(ncz_harness_opts(), ncz_hack_audio_optin ? (ncz_hack_audio_optin() != 0) : 0);
    bool egl = true;
    SDL_SetHintWithPriority(SDL_HINT_OPENGL_ES_DRIVER, egl ? "1" : "0", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_FORCE_EGL, egl ? "1" : "0", SDL_HINT_OVERRIDE);
    /* A saver must not keep the display awake: SDL otherwise holds a
     * PreventUserIdleDisplaySleep assertion for as long as it runs. */
    if (relay_path || saver_mode) SDL_SetHintWithPriority(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1", SDL_HINT_OVERRIDE);
    if (!HARNESS_IS_BLACKHOLE) SDL_SetHint(SDL_HINT_APP_NAME, "NCZ Screensavers");
    if (!SDL_Init(SDL_INIT_VIDEO)) sdl_failed("initialize video");
    fprintf(stderr, "[diag] SDL video driver=%s\n", SDL_GetCurrentVideoDriver());
    if (!SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES) ||
        !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) ||
        !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0) ||
        !SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8) ||
        !SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8) ||
        !SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8) ||
        !SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8) ||
        !SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 16) ||
        !SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1))
        sdl_failed("configure GLES context");

    if (fullscreen && window_args.mode == NCZ_DISP_ALL) {
        if (!SDL_getenv("NCZ_BLACKHOLE_RELAUNCHED")) spawn_other_displays(argc, argv);
    }
    atexit(kill_children);
    SDL_DisplayID want_display = pick_display();
    SDL_PropertiesID wp = SDL_CreateProperties();
    SDL_SetStringProperty(wp, SDL_PROP_WINDOW_CREATE_TITLE_STRING, window_title());
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, relay_path ? relay_w : 960);
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, relay_path ? relay_h : 540);
    SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_OPENGL_BOOLEAN, true);
    SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true);
    SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN, !relay_path);
    if (relay_path || warm_hidden) {
        SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_HIDDEN_BOOLEAN, true);
        SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, false);
    }
    SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, fullscreen);
    if (want_display && !relay_path) {
        SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(want_display));
        SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(want_display));
    }
#ifdef BH_APP_VIEW
    bh_app_window(wp);
#endif
    app.window = SDL_CreateWindowWithProperties(wp);
    SDL_DestroyProperties(wp);
    if (!app.window) sdl_failed("create window");
    app.context = SDL_GL_CreateContext(app.window);
    if (!app.context || !SDL_GL_MakeCurrent(app.window, app.context)) sdl_failed("create GLES context");
    GLint major = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    if (major < 3) {
        fprintf(stderr, "gles3_harness_sdl: OpenGL ES 3.0 or later is required\n");
        ncz_harness_die(1);
    }
    app.renderer = (const char *)glGetString(GL_RENDERER);
    ncz_render_set_renderer(app.renderer);
    fprintf(stderr, "[diag] GL_VERSION=%s\nRENDERER=%s\n", (const char *)glGetString(GL_VERSION),
            app.renderer ? app.renderer : "unknown");
    if (SDL_GL_ExtensionSupported("GL_EXT_sRGB_write_control")) glDisable(GL_FRAMEBUFFER_SRGB_EXT);
    if (relay_path && ncz_relay_open(relay_path, relay_w, relay_h) != 0) sdl_failed("open frame relay");
    bool vsync = !relay_path && SDL_GL_SetSwapInterval(1);
    if (!vsync) fprintf(stderr, "[diag] vsync unavailable, pacing at 60 Hz: %s\n", SDL_GetError());

    app.scale = ncz_cfg_render_scale();
    if (!ncz_cfg_render_scale_is_set() && !strcmp(ncz_gpu_class_current(), "weak"))
        app.scale = 0.5;
    double floor_scale = ncz_hack_scale_floor ? ncz_hack_scale_floor() : 0.0;
    double start_scale = app.scale;
#if NCZ_HARNESS_WORK
    /* The hack's floor is where sharpness counts for more than 60 frames a second.
     * A scene that cannot hold 30 there goes on down to the reserve floor. */
    double comfort_scale = 0.0;
    {
        int pw = 0, ph = 0;
        if (floor_scale > 0.0 && ncz_cfg_scale_auto() && SDL_GetWindowSizeInPixels(app.window, &pw, &ph) && pw > 0 && ph > 0) {
            double least = sqrt(NCZ_HARNESS_LEAST_PIXELS / ((double)pw * (double)ph));
            if (least < NCZ_RENDER_SCALE_MIN) least = NCZ_RENDER_SCALE_MIN;
            if (least < floor_scale) { comfort_scale = floor_scale; floor_scale = least; }
        }
    }
#endif
    if (!ncz_cfg_render_scale_is_set() && ncz_cfg_scale_auto()) {
        /* Start from a 1080p pixel budget on large panels and let the controller
         * grow toward the configured scale only while frames keep their headroom,
         * instead of starting at native size and walking down. */
        int pw = 0, ph = 0;
        if (SDL_GetWindowSizeInPixels(app.window, &pw, &ph) && pw > 0 && ph > 0) {
            double budget = sqrt(NCZ_RENDER_START_PIXELS / ((double)pw * (double)ph));
            budget = floor(budget / NCZ_RENDER_SCALE_STEP) * NCZ_RENDER_SCALE_STEP;
            if (budget < start_scale) start_scale = budget;
        }
    }
    ncz_render_scale_init(&app.controller, start_scale, floor_scale, app.scale,
                          NCZ_HARNESS_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES, NCZ_RENDER_WARMUP_FRAMES);
    if (floor_scale >= 0.25 && floor_scale < app.controller.min_scale)
        app.controller.min_scale = floor_scale;
#if NCZ_HARNESS_WORK
    ncz_render_scale_reserve(&app.controller, comfort_scale, NCZ_HARNESS_RESERVE_MS);
    int late = 0;
#endif
    app.scale = ncz_render_scale_value(&app.controller);
    configure_dump();

    if (warm_mode == NCZ_WARM_ALL) {
        /* The multi-variant warm-up pass (see ncz_sdl_warm.h). The window is
         * hidden, the splash is off, and every variant is compiled in this
         * process, one after another, each in the cache before the next starts.
         * The pass ends the process: there is no frame loop to run. */
        ncz_bh_warm_all(&warm_plan);
        app_fini();
        return 0;
    }

    unsigned long frame = 0;
    bool scene_scale_done = false;
    Uint64 previous = 0;
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            bool about_key = HARNESS_IS_BLACKHOLE && event.type == SDL_EVENT_KEY_DOWN && !saver_mode &&
                (event.key.key == SDLK_F1 ||
                 (event.key.key == SDLK_SLASH && (event.key.mod & SDL_KMOD_SHIFT)));
#ifdef BH_APP_VIEW
            /* The app has its own help and credits; this text is another system's. */
            about_key = false;
#endif
#ifdef BH_APP_VIEW
            if (!about_open && !about_key && bh_app_event(&event, app.window)) continue;
#endif
            if (about_key) {
                about_open = !about_open;
                about_scroll = 0;
            } else if (event.type == SDL_EVENT_KEY_DOWN && about_open) {
                if (event.key.key == SDLK_ESCAPE || event.key.key == SDLK_F1) {
                    about_open = false;
                } else if (event.key.key == SDLK_UP) about_scroll--;
                else if (event.key.key == SDLK_DOWN) about_scroll++;
                else if (event.key.key == SDLK_PAGEUP) about_scroll -= 10;
                else if (event.key.key == SDLK_PAGEDOWN) about_scroll += 10;
                if (about_scroll < 0) about_scroll = 0;
            } else if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ||
                (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) ||
                saver_exit_event(&event))
                running = false;
        }
        if (!running) break;
        if (relay_path) {
            /* The viewer writes a heartbeat while it is live and visible. Without one the
             * engine pauses after 1 s and exits after 3 s, so a leaked or dead viewer can
             * never keep a helper running (first heartbeat is allowed 30 s: shader bake). */
            double age = ncz_relay_heartbeat_age_ms(30000.0);
            if (age > 3000.0) {
                fprintf(stderr, "[diag] relay heartbeat stale exit age_ms=%.0f frames=%lu\n", age, frame);
                app_fini();
                return NCZ_RELAY_EXIT_STALE;
            }
            if (age > 1000.0) { previous = 0; SDL_Delay(50); continue; }
        }
        if (saver_hid_exit()) break;
#ifdef BH_APP_VIEW
        if (bh_app_done()) break;
#endif
        if (parent_gone()) break;
        if (n_children && !children_alive_all()) break;
        int w, h;
        if (!SDL_GetWindowSizeInPixels(app.window, &w, &h)) sdl_failed("query drawable size");
        if (w <= 0 || h <= 0 || (SDL_GetWindowFlags(app.window) & SDL_WINDOW_MINIMIZED)) {
            previous = 0;
            SDL_Delay(50);
            continue;
        }
        double ceiling = 1.0;
        int thermal_fps = 0;
        if (ncz_hack_thermal_limits) ncz_hack_thermal_limits(&ceiling, &thermal_fps);
#if NCZ_HARNESS_WORK
        /* Smallest picture until the fast shader is in; the start size comes back then. */
        if (scene_scale_done && ncz_cfg_scale_auto() && ncz_hack_warming_up && ncz_hack_warming_up() &&
            app.controller.min_scale < ceiling)
            ceiling = app.controller.min_scale;
#endif
        if (w != app.native_w || h != app.native_h || ceiling != app.thermal_scale) {
            app.thermal_scale = ceiling;
#if NCZ_HARNESS_WORK
            if (ncz_cfg_scale_auto() && ncz_render_scale_limit(&app.controller, ceiling))
                app.scale = ncz_render_scale_value(&app.controller);
#endif
            apply_render_size(w, h);
        }
        if (!scene_scale_done && app.configured) {
            /* The scene is known once the first size is applied: start from the size this GPU can hold it at. */
            scene_scale_done = true;
            if (ncz_hack_frame_rate) g_scene_fps = ncz_hack_frame_rate();
            /* Work time, not the interval, steers the resolution of a paced
             * scene; it has to leave room before the frame is due. */
            if (g_scene_fps) app.controller.target_ms = NCZ_HARNESS_PACED_SHARE / g_scene_fps;
            if (ncz_hack_scene_start_scale && !ncz_cfg_render_scale_is_set() && ncz_cfg_scale_auto()) {
                double want = ncz_hack_scene_start_scale(w, h);
                if (want > 0.0 && ncz_render_scale_restart(&app.controller, want)) {
                    app.scale = ncz_render_scale_value(&app.controller);
                    apply_render_size(w, h);
                }
            }
        }
        Uint64 start = SDL_GetTicksNS();
        if (about_open && !saver_mode) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            draw_about(w, h);
            glFinish();
            if (!SDL_GL_SwapWindow(app.window)) sdl_failed("swap window");
            frame++;
        } else {
            g_frame_begin = start;
            draw_and_swap(frame++);
        }
        Uint64 presented = SDL_GetTicksNS();
        Uint64 fps = relay_path ? (Uint64)relay_fps : 60;
        if (thermal_fps && (Uint64)thermal_fps < fps) fps = (Uint64)thermal_fps;
        if (g_scene_fps && (Uint64)g_scene_fps < fps) fps = (Uint64)g_scene_fps;
        const Uint64 frame_ns = SDL_NS_PER_SECOND / fps;
        /* A paced scene already waited for its turn; only a lower cap adds to it. */
        const bool paced = g_scene_fps && fps == (Uint64)g_scene_fps;
        if ((!vsync || thermal_fps) && !paced && presented - start < frame_ns) {
            SDL_DelayPrecise(frame_ns - (presented - start)); /* a plain delay can end past the refresh */
            presented = SDL_GetTicksNS();
        }
        /* GPU duty cap: a frame whose work runs past NCZ_GPU_DUTY_FRAME_NS
         * keeps the GPU busy back to back, and on macOS the window server
         * then cannot composite (the whole display looks frozen). Wait for
         * the GPU to drain, then leave it idle for up to half the frame time
         * (ncz_render_rest_ms). The rest is not counted as frame time, so the
         * render-scale controller sees the real cost. */
        Uint64 rest = 0;
        if ((g_scene_fps ? g_frame_busy : presented - start) > NCZ_GPU_DUTY_FRAME_NS) {
            glFinish();
            Uint64 busy = SDL_GetTicksNS() - start;
#if NCZ_HARNESS_WORK
            rest = (Uint64)(1e6 * ncz_render_rest_ms(1e-6 * (double)busy, 1e-6 * (double)NCZ_GPU_DUTY_FRAME_NS,
                                                     1e-6 * (double)NCZ_GPU_DUTY_REST_MAX_NS));
#else
            rest = busy / 2;
            if (rest > NCZ_GPU_DUTY_REST_MAX_NS) rest = NCZ_GPU_DUTY_REST_MAX_NS;
#endif
            SDL_DelayNS(rest);
        }
#if NCZ_HARNESS_WORK
        /* Warm machines need this most: heat lowers the ceiling, not the control. */
        if (previous) {
            double work = ncz_harness_frame_work_ms(), interval = (double)(presented - previous) * 1e-6;
            adapt_render(thermal_fps ? work : ncz_render_frame_load(&late, work, interval, NCZ_HARNESS_LATE_MS), frame);
        }
#else
        if (previous && app.thermal_scale >= 1.) {
            adapt_render((g_scene_fps ? g_frame_busy : presented - previous) * 1e-6, frame);
            /* Still too slow at the smallest size: a steady 24 instead. */
            if (g_scene_fps > 24 && app.scale <= app.controller.min_scale + 1e-6 &&
                ncz_render_scale_smoothed_ms(&app.controller) > 900.0 / g_scene_fps) {
                fprintf(stderr, "[diag] pacing this scene at 24 frames a second\n");
                g_scene_fps = 24;
                app.controller.target_ms = NCZ_HARNESS_PACED_SHARE / g_scene_fps;
            }
        }
#endif
        previous = presented + rest;
    }
    fprintf(stderr, "[diag] presented %lu frames\n", frame);
    if (relay_path) {
        unsigned long rf; double rd, cp;
        ncz_relay_stats(&rf, &rd, &cp);
        fprintf(stderr, "[diag] relay frames=%lu read_ms=%.2f copy_ms=%.2f size=%dx%d\n", rf, rd, cp, relay_w, relay_h);
    }
#ifdef BH_APP_VIEW
    bh_app_leaving();
#endif
    leave_at_once(0);
    app_fini();
    return 0;
}
