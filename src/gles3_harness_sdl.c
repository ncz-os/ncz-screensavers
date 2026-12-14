/* SPDX-License-Identifier: Apache-2.0 */
/* SDL3 window, ANGLE context and presentation for the Black Hole engine. */

#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef _WIN32
#include "ncz_linux_relaunch.h"
extern char **environ;
#endif
#include <SDL3/SDL_events.h>
#include <string.h>
#ifdef _WIN32
#include "ncz_windows_parent.h"
#else
#include <unistd.h>
#endif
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
#define NCZ_RELAY_ENGINE 1
#include "ncz_saver_relay.h"

#ifdef _WIN32
/* Hybrid laptops: these exported symbols ask the NVIDIA (Optimus) and AMD
 * (PowerXpress) drivers to run this process on the discrete GPU. */
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
#endif
#include "ncz_render.h"
#include "blackhole_readback.h"
#ifndef NCZ_NO_PNG
#include "gles3_harness_png.h"
#endif

#ifdef __APPLE__
#include <objc/message.h>
#include <objc/runtime.h>

/* The macOS screen saver host dismisses on input it receives itself. This
 * engine window sits above the host's window, so in saver mode it must not
 * take the keyboard focus or the mouse events. */
static void saver_let_input_through(SDL_Window *w)
{
    void *ns_window = SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
    if (!ns_window) return;
    ((void (*)(void *, SEL, bool))objc_msgSend)(ns_window, sel_registerName("setIgnoresMouseEvents:"), true);
}

/* Without native fullscreen Spaces the Dock and menu bar stay on screen over
 * the window. Hide them while the standalone app is fullscreen. */
static void hide_dock_and_menu_bar(void)
{
    void *app = ((void *(*)(void *, SEL))objc_msgSend)((void *)objc_getClass("NSApplication"), sel_registerName("sharedApplication"));
    if (!app) return;
    enum { kHideDock = 1 << 1, kHideMenuBar = 1 << 3 };
    ((void (*)(void *, SEL, unsigned long))objc_msgSend)(app, sel_registerName("setPresentationOptions:"), kHideDock | kHideMenuBar);
}
#endif

#ifndef GL_FRAMEBUFFER_SRGB_EXT
#define GL_FRAMEBUFFER_SRGB_EXT 0x8DB9
#endif

extern struct xscreensaver_function_table HACK_TABLE;
extern void ncz_hack_preinit(int argc, char **argv) __attribute__((weak));
extern int ncz_hack_fixed_render_size(int w, int h, int *rw, int *rh) __attribute__((weak));
extern double ncz_hack_scale_floor(void) __attribute__((weak));
extern double ncz_hack_scene_start_scale(int native_w, int native_h) __attribute__((weak));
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
    double scale;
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

void ncz_harness_die(int code)
{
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
#define NCZ_GPU_DUTY_REST_MAX_NS (100ull * SDL_NS_PER_MS)

static void apply_render_size(int nw, int nh)
{
    int explicit_cap, w, h;
    int cap = ncz_cfg_max_render_height(&explicit_cap);
    if (!explicit_cap) cap = ncz_render_platform_cap(app.renderer, nh);
    ncz_render_size(nw, nh, app.scale, cap, &w, &h);
    if (ncz_hack_fixed_render_size) ncz_hack_fixed_render_size(nw, nh, &w, &h);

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
/* Frame relay (macOS saver): render at relay_w x relay_h in a hidden window and
 * hand every finished frame to the saver view through shared memory, instead
 * of showing a window. See ncz_saver_relay.h. */
static const char *relay_path;
static int relay_w = 1920, relay_h = 1080, relay_fps = 60;
static ncz_sdl_window_args window_args = { .fullscreen = true, .mode = NCZ_DISP_ALL };
static bool watch_parent;
#ifdef _WIN32
static HANDLE parent_at_start;
static void close_parent(void) { CloseHandle(parent_at_start); }
#else
static pid_t parent_at_start;
#endif

static bool parent_gone(void)
{
#ifdef _WIN32
    return watch_parent && !ncz_windows_parent_alive(parent_at_start);
#else
    return watch_parent && getppid() != parent_at_start;
#endif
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
#ifndef _WIN32
            SDL_WaitProcess(child_procs[i], true, &code);
#endif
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
    int mode = ncz_ss_parse(SDL_getenv("NCZ_SECOND_SCREEN"));
    if (mode == NCZ_SS_INVALID) mode = NCZ_SS_DATA;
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
        SDL_setenv_unsafe("NCZ_BLACKHOLE_FIXED_SEED", seed, 1);
    }
    char session[64] = "", role_arg[64] = "";
    if (split && mode == NCZ_SS_DATA) {
        /* The scene process (this one) and its data children share this id through the
         * environment; the engine reads it when its own session option is empty. */
        snprintf(session, sizeof session, "sdl%llx", (unsigned long long)SDL_GetTicksNS());
        SDL_setenv_unsafe("NCZ_SESSION_AUTO", session, 1);
        SDL_setenv_unsafe("NCZ_BLACKHOLE_FACT_LAYOUT", "dual", 1);   /* the data screen carries the facts */
        snprintf(role_arg, sizeof role_arg, "--screen-role=data");
    }
    for (int k = 1; k < n; k++) {
        char dopt[32];
        snprintf(dopt, sizeof dopt, "--display=%d", plan[k]);
        const char **args = ncz_sdl_child_argv_ex(argc, argv, dopt, roles[k] == NCZ_ROLE_DATA ? role_arg : NULL, NULL);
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
#ifdef _WIN32
    snprintf(exe, sizeof exe, "%sblackhole_settings.exe", base);
#else
    snprintf(exe, sizeof exe, "%sblackhole_settings", base);
#endif
    const char *args[] = { exe, NULL };
    SDL_Process *p = SDL_CreateProcess(args, false);
    if (!p) return 1;
    SDL_DestroyProcess(p);
    return 0;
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

#ifdef __APPLE__
#include <ApplicationServices/ApplicationServices.h>
#include <spawn.h>
#include <mach-o/dyld.h>

/* The saver window passes input through to the host and never sees it, so
 * dismissal cannot depend on window events. Poll the session's input counters
 * instead: any key, click or real mouse movement after the grace period ends
 * the saver, and the screen saver host processes are stopped so the session
 * closes instead of leaving a black screen. */
static bool saver_hid_exit(void)
{
    static const CGEventType types[] = { kCGEventKeyDown, kCGEventLeftMouseDown, kCGEventRightMouseDown,
                                         kCGEventOtherMouseDown, kCGEventScrollWheel, kCGEventMouseMoved };
    static uint32_t base[6], armed;
    if (!saver_mode) return false;
    uint32_t now[6];
    for (int i = 0; i < 6; i++) now[i] = CGEventSourceCounterForEventType(kCGEventSourceStateCombinedSessionState, types[i]);
    if (SDL_GetTicksNS() - saver_start_ns < 1500ull * 1000000ull) { memcpy(base, now, sizeof base); armed = 1; return false; }
    if (!armed) { memcpy(base, now, sizeof base); armed = 1; return false; }
    bool hit = false;
    for (int i = 0; i < 5; i++) if (now[i] != base[i]) hit = true;
    if (now[5] - base[5] > 4) hit = true;
    if (!hit) return false;
    char *argv[] = { "/usr/bin/killall", "ScreenSaverEngine", "legacyScreenSaver", NULL };
    pid_t pid;
    posix_spawn(&pid, argv[0], NULL, NULL, argv, environ);
    return true;
}
#else
static bool saver_hid_exit(void) { return false; }
#endif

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

void ncz_harness_splash_present(void)
{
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
    if (ncz_diag_sample_frame(frame, 60) ||
        (app.dump_dir && frame > 0 && frame % app.dump_every == 0))
        report_framebuffer(frame);
    if (relay_path) {
        /* NCZ_RELAY_NOCAPTURE=1 renders without publishing (cost comparison). */
        if (getenv("NCZ_RELAY_NOCAPTURE")) { glFinish(); ncz_relay_count_only(); }
        else ncz_relay_capture();
        ncz_relay_set_state(NCZ_RELAY_STATE_RUNNING);
        return;
    }
    glFinish();
    if (!SDL_GL_SwapWindow(app.window)) sdl_failed("swap window");
}

#ifndef _WIN32
static char **g_relaunch_argv, **g_relaunch_env;
static size_t g_last_slot;
#endif

/* Replace this process with a fresh copy of itself (same pid and arguments), used by
 * scene=random to move on to another scene. Returns only on failure. */
int ncz_harness_relaunch(void)
{
#ifdef _WIN32
    return 0;
#else
    if (!g_relaunch_env) return 0;
#ifdef __APPLE__
    char exe[4096];
    uint32_t sz = sizeof exe;
    if (_NSGetExecutablePath(exe, &sz) != 0) return 0;
#else
    const char *exe = "/proc/self/exe";
#endif
    const char *last = getenv("NCZ_BLACKHOLE_SCENE_LAST");
    char *scene = NULL;
    if (last && SDL_asprintf(&scene, "NCZ_BLACKHOLE_SCENE_LAST=%s", last) < 0) return 0;
    g_relaunch_env[g_last_slot] = scene;
    execve(exe, g_relaunch_argv, g_relaunch_env);
    perror("gles3_harness_sdl: relaunch");
    g_relaunch_env[g_last_slot] = NULL;
    SDL_free(scene);
    return 0;
#endif
}

int main(int argc, char **argv)
{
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
        else if (!strcmp(argv[i], "--warm-cache")) SDL_setenv_unsafe("NCZ_BLACKHOLE_WARM", "1", 1);
        else if (!strncmp(argv[i], "/p", 2) || !strncmp(argv[i], "/P", 2)) { free(engine); return 0; }
        else if (!strncmp(argv[i], "/c", 2) || !strncmp(argv[i], "/C", 2) || !strcmp(argv[i], "--configure")) { free(engine); return launch_settings(); }
        else engine[n++] = argv[i];
    }
    engine[n] = NULL;
    bool fullscreen = window_args.fullscreen;
    saver_mode = window_args.saver;
    if (relay_path) { fullscreen = false; saver_mode = false; watch_parent = true; }
    if (saver_mode && window_args.have_rect) watch_parent = true;
    if (watch_parent) {
#ifdef _WIN32
        parent_at_start = ncz_windows_open_parent();
        if (!parent_at_start) {
            fprintf(stderr, "gles3_harness_sdl: cannot watch parent; exiting\n");
            free(engine);
            return 1;
        }
        atexit(close_parent);
#else
        parent_at_start = getppid();
#endif
    }
    saver_start_ns = SDL_GetTicksNS();
    if (ncz_hack_preinit) {
#ifndef _WIN32
        g_relaunch_argv = argv;
        g_relaunch_env = ncz_linux_relaunch_env(environ, &g_last_slot);
        if (!g_relaunch_env) fprintf(stderr, "gles3_harness_sdl: cannot save relaunch environment\n");
#endif
        ncz_hack_preinit(n, engine);
    }
    int early = ncz_harness_cfg_init(n, engine);
    free(engine);
    if (early >= 0) return early;

    ncz_audio_layer_configure_optin(ncz_harness_opts(), ncz_hack_audio_optin ? (ncz_hack_audio_optin() != 0) : 0);
    SDL_SetHintWithPriority(SDL_HINT_OPENGL_ES_DRIVER, "1", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_FORCE_EGL, "1", SDL_HINT_OVERRIDE);
#ifdef __APPLE__
    /* One engine process runs per display. Native fullscreen Spaces let only
     * the newest fullscreen window draw when "Displays have separate Spaces"
     * is off, so the other display stays black. */
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "0", SDL_HINT_OVERRIDE);
    {
        const char *bp = SDL_GetBasePath();
        static const char *const dirs[] = { "../Frameworks/", "" };
        for (int i = 0; bp && i < 2; i++) {
            char angle[1100];
            snprintf(angle, sizeof angle, "%s%slibANGLE.dylib", bp, dirs[i]);
            if (access(angle, R_OK) == 0) {
                SDL_SetHintWithPriority("SDL_EGL_LIBRARY", angle, SDL_HINT_DEFAULT);
                SDL_SetHintWithPriority("SDL_OPENGL_LIBRARY", angle, SDL_HINT_DEFAULT);
                break;
            }
        }
    }
#endif
    /* A saver must not keep the display awake: SDL otherwise holds a
     * PreventUserIdleDisplaySleep assertion for as long as it runs. */
    if (relay_path || saver_mode) SDL_SetHintWithPriority(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1", SDL_HINT_OVERRIDE);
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
        atexit(kill_children);
    }
    SDL_DisplayID want_display = pick_display();
    SDL_PropertiesID wp = SDL_CreateProperties();
    SDL_SetStringProperty(wp, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "Black Hole");
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, relay_path ? relay_w : 960);
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, relay_path ? relay_h : 540);
    SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_OPENGL_BOOLEAN, true);
    SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true);
    SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN, !relay_path);
    if (relay_path) {
        SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_HIDDEN_BOOLEAN, true);
        SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, false);
    }
    SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, fullscreen);
#ifdef __APPLE__
    if (saver_mode) SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_FOCUSABLE_BOOLEAN, false);
#endif
    if (want_display && !relay_path) {
        SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(want_display));
        SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(want_display));
    }
    app.window = SDL_CreateWindowWithProperties(wp);
    SDL_DestroyProperties(wp);
    if (!app.window) sdl_failed("create window");
#ifdef __APPLE__
    if (saver_mode) saver_let_input_through(app.window);
    else if (fullscreen) hide_dock_and_menu_bar();
#endif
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
                          NCZ_RENDER_TARGET_MS, NCZ_RENDER_REALLOC_FRAMES, NCZ_RENDER_WARMUP_FRAMES);
    if (floor_scale >= 0.25 && floor_scale < app.controller.min_scale)
        app.controller.min_scale = floor_scale;
    app.scale = ncz_render_scale_value(&app.controller);
    configure_dump();

    unsigned long frame = 0;
    bool scene_scale_done = false;
    Uint64 previous = 0;
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ||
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
        if (parent_gone()) break;
        if (n_children && !children_alive_all()) break;
        int w, h;
        if (!SDL_GetWindowSizeInPixels(app.window, &w, &h)) sdl_failed("query drawable size");
        if (w <= 0 || h <= 0 || (SDL_GetWindowFlags(app.window) & SDL_WINDOW_MINIMIZED)) {
            previous = 0;
            SDL_Delay(50);
            continue;
        }
        if (w != app.native_w || h != app.native_h) apply_render_size(w, h);
        if (!scene_scale_done && app.configured) {
            /* The scene is known once the first size is applied: start from the size this GPU can hold it at. */
            scene_scale_done = true;
            if (ncz_hack_scene_start_scale && !ncz_cfg_render_scale_is_set() && ncz_cfg_scale_auto()) {
                double want = ncz_hack_scene_start_scale(w, h);
                if (want > 0.0 && ncz_render_scale_restart(&app.controller, want)) {
                    app.scale = ncz_render_scale_value(&app.controller);
                    apply_render_size(w, h);
                }
            }
        }
        Uint64 start = SDL_GetTicksNS();
        draw_and_swap(frame++);
        Uint64 presented = SDL_GetTicksNS();
        const Uint64 frame_ns = SDL_NS_PER_SECOND / (relay_path ? (Uint64)relay_fps : 60);
        if (!vsync && presented - start < frame_ns) {
            SDL_DelayNS(frame_ns - (presented - start));
            presented = SDL_GetTicksNS();
        }
        /* GPU duty cap: a frame whose work runs past NCZ_GPU_DUTY_FRAME_NS
         * keeps the GPU busy back to back, and on macOS the window server
         * then cannot composite (the whole display looks frozen). Wait for
         * the GPU to drain, then leave it idle for half the frame time
         * (at most NCZ_GPU_DUTY_REST_MAX_NS). The rest is not counted as
         * frame time, so the render-scale controller sees the real cost. */
        Uint64 rest = 0;
        if (presented - start > NCZ_GPU_DUTY_FRAME_NS) {
            glFinish();
            Uint64 busy = SDL_GetTicksNS() - start;
            rest = busy / 2;
            if (rest > NCZ_GPU_DUTY_REST_MAX_NS) rest = NCZ_GPU_DUTY_REST_MAX_NS;
            SDL_DelayNS(rest);
        }
        if (previous) adapt_render((presented - previous) * 1e-6, frame);
        previous = presented + rest;
    }
    fprintf(stderr, "[diag] presented %lu frames\n", frame);
    if (relay_path) {
        unsigned long rf; double rd, cp;
        ncz_relay_stats(&rf, &rd, &cp);
        fprintf(stderr, "[diag] relay frames=%lu read_ms=%.2f copy_ms=%.2f size=%dx%d\n", rf, rd, cp, relay_w, relay_h);
    }
    app_fini();
    return 0;
}
