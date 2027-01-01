/* SPDX-License-Identifier: Apache-2.0 */
/* _POSIX_C_SOURCE for sigaction + clock_gettime. */
#define _POSIX_C_SOURCE 200809L

/*
 * gles3_harness.c — driver binary for a vendored xscreensaver hack
 *                   running on a Wayland/EGL/GLES3 surface.
 *
 * The hack talks to libGLESv2 directly: no desktop GL, no GLX
 * passthrough, no fixed-function emulation. The shared headers
 * (ncz_gl.h, ncz_hack_shim.h, xscreensaver_compat.h) supply the
 * ModeInfo/ncz_* plumbing every binary shares.
 *
 * Pipeline:
 *
 *   ┌───────────────────────────────────────────────┐
 *   │ gles3_harness.c (this file)                   │
 *   │  - Owns Wayland + EGL + frame loop            │
 *   │  - Calls init_<hack> once                     │
 *   │  - Calls draw_<hack> each frame               │
 *   │  - Calls ncz_gles3_runtime_init() at startup  │
 *   └──────────────┬────────────────────────────────┘
 *                  │
 *                  ▼
 *   ┌───────────────────────────────────────────────┐
 *   │ src/ncz_gl.{h,c} + ncz_hack_shim.{h,c}        │
 *   │  - EGL/GLES3 headers and ModeInfo shims       │
 *   │  - Shader (vertex+fragment, lit, textured)    │
 *   │  - ncz_im_* immediate-mode helpers            │
 *   │  - ncz_mat_stack_* matrix stack               │
 *   │  - nczGLList_* VBO-based gllist upload        │
 *   │  - ncz_dl_* display-list recorder             │
 *   └──────────────┬────────────────────────────────┘
 *                  │
 *                  ▼
 *   ┌───────────────────────────────────────────────┐
 *   │ libGLESv2.so → Mesa panfrost / Mali blob      │
 *   │  - GLES 3.2 native                            │
 *   │  - Mali-G720 GLES 3.2 driver                  │
 *   │  - Outputs to our Wayland wl_egl_window       │
 *   └───────────────────────────────────────────────┘
 *
 * Build: linked against system libwayland-client, libwayland-egl,
 *        libEGL, libGLESv2. Nothing else.
 *
 * Run:   ./boing_gles3
 *
 * Expected on real hardware: rotating "Boing" ball in a colored
 * grid cage, like the 1984 Amiga demo. Quits on any key press.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#include <stdbool.h>
#include <signal.h>
#include <time.h>
#include <errno.h>
#include <poll.h>
#include <math.h>
#include <sys/stat.h>

#include <wayland-client.h>
#include <wayland-egl.h>

#include <EGL/egl.h>
#include <EGL/eglplatform.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>

#include "ncz_gl.h"

/* sRGB write control is an ES extension (EXT_sRGB_write_control); the desktop
 * token is the same value.  Only touch it where the driver exposes it, so the
 * calls cannot raise GL_INVALID_ENUM. */
#ifndef GL_FRAMEBUFFER_SRGB
#define GL_FRAMEBUFFER_SRGB 0x8DB9
#endif
static int srgb_control_available(void) {
    static int v = -1;
    if (v < 0) {
        const char *e = (const char *)glGetString(GL_EXTENSIONS);
        v = (e && strstr(e, "GL_EXT_sRGB_write_control")) ? 1 : 0;
    }
    return v;
}
#include "ncz_hack_shim.h"
#include "ncz_platform.h"
#include "gles3_harness_hooks.h"
#include "gles3_harness.h"
#include <unistd.h>
#include "ncz_linux_relaunch.h"
#include "gles3_harness_png.h"
#include "ncz_harness_cfg.h"
#include "ncz_render.h"
#include "ncz_gpu_guard.h"
#include "ncz_stats.h"
#include "ncz_audio_layer.h"
#include "ncz_feed_render.h"

#include "wayland-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#ifdef HAVE_WP_FRACTIONAL_SCALE
#include "wp-fractional-scale-v1-client-protocol.h"
#endif

/* The vendored hack emits this via its own registration macro
 * (XSCREENSAVER_MODULE_2 or similar). For our pilots we point at
 * the GLES3-native port directly:
 *   - boing_gles3  -> gles3_boing_xscreensaver_function_table
 *   - companion_gles3 -> gles3_companioncube_xscreensaver_function_table
 *
 * The hack's table is what the harness drives via init_cb / draw_cb.
 * HACK_TABLE is set by meson per target. */
#ifndef HACK_TABLE
#define HACK_TABLE gles3boing_xscreensaver_function_table
#endif
extern struct xscreensaver_function_table HACK_TABLE;
static struct xscreensaver_function_table *hack = &HACK_TABLE;

/* ----------------------------------------------------------------------- */
/* Macros                                                                  */
/* ----------------------------------------------------------------------- */

#define DIE(call, expected, fmt, ...)                                      \
    do {                                                                   \
        long long _ret = (long long)(call);                                \
        long long _exp = (long long)(expected);                            \
        if (_ret != _exp) {                                                \
            fprintf(stderr,                                               \
                    "gles3_harness: %s failed at %s:%d: " fmt "\n",       \
                    #call, __FILE__, __LINE__, ##__VA_ARGS__);             \
            ncz_harness_die(1);                                                       \
        }                                                                  \
    } while (0)

/* ----------------------------------------------------------------------- */
/* Application state                                                       */
/* ----------------------------------------------------------------------- */

/* Set for a preview from the settings page: no idle service watches the pointer,
 * so the saver itself ends on a click, the wheel or a real movement. */
#define PTR_EXIT_MOVE 12.   /* surface units; less is a bump of the desk */
#define PTR_EXIT_GRACE 1.   /* s, for the click that started the preview */
struct app {
    /* Window buffer size when the hack draws its text after the upscale: the
     * scene goes into scene_fbo at width x height, the window is out_w x out_h.
     * 0 = the window buffer is width x height. */
    int out_w, out_h;
    int win_w, win_h;               /* size the EGL window was last given */
    GLuint scene_fbo, scene_color;
    int scene_w, scene_h;
    double pointer_x, pointer_y, pointer_since;
    int pointer_exit, pointer_seen;
    struct wl_display              *display;
    struct wl_registry             *registry;
    struct wl_compositor           *compositor;
    struct wl_seat                 *seat;
    struct wl_keyboard             *keyboard;
    struct wl_pointer              *pointer;
    struct wl_output               *output;
    struct zwlr_layer_shell_v1     *layer_shell;
    struct xdg_wm_base             *wm_base;
    struct xdg_surface             *xdg_surface;
    struct xdg_toplevel            *xdg_toplevel;
    int                             pending_w, pending_h;
    struct wl_surface              *surface;
    struct zwlr_layer_surface_v1   *layer_surface;

    struct wl_egl_window *egl_window;
    EGLDisplay  egl_display;
    EGLConfig   egl_config;
    EGLSurface  egl_surface;
    EGLContext  egl_context;

    int width, height;            /* render (buffer) size */
    int nat_w, nat_h;             /* surface (native) size */
    int logical_w, logical_h;     /* surface logical size from configure */
    double rscale, thermal_scale;
    /* Wayland scale handling */
    int output_scale;             /* wl_output scale, default 1 */
    int preferred_buffer_scale;   /* wl_surface preferred_buffer_scale, default 1 */
    uint32_t scale_120;           /* wp_fractional_scale preferred scale, 120 = 1.0 */
#ifdef HAVE_WP_FRACTIONAL_SCALE
    struct wp_fractional_scale_manager_v1 *fractional_manager;
    struct wp_fractional_scale_v1 *fractional_scale;
    uint32_t fractional_manager_name;
#endif
    uint32_t output_name;
    /* Continuous render-scale controller (replaces the old 1.0/0.75/0.5/0.35
     * ladder). See ncz_render.h. */
    NczRenderScale rctrl;
    int rctrl_ready;
    struct wp_viewporter *viewporter;
    struct wp_viewport *viewport;
    struct wl_callback *frame_cb;
    bool frame_in_flight;
    bool configured;
    /* True once the EGL window + surface exist and the first configure has
     * completed, so a scale change can safely resize the live window. This
     * is distinct from `configured`, which is set inside hack_init_once()
     * before the surface is necessarily bindable. */
    bool live;

    volatile sig_atomic_t running;

    /* The ModeInfo we own — passed to init_<hack> / draw_<hack> / etc. */
    ModeInfo mi;
};

static struct app *g_app = NULL;

/* Forward declarations: the render-size helpers are called by listeners lower
 * in the file but defined further down (after ncz_render.h helpers). */
/* Text drawn after the upscale (gles3_blackhole.c, blackhole_native_overlay.h). */
extern void ncz_hack_overlay_native_target(int native_w, int native_h) __attribute__((weak));
extern void ncz_hack_overlay_native_draw(void) __attribute__((weak));
static void apply_render_size(struct app *a, int nw, int nh);
static void commit_render_size(struct app *a);

static void on_signal(int sig) {
    (void)sig;
    if (g_app) g_app->running = 0;
}

/* ----------------------------------------------------------------------- */
/* Wayland registry / seat / keyboard                                      */
/* ----------------------------------------------------------------------- */

static void wm_base_ping(void *d, struct xdg_wm_base *b, uint32_t serial) {
    (void)d;
    xdg_wm_base_pong(b, serial);
}
static const struct xdg_wm_base_listener wm_base_listener = {
    .ping = wm_base_ping,
};

/* Re-derive the render size after a scale preference changed. Only safe once
 * the EGL window and surface exist (`live`); before that the pending scale is
 * simply recorded and the first configure picks it up. Commits only when the
 * buffer size actually changed, so repeated identical events are free. */
static void scale_changed(struct app *a) {
    if (!a->live || a->logical_w <= 0 || a->logical_h <= 0) return;
    int old_w = a->width, old_h = a->height;
    apply_render_size(a, a->logical_w, a->logical_h);
    if (a->width != old_w || a->height != old_h) commit_render_size(a);
}

/* wl_output listener for scale changes.
 *
 * Note: an output that carries a fractional scale also reports integer
 * scale == 1 and preferred_buffer_scale == 1, so this only ever matters on a
 * plain integer-scaled output; the fractional/scale precedence lives in
 * ncz_wayland_effective_scale(). */
static void output_scale(void *d, struct wl_output *o, int32_t scale) {
    struct app *a = d;
    (void)o;
    a->output_scale = scale > 0 ? scale : 1;
    scale_changed(a);
}
static void output_done(void *d, struct wl_output *o) { (void)d; (void)o; }
static void output_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t phys_w, int32_t phys_h, int32_t subpixel, const char *make, const char *model, int32_t transform) {
    (void)d; (void)o; (void)x; (void)y; (void)phys_w; (void)phys_h; (void)subpixel; (void)make; (void)model; (void)transform;
}
static void output_mode(void *d, struct wl_output *o, uint32_t flags, int32_t w, int32_t h, int32_t refresh) {
    (void)d; (void)o; (void)flags; (void)w; (void)h; (void)refresh;
}
static void output_name(void *d, struct wl_output *o, const char *name) { (void)d; (void)o; (void)name; }
static void output_description(void *d, struct wl_output *o, const char *desc) { (void)d; (void)o; (void)desc; }
/* Multi-output mode (second screen, docs/BLACKHOLE-DATA-SCREEN.md). Off unless
 * NCZ_OUTPUT (run on the output of that name) or NCZ_LIST_OUTPUTS (print the
 * outputs and exit) is set; then every output is bound so it can be named. With
 * neither set the first-output-only behaviour above is unchanged. */
#define NCZ_MAX_OUTPUTS 8
static struct ncz_out_slot {
    struct wl_output *o;
    struct app *a;
    uint32_t reg_name;
    char name[64];
    int x, y, w, h;
} g_outs[NCZ_MAX_OUTPUTS];
static int g_nouts;
static int g_multi_out;
static struct wl_output *g_chosen_output;   /* NULL = let the compositor choose */
static void outx_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t sub, const char *make, const char *model, int32_t tr) {
    (void)o; (void)pw; (void)ph; (void)sub; (void)make; (void)model; (void)tr;
    struct ncz_out_slot *s = d; s->x = x; s->y = y;
}
static void outx_mode(void *d, struct wl_output *o, uint32_t flags, int32_t w, int32_t h, int32_t refresh) {
    (void)o; (void)refresh;
    struct ncz_out_slot *s = d;
    if (flags & 1u) { s->w = w; s->h = h; }   /* WL_OUTPUT_MODE_CURRENT */
}
static void outx_done(void *d, struct wl_output *o) { (void)d; (void)o; }
static void outx_scale(void *d, struct wl_output *o, int32_t scale) {
    struct ncz_out_slot *s = d;
    if (s->a && s->a->output == o) { s->a->output_scale = scale > 0 ? scale : 1; scale_changed(s->a); }
}
static void outx_name(void *d, struct wl_output *o, const char *name) {
    (void)o;
    struct ncz_out_slot *s = d;
    snprintf(s->name, sizeof s->name, "%s", name ? name : "");
}
static void outx_description(void *d, struct wl_output *o, const char *desc) { (void)d; (void)o; (void)desc; }
static const struct wl_output_listener outx_listener = {
    .geometry = outx_geometry, .mode = outx_mode, .done = outx_done,
    .scale = outx_scale, .name = outx_name, .description = outx_description,
};
static const struct wl_output_listener output_listener = {
    .geometry = output_geometry,
    .mode = output_mode,
    .done = output_done,
    .scale = output_scale,
    .name = output_name,
    .description = output_description,
};

#ifdef HAVE_WP_FRACTIONAL_SCALE
/* wp_fractional_scale listener: preferred_scale is in 120ths. */
static void fractional_scale_preferred_scale(void *d, struct wp_fractional_scale_v1 *fs, uint32_t scale) {
    struct app *a = d;
    (void)fs;
    a->scale_120 = scale;
    scale_changed(a);
}
static const struct wp_fractional_scale_v1_listener fractional_scale_listener = {
    .preferred_scale = fractional_scale_preferred_scale,
};
#endif

/* wl_surface listener for preferred_buffer_scale (integer fallback). */
static void surface_preferred_buffer_scale(void *d, struct wl_surface *s, int32_t scale) {
    struct app *a = d;
    (void)s;
    a->preferred_buffer_scale = scale > 0 ? scale : 1;
    scale_changed(a);
}
/* Every wl_surface event needs a handler: libwayland aborts the process when
 * the compositor sends an event whose listener slot is NULL, and the compositor
 * sends enter as soon as the surface maps on an output. */
static void surface_enter(void *d, struct wl_surface *s, struct wl_output *o) {
    (void)d; (void)s; (void)o;
}
static void surface_leave(void *d, struct wl_surface *s, struct wl_output *o) {
    (void)d; (void)s; (void)o;
}
#ifdef WL_SURFACE_PREFERRED_BUFFER_TRANSFORM_SINCE_VERSION
static void surface_preferred_buffer_transform(void *d, struct wl_surface *s, uint32_t t) {
    (void)d; (void)s; (void)t;
}
#endif
static const struct wl_surface_listener surface_listener = {
    .enter = surface_enter,
    .leave = surface_leave,
    .preferred_buffer_scale = surface_preferred_buffer_scale,
#ifdef WL_SURFACE_PREFERRED_BUFFER_TRANSFORM_SINCE_VERSION
    .preferred_buffer_transform = surface_preferred_buffer_transform,
#endif
};

static void reg_global(void *d, struct wl_registry *r, uint32_t n,
                       const char *iface, uint32_t v) {
    struct app *a = d;
    if (strcmp(iface, wl_compositor_interface.name) == 0)
        a->compositor = wl_registry_bind(r, n, &wl_compositor_interface, v < 4 ? v : 4);
    else if (strcmp(iface, wl_seat_interface.name) == 0 && !a->seat)
        a->seat = wl_registry_bind(r, n, &wl_seat_interface, v < 7 ? v : 7);
    else if (strcmp(iface, wl_output_interface.name) == 0) {
        /* Bind only the FIRST output. Binding every output and adding a
         * listener to each leaks every proxy after the first (only one is
         * stored, so reg_global_remove and app_fini can never release the
         * rest) and lets the last-announced output's scale overwrite the
         * one that matters. The surface's own wl_surface.enter event tells
         * us the output it is actually on; until then the first is used. */
        if (g_multi_out) {
            if (g_nouts < NCZ_MAX_OUTPUTS) {
                struct ncz_out_slot *sl = &g_outs[g_nouts];
                sl->o = wl_registry_bind(r, n, &wl_output_interface, v < 4 ? v : 4);
                if (sl->o) {
                    sl->a = a; sl->reg_name = n;
                    wl_output_add_listener(sl->o, &outx_listener, sl);
                    g_nouts++;
                }
            }
        } else if (!a->output) {
            struct wl_output *out = wl_registry_bind(r, n, &wl_output_interface, v < 4 ? v : 4);
            if (out) {
                a->output = out;
                a->output_name = n;
                wl_output_add_listener(out, &output_listener, a);
            }
        }
    }
    else if (strcmp(iface, zwlr_layer_shell_v1_interface.name) == 0) {
        if (!getenv("NCZ_NO_LAYER_SHELL"))
            a->layer_shell = wl_registry_bind(r, n,
                                              &zwlr_layer_shell_v1_interface, v < 4 ? v : 4);
    }
    else if (strcmp(iface, wp_viewporter_interface.name) == 0)
        a->viewporter = wl_registry_bind(r, n, &wp_viewporter_interface, 1);
#ifdef HAVE_WP_FRACTIONAL_SCALE
    else if (strcmp(iface, wp_fractional_scale_manager_v1_interface.name) == 0) {
        a->fractional_manager = wl_registry_bind(r, n, &wp_fractional_scale_manager_v1_interface, 1);
        a->fractional_manager_name = n;
    }
#endif
    else if (strcmp(iface, xdg_wm_base_interface.name) == 0) {
        a->wm_base = wl_registry_bind(r, n, &xdg_wm_base_interface, 1);
        xdg_wm_base_add_listener(a->wm_base, &wm_base_listener, a);
    }
}

static void reg_global_remove(void *d, struct wl_registry *r, uint32_t n) {
    (void)r;
    struct app *a = d;
#ifdef HAVE_WP_FRACTIONAL_SCALE
    if (n == a->fractional_manager_name) {
        if (a->fractional_scale) {
            wp_fractional_scale_v1_destroy(a->fractional_scale);
            a->fractional_scale = NULL;
        }
        if (a->fractional_manager) {
            wp_fractional_scale_manager_v1_destroy(a->fractional_manager);
            a->fractional_manager = NULL;
        }
        a->fractional_manager_name = 0;
    }
#endif
    if (n == a->output_name) {
        if (a->output) {
            wl_output_release(a->output);
            a->output = NULL;
        }
        a->output_name = 0;
    }
}

static const struct wl_registry_listener reg_listener = {
    .global = reg_global, .global_remove = reg_global_remove,
};

static void keyh_key(void *d, struct wl_keyboard *k, uint32_t s, uint32_t t,
                     uint32_t key, uint32_t state) {
    (void)k; (void)s; (void)t; (void)key;
    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        struct app *a = d;
        a->running = 0;
    }
}
static void keyh_enter(void *d, struct wl_keyboard *k, uint32_t s,
                       struct wl_surface *sf, struct wl_array *keys) {
    (void)d; (void)k; (void)s; (void)sf; (void)keys;
}
static void keyh_leave(void *d, struct wl_keyboard *k, uint32_t s,
                       struct wl_surface *sf) {
    (void)d; (void)k; (void)s; (void)sf;
}
static void keyh_keymap(void *d, struct wl_keyboard *k, uint32_t f, int fd,
                        uint32_t sz) {
    (void)d; (void)k; (void)f; (void)sz;
    close(fd);
}
static void keyh_modifiers(void *d, struct wl_keyboard *k, uint32_t s,
                           uint32_t md, uint32_t ml, uint32_t lo,
                           uint32_t g) {
    (void)d; (void)k; (void)s; (void)md; (void)ml; (void)lo; (void)g;
}
static void keyh_repeat(void *d, struct wl_keyboard *k, int rate, int delay) {
    (void)d; (void)k; (void)rate; (void)delay;
}
static const struct wl_keyboard_listener kbd_listener = {
    .key = keyh_key, .enter = keyh_enter, .leave = keyh_leave,
    .keymap = keyh_keymap, .modifiers = keyh_modifiers,
    .repeat_info = keyh_repeat,
};

/* A screensaver shows no mouse pointer: give the compositor an empty cursor when the pointer enters. */
static double ptr_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
/* True when pointer input may end this saver. */
static int ptr_ends(const struct app *a) {
    return a->pointer_exit && ptr_now() - a->pointer_since >= PTR_EXIT_GRACE;
}
static void ptr_moved(struct app *a, wl_fixed_t x, wl_fixed_t y) {
    double px = wl_fixed_to_double(x), py = wl_fixed_to_double(y);
    if (!a->pointer_seen || !ptr_ends(a)) {
        a->pointer_x = px;
        a->pointer_y = py;
        a->pointer_seen = 1;
    } else if (hypot(px - a->pointer_x, py - a->pointer_y) >= PTR_EXIT_MOVE) {
        a->running = 0;
    }
}
static void ptr_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *sf,
                      wl_fixed_t x, wl_fixed_t y) {
    (void)sf;
    ptr_moved(d, x, y);
    wl_pointer_set_cursor(p, serial, NULL, 0, 0);
}
static void ptr_leave(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *sf) {
    (void)d; (void)p; (void)s; (void)sf;
}
static void ptr_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {
    (void)p; (void)t;
    ptr_moved(d, x, y);
}
static void ptr_button(void *d, struct wl_pointer *p, uint32_t s, uint32_t t, uint32_t b, uint32_t st) {
    (void)p; (void)s; (void)t; (void)b;
    if (st == WL_POINTER_BUTTON_STATE_PRESSED && ptr_ends(d)) ((struct app *)d)->running = 0;
}
static void ptr_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v) {
    (void)p; (void)t; (void)a; (void)v;
    if (ptr_ends(d)) ((struct app *)d)->running = 0;
}
static void ptr_frame(void *d, struct wl_pointer *p) { (void)d; (void)p; }
static void ptr_axis_source(void *d, struct wl_pointer *p, uint32_t s) { (void)d; (void)p; (void)s; }
static void ptr_axis_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) {
    (void)d; (void)p; (void)t; (void)a;
}
static void ptr_axis_discrete(void *d, struct wl_pointer *p, uint32_t a, int32_t v) {
    (void)d; (void)p; (void)a; (void)v;
}
static const struct wl_pointer_listener ptr_listener = {
    .enter = ptr_enter, .leave = ptr_leave, .motion = ptr_motion, .button = ptr_button,
    .axis = ptr_axis, .frame = ptr_frame, .axis_source = ptr_axis_source,
    .axis_stop = ptr_axis_stop, .axis_discrete = ptr_axis_discrete,
};

static void drop_keyboard(struct app *a) {
    if (wl_keyboard_get_version(a->keyboard) >= WL_KEYBOARD_RELEASE_SINCE_VERSION)
        wl_keyboard_release(a->keyboard);
    else wl_keyboard_destroy(a->keyboard);
    a->keyboard = NULL;
}
static void drop_pointer(struct app *a) {
    if (wl_pointer_get_version(a->pointer) >= WL_POINTER_RELEASE_SINCE_VERSION)
        wl_pointer_release(a->pointer);
    else wl_pointer_destroy(a->pointer);
    a->pointer = NULL;
}

static void seat_caps(void *d, struct wl_seat *s, enum wl_seat_capability c) {
    (void)s;
    struct app *a = d;
    if (!(c & WL_SEAT_CAPABILITY_KEYBOARD) && a->keyboard) drop_keyboard(a);
    if (!(c & WL_SEAT_CAPABILITY_POINTER) && a->pointer) drop_pointer(a);
    if ((c & WL_SEAT_CAPABILITY_KEYBOARD) && !a->keyboard) {
        a->keyboard = wl_seat_get_keyboard(a->seat);
        if (a->keyboard)
            wl_keyboard_add_listener(a->keyboard, &kbd_listener, a);
    }
    if ((c & WL_SEAT_CAPABILITY_POINTER) && !a->pointer) {
        const char *e = getenv("NCZ_SAVER_POINTER_EXIT");
        a->pointer_exit = e && !strcmp(e, "1");
        if (a->pointer_since <= 0.) a->pointer_since = ptr_now();
        a->pointer = wl_seat_get_pointer(a->seat);
        if (a->pointer)
            wl_pointer_add_listener(a->pointer, &ptr_listener, a);
    }
}
static void seat_name(void *d, struct wl_seat *s, const char *n) {
    (void)d; (void)s; (void)n;
}
static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_caps, .name = seat_name,
};

/* ----------------------------------------------------------------------- */
/* Layer surface                                                           */
/* ----------------------------------------------------------------------- */

/* ----------------------------------------------------------------------- */
/* Render resolution                                                       */
/* ----------------------------------------------------------------------- */

/* GL_RENDERER captured while the startup context is current (the platform
 * render-size caps depend on it). */
static char g_renderer[512];

/* True when EGL_KHR_gl_colorspace was exposed at init time.  We then ask
 * every window surface for EGL_GL_COLORSPACE_LINEAR so the driver does not
 * sRGB-encode the shaders' display-referred output a second time (see
 * ncz_gl.h and the frame-report comment in report_framebuffer()). */
static bool g_gl_colorspace;
/* Headless capture (NCZ_HARNESS_HEADLESS): no compositor, no surface. Set here
 * so EGL setup can pick the surfaceless platform before anything talks to
 * Wayland. */
/* A hack may fix its render size outright (returns 1 and fills rw, rh). */
extern int ncz_hack_fixed_render_size(int surface_w, int surface_h, int *rw, int *rh) __attribute__((weak));
static int g_headless;
#ifndef EGL_PLATFORM_SURFACELESS_MESA
#define EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#endif

/* Opaque region covers the whole (native) surface; re-issued on every resize. */
static void set_opaque_region(struct app *a) {
    struct wl_region *opaque = wl_compositor_create_region(a->compositor);
    if (!opaque) return;
    wl_region_add(opaque, 0, 0, a->nat_w, a->nat_h);
    wl_surface_set_opaque_region(a->surface, opaque);
    wl_region_destroy(opaque);
}

/* Decide the buffer size for a logical surface of nw x nh (see ncz_render.h).
 * The buffer is smaller than the physical surface when scaled; wp_viewport
 * upscales it in the compositor (no extra GPU pass). The render-height cap and
 * the render-scale ladder act in LOGICAL space and the result is multiplied by
 * the output scale, so a scaled output keeps its extra pixels -- see
 * ncz_wayland_render_size(). When nothing needs reducing the buffer is the
 * full physical size, and still needs the destination on a scaled output. */
static int window_w(const struct app *a) { return a->out_w ? a->out_w : a->width; }
static int window_h(const struct app *a) { return a->out_h ? a->out_h : a->height; }
static void size_window(struct app *a) {
    int w = window_w(a), h = window_h(a);
    if (w == a->win_w && h == a->win_h) return;
    a->win_w = w; a->win_h = h;
    wl_egl_window_resize(a->egl_window, w, h, 0, 0);
}

static void apply_render_size(struct app *a, int nw, int nh) {
    if (nw < 2 || nh < 2) return;
    int expl = 0;
    int cap = ncz_cfg_max_render_height(&expl);
    const char *rend = g_renderer[0] ? g_renderer : (const char *)glGetString(GL_RENDERER);
    /* Logical size the compositor configured; the viewport destination. */
    a->logical_w = nw;
    a->logical_h = nh;
    /* Test override: NCZ_TEST_SURFACE_SIZE=WxH makes the size/cap/scale logic
     * act as if the LOGICAL surface were WxH (to measure a 4K operating point
     * on a smaller panel); the viewport destination and the buffer geometry
     * still use the real logical size for the destination. */
    int test_logical_w = nw, test_logical_h = nh;
    int virt = 0;
    const char *tss = getenv("NCZ_TEST_SURFACE_SIZE");
    if (tss && sscanf(tss, "%dx%d", &test_logical_w, &test_logical_h) == 2 && test_logical_w >= 2 && test_logical_h >= 2) {
        virt = 1;
    }
    double out_scale = ncz_wayland_effective_scale(a->scale_120, a->preferred_buffer_scale, a->output_scale);
    /* Physical buffer the compositor would want before any reducing. */
    int phys_w = (int)lround(test_logical_w * out_scale);
    int phys_h = (int)lround(test_logical_h * out_scale);
    if (phys_w < 2) phys_w = 2;
    if (phys_h < 2) phys_h = 2;
    if (!expl) cap = ncz_render_platform_cap(rend, phys_h);
    int rw, rh;
    int scaled = ncz_wayland_render_size(test_logical_w, test_logical_h, a->rscale, cap, out_scale, &rw, &rh);
    if (ncz_hack_fixed_render_size && ncz_hack_fixed_render_size(phys_w, phys_h, &rw, &rh))
        scaled = rw != phys_w || rh != phys_h;
    if (a->thermal_scale > 0.0 && a->thermal_scale < 1.0) {
        int tw, th;
        ncz_wayland_render_size(test_logical_w, test_logical_h, a->thermal_scale,
                                cap, out_scale, &tw, &th);
        if (th < rh || tw < rw) { rw = tw; rh = th; scaled = 1; }
    }
    /* Like-for-like: the render size was computed from the TEST logical size,
     * so compare against that, never against the real configure size. */
    if (virt && (rw != phys_w || rh != phys_h)) scaled = 1;
    /* The buffer must cover the logical size, native or not (ncz_render.h). */
    int buffer_scale;
    int fit = ncz_wayland_present(nw, nh, out_scale, a->viewporter != NULL, &rw, &rh, &buffer_scale);
    if (!a->viewporter) {
        if (wl_surface_get_version(a->surface) >= WL_SURFACE_SET_BUFFER_SCALE_SINCE_VERSION)
            wl_surface_set_buffer_scale(a->surface, buffer_scale);
        else
            rw = nw, rh = nh, buffer_scale = 1;
        if (scaled)
            fprintf(stderr, "[diag] gles3_harness: wp_viewporter unavailable; rendering %dx%d at buffer scale %d (logical %dx%d)\n",
                    rw, rh, buffer_scale, nw, nh);
        scaled = 0;
    } else if (fit && !a->viewport) {
        a->viewport = wp_viewporter_get_viewport(a->viewporter, a->surface);
    }
    if (a->viewport)
        wp_viewport_set_destination(a->viewport, nw, nh);
    if (rw != a->width || rh != a->height || a->nat_w != nw || a->nat_h != nh) {
        fprintf(stderr, "[diag] gles3_harness: render size %dx%d physical, logical %dx%d, effective scale %.3f, cap %d, %s\n",
                rw, rh, nw, nh, out_scale, cap, scaled ? "wp_viewport upscale" : "native");
    }
    a->nat_w = nw; a->nat_h = nh;
    a->width = rw; a->height = rh;
    /* A small scene buffer would carry its text with it, and a glyph cannot be
     * smaller than its pixels: the compositor would blow it up over the picture.
     * A hack that can draw its text last gets a full-size window instead. */
    bool full = scaled && !virt && a->viewport && ncz_hack_overlay_native_target &&
                ncz_hack_overlay_native_draw && (phys_w > rw || phys_h > rh);
    a->out_w = full ? phys_w : 0;
    a->out_h = full ? phys_h : 0;
    if (a->egl_window) size_window(a);
    if (a->live) set_opaque_region(a);
}

/* After apply_render_size on a live window: resize the buffer, publish the
 * new size to the hack and tell it to reshape. */
static void commit_render_size(struct app *a) {
    size_window(a);
    g_harness_width = a->width;
    g_harness_height = a->height;
    a->mi.xgwa.width = a->width;
    a->mi.xgwa.height = a->height;
    if (hack->reshape_cb) hack->reshape_cb(&a->mi, a->width, a->height);
}

/* Software-renderer guard; see ncz_gpu_guard.h. Called with a context current,
 * both before the surface exists and once it does (some stacks only report
 * GL_RENDERER later). An unknown (NULL) renderer is logged, not trusted. */
static void guard_renderer(const char *where) {
    const char *rend = (const char *)glGetString(GL_RENDERER);
    if (!rend) { fprintf(stderr, "[guard] renderer string unavailable at %s\n", where); return; }
    if (!g_renderer[0] && rend[0]) {
        snprintf(g_renderer, sizeof g_renderer, "%s", rend);
        ncz_render_set_renderer(rend);
        fprintf(stderr, "[diag] gles3_harness: gpu class %s (%s)\n", ncz_gpu_class_current(), rend);
    }
    char gmsg[512];
    /* Only honored when the machine has no hardware GPU (see ncz_gpu_guard.h). */
    const char *allow = getenv("NCZ_ALLOW_SOFTWARE");
    if (!allow || !allow[0]) allow = getenv("NCZ_ALLOW_SOFTWARE_FALLBACK");
    const char *capture = ncz_opts_get(ncz_harness_opts(), "capture");
    if (g_headless && capture && capture[0] &&
        allow && !strcmp(allow, "1") && ncz_renderer_is_software(rend)) {
        fprintf(stderr, "[guard] explicit offline capture on %s; not a hardware performance result\n", rend);
        return;
    }
    if (ncz_gpu_guard_check("", rend, allow, gmsg, sizeof gmsg)) {
        fprintf(stderr, "[guard] %s\n", gmsg);
        ncz_harness_die(3);
    }
}

/* One-time hack initialisation at a known size: harness globals, declared
 * defaults, init_GL shim, init_cb and the first reshape. Shared by the
 * surface configure path and the headless path (NCZ_HARNESS_HEADLESS). */
static void hack_init_once(struct app *a) {
    g_harness_width = a->width;
    g_harness_height = a->height;
    g_harness_initialized = 1;

    /* Apply the hack's declared defaults BEFORE init.
     *
     * The hack never assigns its tunables itself -- upstream
     * xscreensaver writes them through the ModeSpecVar table during
     * option parsing. We don't parse options, but we must still do
     * that write, or every tunable stays at its BSS default -- which
     * makes parse_color receive NULL color strings and exit.
     *
     * init_GL records the harness's width/height into the ModeInfo
     * so the hack's reshape_*() receives non-zero dimensions. The
     * init_GL here is a thin shim that just sets those fields;
     * we call it for the same effect. */
    xs_compat_apply_var_defaults(hack->opts, hack->defaults_str);
    xs_compat_apply_mode_defaults(&a->mi);
    init_GL(&a->mi);
    a->configured = true; /* partial init owns resources too */
    hack->init_cb(&a->mi);
    if (hack->reshape_cb) {
        hack->reshape_cb(&a->mi, a->width, a->height);
    }
    fprintf(stderr, "[diag] gles3_harness: init returned\n");
    a->configured = true;
}

static void surface_configured(struct app *a, uint32_t w, uint32_t h) {
    if (w == 0 || h == 0) return;

    if (!a->configured) {
        a->rscale = ncz_cfg_render_scale();
        /* Weak GPUs (Intel UHD class) start at half resolution unless the user chose a scale. */
        if (!ncz_cfg_render_scale_is_set() && !strcmp(ncz_gpu_class_current(), "weak") &&
            !(ncz_hack_native_scale && ncz_hack_native_scale()))
            a->rscale = 0.5;
        /* Continuous render-scale controller. The configured scale is the
         * starting point AND the upper bound: the controller only ever
         * renders at or below the resolution that was configured (a user
         * choice, the weak-GPU default, or native), and moves down in 1/32
         * steps when the measured frame time misses the pacer target. */
        extern double ncz_hack_scale_floor(void) __attribute__((weak));
        double floor_scale=ncz_hack_scale_floor?ncz_hack_scale_floor():NCZ_RENDER_SCALE_MIN;
        ncz_render_scale_init(&a->rctrl, a->rscale, floor_scale,
                               a->rscale, NCZ_RENDER_TARGET_MS,
                               NCZ_RENDER_REALLOC_FRAMES, NCZ_RENDER_WARMUP_FRAMES);
        /* The shared initializer protects its usual floor. A renderer with
         * temporal reconstruction may explicitly accept a lower one. */
        if(floor_scale>=.25 && floor_scale<a->rctrl.min_scale)
            a->rctrl.min_scale=floor_scale;
        a->rctrl_ready = 1;
        apply_render_size(a, (int)w, (int)h);
        a->win_w = window_w(a); a->win_h = window_h(a);
        a->egl_window = wl_egl_window_create(a->surface, a->win_w, a->win_h);
        if (!a->egl_window) {
            fprintf(stderr, "gles3_harness: wl_egl_window_create failed\n");
            ncz_harness_die(1);
        }
        /* Ask for a LINEAR window surface when the extension allows.
         * ncz_gles3_choose_config() already prefers a linear config, but
         * the surface attribute is the one drivers honour most reliably;
         * requesting both keeps every vendor on the same colour path. */
        EGLint surf_attr[3];
        int sn = 0;
        if (g_gl_colorspace) {
            surf_attr[sn++] = EGL_GL_COLORSPACE;
            surf_attr[sn++] = EGL_GL_COLORSPACE_LINEAR;
        }
        surf_attr[sn] = EGL_NONE;
        a->egl_surface = eglCreateWindowSurface(a->egl_display, a->egl_config,
                                                (EGLNativeWindowType)a->egl_window,
                                                surf_attr);
        if (a->egl_surface == EGL_NO_SURFACE) {
            fprintf(stderr, "gles3_harness: eglCreateWindowSurface failed (0x%x)\n",
                    (unsigned int)eglGetError());
            ncz_harness_die(1);
        }
        DIE(eglMakeCurrent(a->egl_display, a->egl_surface, a->egl_surface,
                           a->egl_context), EGL_TRUE, "eglMakeCurrent failed");
        /* Reassert the spec default on the live surface: GLES3 says
         * GL_FRAMEBUFFER_SRGB is DISABLED, and we never want the driver
         * to sRGB-encode the shader output.  Some drivers re-derive the
         * toggle from the surface tag when the surface is first bound,
         * so the startup disable is not enough on its own. */
        if (srgb_control_available())
            glDisable(GL_FRAMEBUFFER_SRGB);
        guard_renderer("surface");

        /* Explicitly request vblank-paced eglSwapBuffers. Measured
         * 2026-09-22 on all three platforms (Sky1 board/Mali, laptop-a/radeonsi,
         * laptop-b/iris): with or without this call, boing_gles3 produced
         * exactly 120 frames in 3 seconds (~40 fps), so the Mesa/CIX
         * Wayland winsys appears to already pace via its own internal
         * wl_surface.frame. But making the request explicit is the
         * correct shape for an EGL application and protects against
         * future winsys changes or vendors that don't self-pace. */
        eglSwapInterval(a->egl_display, 1);

        /* Set up the opaque region: a transparent surface blends
         * against the desktop, which is invisible. */
        struct wl_region *opaque = wl_compositor_create_region(a->compositor);
        if (opaque) {
            wl_region_add(opaque, 0, 0, a->nat_w, a->nat_h);
            wl_surface_set_opaque_region(a->surface, opaque);
            wl_region_destroy(opaque);
        }

        fprintf(stderr, "[diag] gles3_harness: calling init...\n");
        /* Set the harness globals so init_GL() (still called for
         * shape compatibility) records the configured size into
         * mi->xgwa.width/height. Without this, the hack's reshape_*()
         * runs with width=height=0 and computes NaN aspect ratios. */
        hack_init_once(a);
        /* The window and surface now exist: a later scale change may safely
         * resize. If a scale preference arrived during init (before `live`),
         * re-derive the size now that a resize is legal. */
        a->live = true;
        apply_render_size(a, (int)w, (int)h);
        commit_render_size(a);
    } else if (w != (uint32_t)a->nat_w || h != (uint32_t)a->nat_h) {
        apply_render_size(a, (int)w, (int)h);
        commit_render_size(a);
    }
}

static void ls_configure(void *d, struct zwlr_layer_surface_v1 *ls,
                         uint32_t serial, uint32_t w, uint32_t h) {
    zwlr_layer_surface_v1_ack_configure(ls, serial);
    surface_configured((struct app *)d, w, h);
}

static void ls_closed(void *d, struct zwlr_layer_surface_v1 *ls) {
    (void)ls; struct app *a = d; a->running = 0;
}

static const struct zwlr_layer_surface_v1_listener ls_listener = {
    .configure = ls_configure, .closed = ls_closed,
};

/* ----------------------------------------------------------------------- */
/* xdg-shell fallback                                                      */
/* ----------------------------------------------------------------------- */

static void xdg_surf_configure(void *d, struct xdg_surface *xs,
                               uint32_t serial) {
    struct app *a = d;
    xdg_surface_ack_configure(xs, serial);
    surface_configured(a, a->pending_w ? (uint32_t)a->pending_w : 1920,
                          a->pending_h ? (uint32_t)a->pending_h : 1080);
}
static const struct xdg_surface_listener xdg_surf_listener = {
    .configure = xdg_surf_configure,
};

static void xdg_top_configure(void *d, struct xdg_toplevel *t,
                              int32_t w, int32_t h, struct wl_array *states) {
    (void)t; (void)states;
    struct app *a = d;
    if (w > 0 && h > 0) { a->pending_w = w; a->pending_h = h; }
}
static void xdg_top_close(void *d, struct xdg_toplevel *t) {
    (void)t; ((struct app *)d)->running = 0;
}
static const struct xdg_toplevel_listener xdg_top_listener = {
    .configure = xdg_top_configure, .close = xdg_top_close,
};

/* ----------------------------------------------------------------------- */
/* Frame callback                                                          */
/* ----------------------------------------------------------------------- */

/*
 * Root cause of the AMD64/Mesa (radeonsi, Intel iGPU) animation stall,
 * measured 2026-09-22 via WAYLAND_DEBUG=1 on laptop-a: the old code here
 * called wl_surface_frame() itself AND used eglSwapBuffers() through
 * Mesa's EGL-Wayland platform, which ALSO issues its own internal
 * wl_surface.frame request as part of normal buffer presentation. Two
 * frame-callback requests landed on the same surface a few microseconds
 * apart (mesa egl surface queue's vs this file's own Default Queue one);
 * a surface only gets ONE frame callback fulfilled per commit, so this
 * file's own explicit callback never received its .done event and the
 * loop below never woke up again after the first frame. Panthor/Mesa on
 * the Sky1 board happened not to hit this (different winsys timing), which is why
 * it worked there and nowhere else.
 *
 * Fix: don't manage a manual Wayland frame callback on an EGL-owned
 * window surface at all. EGL's own Wayland winsys already paces
 * presentation inside eglSwapBuffers; drive the loop by dispatching
 * pending Wayland events (non-blocking) and drawing+swapping every
 * iteration, the same shape as any other GL-on-EGL app.
 */
static void report_framebuffer(struct app *a, unsigned long frame) {
    const int width = window_w(a), height = window_h(a);
    size_t npixels = (size_t)width * (size_t)height;
    unsigned char *pixels = malloc(npixels * 4);
    if (!pixels) {
        fprintf(stderr, "gles3_harness: framebuffer sample allocation failed\n");
        a->running = 0;
        return;
    }

    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    GLenum error = glGetError();
    size_t nonblack = 0;
    /* Alpha is read back and recorded (the PNG/raw dump already carries it):
     * a shader that leaves .a at 0 makes a layer-shell surface composite to
     * nothing even when its RGB is correct, so the mean alpha is a first-class
     * diagnostic. */
    uint64_t alpha_sum = 0;
    /* Histogram of the darkest region. Bucket each RGB sample into one
     * of 16 bins (0..15, 16..31, ..., 240..255) — coarse enough to be
     * readable, fine enough to discriminate a "dither floor" (1..2)
     * from an "sRGB-encoded floor" (10..30). */
    size_t hist[16] = {0};
    /* Per-channel minimums over the upper-left quarter of the frame. The event
     * horizon (the wash that's bright on NVIDIA, true black on AMD)
     * typically lands in the upper-left of the rendered blackhole, so
     * sample that quadrant specifically. */
    unsigned int min_dark_r = 255, min_dark_g = 255, min_dark_b = 255;
    /* p1 / p5 percentiles over the whole frame, sorted via histogram. */
    uint64_t hash = UINT64_C(1469598103934665603);
    for (size_t i = 0; i < npixels; i++) {
        const unsigned char *p = pixels + i * 4;
        if (p[0] || p[1] || p[2]) nonblack++;
        alpha_sum += p[3];
        for (int c = 0; c < 3; c++) {
            unsigned int v = (unsigned int)p[c];
            if (v < 256) {
                size_t b = (v >> 4) & 0xF;
                hist[b]++;
            }
            hash ^= p[c];
            hash *= UINT64_C(1099511628211);
        }
        /* Sample the darkest quarter: pick pixels whose geometric
         * position is the upper-left quadrant (top of the rendered
         * image; since glReadPixels returns rows bottom-to-top, this
         * corresponds to the upper half of `pixels`). */
        size_t y = i / (size_t)width;
        if (y >= (size_t)height - (size_t)height / 2 && (i % (size_t)width) < (size_t)width / 2) {
            if (p[0] < min_dark_r) min_dark_r = p[0];
            if (p[1] < min_dark_g) min_dark_g = p[1];
            if (p[2] < min_dark_b) min_dark_b = p[2];
        }
    }

    /* Nearest ranks in the pooled RGB channel histogram. */
    size_t samples = npixels * 3;
    size_t target_p1 = samples / 100 + (samples % 100 != 0);
    size_t target_p5 = samples / 20 + (samples % 20 != 0);
    size_t acc = 0;
    unsigned int p1 = 255, p5 = 255;
    for (int b = 0; b < 16; b++) {
        acc += hist[b];
        if (acc >= target_p1 && p1 == 255) p1 = (unsigned int)(b * 16);
        if (acc >= target_p5 && p5 == 255) p5 = (unsigned int)(b * 16);
    }

    /* sRGB write state on the bound context. GL_FRAMEBUFFER_SRGB is a
     * core GLES3 token (no extension needed for the toggle itself;
     * GLES3 inherits the GL_ARB_framebuffer_sRGB behavior). But the
     * default per spec is DISABLED in GLES — so any driver that
     * reports it enabled here has done something beyond spec. Print
     * the live state so we can see who defaulted it. */
    GLboolean srgb_enabled = srgb_control_available() ? glIsEnabled(GL_FRAMEBUFFER_SRGB) : GL_FALSE;

    fprintf(stderr,
            "[diag] framebuffer frame=%lu pixels=%zu nonblack=%zu "
            "hash=%016" PRIx64 " gl_error=0x%x "
            "srgb=%s alpha_mean=%.4f min_dark=(R%u,G%u,B%u) p1=%u p5=%u "
            "hist[0..15]=%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu\n",
            frame, npixels, nonblack, hash, (unsigned int)error,
            (srgb_enabled ? "ON" : "off"),
            (double)alpha_sum / (double)npixels / 255.0,
            min_dark_r, min_dark_g, min_dark_b,
            p1, p5,
            hist[0], hist[1], hist[2], hist[3],
            hist[4], hist[5], hist[6], hist[7],
            hist[8], hist[9], hist[10], hist[11],
            hist[12], hist[13], hist[14], hist[15]);

    /* Optional PNG dump -- driven by NCZ_FRAME_DUMP. Format:
     *   NCZ_FRAME_DUMP=/abs/path  -- every captured frame written as
     *                                <frame>.png (8-digit, hex)
     * Useful for evidence validation against the existing pixel-diff
     * gate. The renderer's PNG encoder uses stb_image_write, which
     * is otherwise pulled in by the host's libpng path. */
    static int dump_checked;
    static int dump_enabled;
    static char dump_dir[512];
    if (!dump_checked) {
        const char *env = getenv("NCZ_FRAME_DUMP");
        if (env && *env && strcmp(env, "0")) {
            dump_enabled = 1;
            snprintf(dump_dir, sizeof dump_dir, "%s", env);
            mkdir(dump_dir, 0755);
        }
        dump_checked = 1;
    }
    if (dump_enabled) {
        fprintf(stderr, "[dump] writing frame_%08lx to %s\n",
                (unsigned long)frame, dump_dir);
        /* Convert GL_RGBA (origin bottom-left) to a top-down RGBA layout. */
        unsigned char *flipped = malloc(npixels * 4);
        if (!flipped) {
            fprintf(stderr, "[dump] malloc for flipped RGBA failed\n");
            free(pixels);
            return;
        }
        for (size_t y = 0; y < (size_t)height; y++) {
            memcpy(flipped + y * (size_t)width * 4,
                   pixels + ((size_t)height - 1 - y) * (size_t)width * 4,
                   (size_t)width * 4);
        }
        char path[1024];
        snprintf(path, sizeof path, "%s/frame_%08lx.png",
                 dump_dir, (unsigned long)frame);
        /* Real PNG via libpng (dep_png). Previously we wrote raw RGBA
         * bytes with a .png suffix, which produced files nobody could
         * open. The PNG is now genuinely decodable. */
        if (ncz_write_png_rgba(path, flipped,
                               (unsigned int)width,
                               (unsigned int)height) == 0) {
            fprintf(stderr, "[dump] wrote %s (%zux%zu RGBA)\n",
                    path, (size_t)width, (size_t)height);
        } else {
            fprintf(stderr, "[dump] failed to write %s\n", path);
        }
        /* Also write the raw RGBA for downstream tools (pixel-diff etc.)
         * under a .rgba extension so callers don't confuse it with PNG. */
        char raw[1024];
        snprintf(raw, sizeof raw, "%s/frame_%08lx.rgba",
                 dump_dir, (unsigned long)frame);
        FILE *r = fopen(raw, "wb");
        if (r) { fwrite(flipped, 1, npixels * 4, r); fclose(r); }
        free(flipped);
    }
    free(pixels);
}

/* Frame 4 is a one-shot sample; periodic full-frame readbacks (a 70-110 ms
 * stall on the Sky1 board) are opt-in via NCZ_DIAG_FRAMEBUFFER or NCZ_FRAME_DUMP, which
 * needs the frames. See ncz_diag_sample_frame() in ncz_gl.h. */
static int report_wanted(unsigned long idx) {
    static int dump = -1;
    static unsigned long every = 60;
    if (dump < 0) {
        const char *f = getenv("NCZ_FRAME_DUMP");
        dump = (f && *f && strcmp(f, "0") != 0) ? 1 : 0;
        /* NCZ_FRAME_DUMP_EVERY=N dumps every Nth frame instead of every
         * 60th, for time-lapse captures of long runs. */
        const char *e = dump ? getenv("NCZ_FRAME_DUMP_EVERY") : NULL;
        if (e && *e) {
            char *end = NULL;
            unsigned long n = strtoul(e, &end, 10);
            if (end && *end == 0 && n >= 1)
                every = n;
            else
                fprintf(stderr, "[dump] NCZ_FRAME_DUMP_EVERY=%s is not a positive integer; using 60\n", e);
        }
    }
    /* The first dump is at frame min(N, 60) or later: the opening frames are
     * not representative (shader warm-up, first readbacks). */
    if (dump && idx >= (every < 60 ? every : 60) && (idx % every) == 0)
        return 1;
    return ncz_diag_sample_frame(idx, 60);
}

/* Bind the frame's scene target. True when that is scene_fbo, to be upscaled to
 * the window; false when the scene is drawn into the window as usual. */
static bool scene_target(struct app *a) {
    if (!a->out_w) {
        if (a->scene_fbo) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDeleteFramebuffers(1, &a->scene_fbo);
            glDeleteRenderbuffers(1, &a->scene_color);
            a->scene_fbo = a->scene_color = 0;
            a->scene_w = a->scene_h = 0;
        }
        return false;
    }
    if (!a->scene_fbo) {
        glGenFramebuffers(1, &a->scene_fbo);
        glGenRenderbuffers(1, &a->scene_color);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, a->scene_fbo);
    if (a->scene_w != a->width || a->scene_h != a->height) {
        a->scene_w = a->width; a->scene_h = a->height;
        glBindRenderbuffer(GL_RENDERBUFFER, a->scene_color);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, a->width, a->height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                  GL_RENDERBUFFER, a->scene_color);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            fprintf(stderr, "gles3_harness: cannot allocate a %dx%d scene target\n", a->width, a->height);
            ncz_harness_die(1);
        }
    }
    return true;
}

static void draw_and_swap(struct app *a, unsigned long frame, unsigned long report_idx) {
    ncz_harness_attach_frame_size(a->width, a->height);
    /* Shared audio/beat layer: advance the bus once per frame before the saver
     * draws. A no-op (one pointer test) when the layer has no bus (no opt-in,
     * or audio-reactive off, the default) or when the saver advances it
     * itself, so the frame is unchanged and the bus never advances twice. */
    ncz_audio_layer_tick();
    bool own = scene_target(a);
    if (own) ncz_hack_overlay_native_target(a->out_w, a->out_h);
    hack->draw_cb(&a->mi);
    if (own) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, a->scene_fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, a->width, a->height, 0, 0, a->out_w, a->out_h,
                          GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        ncz_hack_overlay_native_draw();
    }
    /* The opening camera: ask the saver how much of frame 1 the hole's shadow
     * covers (src/gles3_harness.h). Frame 1 is the judged frame: a saver that
     * reports a shadow under the floor fails the rule, so the failure is
     * raised as an error in the [diag] stream instead of passing silently.
     * Every other frame, and every saver without the hook (or with no single
     * resolved eye), is a no-op. */
    if (!ncz_harness_opening_ok(frame))
        fprintf(stderr, "[diag] opening camera: frame %lu is under the %.0f%% "
                        "shadow floor -- the opening shot violates the framing "
                        "rule (src/bh_framing.h)\n",
                frame, BFW_MIN_SHADOW_FRAC * 100.0);
    /* Sample the back buffer AFTER draw_cb wrote to it but BEFORE eglSwapBuffers
     * hands it to the compositor — that's the only moment we can read what
     * this frame actually rendered. We check `report_idx` (0-based frame
     * index, since _nframes was pre-incremented in the main loop) rather
     * than the 1-based `frame` so the boundary frame 4 + every 60th line up
     * with the validator's FIRST_FRAME=4 / SECOND_FRAME=60 grep.
     *
     * History: the original code had this check inside draw_and_swap with a
     * post-increment frame counter in the main loop, which meant frame 4
     * was never passed in — see the comment above the main loop for the
     * off-by-one history. */
    /* Saver-owned cover (the Black Hole bake splash): drawn over the finished
     * frame, before the sample and the swap. Weak: other savers leave it out. */
    {
        extern int ncz_hack_cover_native_draw(int w, int h) __attribute__((weak));
        if (ncz_hack_cover_native_draw)
            ncz_hack_cover_native_draw(window_w(a), window_h(a));
    }
    if (report_wanted(report_idx))
        report_framebuffer(a, report_idx);
    if (!eglSwapBuffers(a->egl_display, a->egl_surface)) {
        fprintf(stderr, "gles3_harness: eglSwapBuffers failed (0x%x)\n",
                (unsigned int)eglGetError());
        a->running = 0;
    }
}

/* ----------------------------------------------------------------------- */
/* EGL setup                                                               */
/* ----------------------------------------------------------------------- */

static void init_egl(struct app *a) {
    bool surfaceless = false;
    if (g_headless) {
        /* Capture renders into its own framebuffer and exits, so it has no use
         * for a window: ask Mesa for the surfaceless platform and never touch
         * the compositor. On a host sitting at a greeter (no Wayland socket at
         * all) this is the difference between measuring the screensaver and
         * failing at wl_display_connect. */
        a->egl_display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA,
                                               (void *)EGL_DEFAULT_DISPLAY, NULL);
        if (a->egl_display != EGL_NO_DISPLAY) {
            fprintf(stderr, "[diag] gles3_harness: EGL surfaceless platform\n");
            surfaceless = true;
            goto have_display;
        }
        fprintf(stderr, "gles3_harness: surfaceless EGL unavailable, falling back\n");
    }
    a->egl_display = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR,
                                          a->display, NULL);
    if (a->egl_display == EGL_NO_DISPLAY) {
        a->egl_display = eglGetDisplay((EGLNativeDisplayType)a->display);
        if (a->egl_display == EGL_NO_DISPLAY) {
            fprintf(stderr, "gles3_harness: eglGetPlatformDisplay failed\n");
            ncz_harness_die(1);
        }
    }
have_display:
    EGLint maj = 0, minn = 0;
    if (!eglInitialize(a->egl_display, &maj, &minn)) {
        fprintf(stderr, "gles3_harness: eglInitialize failed (0x%x)\n",
                (unsigned int)eglGetError());
        ncz_harness_die(1);
    }
    if (!eglBindAPI(EGL_OPENGL_ES_API)) {
        fprintf(stderr, "gles3_harness: eglBindAPI failed (0x%x)\n",
                (unsigned int)eglGetError());
        ncz_harness_die(1);
    }

    /* Probe whether EGL_KHR_gl_colorspace is exposed. The default
     * colorspace for an eglCreateWindowSurface call is up to the driver
     * when this extension is absent, which has historically been the
     * source of vendor-vs-vendor black-floor differences. Print the
     * extension presence to stderr so it's recorded in every run. */
    const char *ext_client = eglQueryString(a->egl_display, EGL_EXTENSIONS);
    if (!ext_client) ext_client = "";
    bool has_gl_colorspace =
        strstr(ext_client, "EGL_KHR_gl_colorspace") != NULL;
    g_gl_colorspace = has_gl_colorspace;
    fprintf(stderr,
            "[diag] colorspace_ext=EGL_KHR_gl_colorspace=%s "
            "requested=%s client_ext='%s'\n",
            has_gl_colorspace ? "yes" : "no",
            has_gl_colorspace ? "EGL_GL_COLORSPACE_LINEAR" : "driver-default",
            ext_client);

    /* The surfaceless EGL platform (headless capture) has NO window
     * configs: it only offers pbuffers.  Asking it for an EGL_WINDOW_BIT
     * config fails with EGL_BAD_ATTRIBUTE and the process never starts,
     * which is why the headless capture path could not render anything.
     * A pbuffer config is accepted there; the capture path renders into
     * its own FBO and never touches the surface, so the surface class is
     * immaterial as long as the context can be made current. */
    a->egl_config = ncz_gles3_choose_config(a->egl_display,
                                             g_headless ? EGL_PBUFFER_BIT
                                                        : EGL_WINDOW_BIT);
    if (!a->egl_config) {
        fprintf(stderr, "gles3_harness: no GLES3 EGL configs\n");
        ncz_harness_die(1);
    }

    /* After choosing, READ BACK the config attributes the driver
     * actually granted. ncz_gles3_choose_config requests RGBA8+depth16
     * and, when EGL_KHR_gl_colorspace is exposed, an explicit LINEAR
     * (non-sRGB) EGL_GL_COLORSPACE. Linear is the contract our shaders
     * are written to: they emit display-referred sRGB values, so the
     * driver must not sRGB-encode them again. Some Mesa configs report
     * `colorspace=EGL_NONE` here even when the request is honoured, so
     * the authoritative signals are the `requested=EGL_GL_COLORSPACE_
     * LINEAR` startup line and `srgb=off` on each framebuffer report. */
    EGLint cfg_red=0, cfg_green=0, cfg_blue=0, cfg_alpha=0;
    EGLint cfg_depth=0, cfg_stencil=0, cfg_rtype=0;
    EGLint cfg_colorspace=EGL_NONE;  /* not always queryable on all drivers */
    EGLint cfg_buffer_type=EGL_NONE;
    eglGetConfigAttrib(a->egl_display, a->egl_config,
                       EGL_RED_SIZE,   &cfg_red);
    eglGetConfigAttrib(a->egl_display, a->egl_config,
                       EGL_GREEN_SIZE, &cfg_green);
    eglGetConfigAttrib(a->egl_display, a->egl_config,
                       EGL_BLUE_SIZE,  &cfg_blue);
    eglGetConfigAttrib(a->egl_display, a->egl_config,
                       EGL_ALPHA_SIZE, &cfg_alpha);
    eglGetConfigAttrib(a->egl_display, a->egl_config,
                       EGL_DEPTH_SIZE, &cfg_depth);
    eglGetConfigAttrib(a->egl_display, a->egl_config,
                       EGL_STENCIL_SIZE, &cfg_stencil);
    eglGetConfigAttrib(a->egl_display, a->egl_config,
                       EGL_RENDERABLE_TYPE, &cfg_rtype);
    /* EGL_GL_COLORSPACE is only valid when EGL_KHR_gl_colorspace is
     * exposed; on Mesa/AMD drivers it's usually supported but NVIDIA
     * historically only honors it on specific configs. Query with a
     * fallback so we don't crash. */
    if (has_gl_colorspace) {
        EGLint cs = EGL_NONE;
        if (eglGetConfigAttrib(a->egl_display, a->egl_config,
                               EGL_GL_COLORSPACE,
                               &cs) == EGL_TRUE) cfg_colorspace = cs;
    }
    eglGetConfigAttrib(a->egl_display, a->egl_config,
                       EGL_COLOR_BUFFER_TYPE, &cfg_buffer_type);
    fprintf(stderr,
            "[diag] eglconfig RGBA=%d/%d/%d/%d depth=%d stencil=%d "
            "rtype=0x%x colorspace=0x%x buf_type=0x%x\n",
            cfg_red, cfg_green, cfg_blue, cfg_alpha,
            cfg_depth, cfg_stencil,
            (unsigned int)cfg_rtype,
            (unsigned int)cfg_colorspace,
            (unsigned int)cfg_buffer_type);

    /* GLES 3.2 context — same client version as the runtime requires. */
    EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    a->egl_context = eglCreateContext(a->egl_display, a->egl_config,
                                      EGL_NO_CONTEXT, ctx_attr);
    if (a->egl_context == EGL_NO_CONTEXT) {
        fprintf(stderr, "gles3_harness: eglCreateContext failed (0x%x)\n",
                (unsigned int)eglGetError());
        ncz_harness_die(1);
    }
    /* Probe the GL strings once the context is live (needs MakeCurrent,
     * which we do later when the surface arrives). For now log the
     * EGL version. */
    fprintf(stderr, "[diag] gles3_harness: EGL %d.%d, GLES3 context live\n",
            maj, minn);
}

/* ----------------------------------------------------------------------- */
/* Shutdown                                                                */
/* ----------------------------------------------------------------------- */

static void app_fini(struct app *a) {
    if (a->frame_cb) { wl_callback_destroy(a->frame_cb); a->frame_cb = NULL; }

    if (a->configured) {
        a->configured = false;
        /* Rebind for shutdown, including failures during surface setup. */
        if (a->egl_context != EGL_NO_CONTEXT &&
            eglMakeCurrent(a->egl_display, a->egl_surface, a->egl_surface,
                           a->egl_context) && hack->free_cb)
            hack->free_cb(&a->mi);
    }

    if (a->egl_context != EGL_NO_CONTEXT) {
        eglMakeCurrent(a->egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE,
                       EGL_NO_CONTEXT);
        eglDestroyContext(a->egl_display, a->egl_context);
        a->egl_context = EGL_NO_CONTEXT;
    }
    if (a->egl_surface != EGL_NO_SURFACE) {
        eglDestroySurface(a->egl_display, a->egl_surface);
        a->egl_surface = EGL_NO_SURFACE;
    }
    if (a->egl_window) {
        wl_egl_window_destroy(a->egl_window);
        a->egl_window = NULL;
    }
    if (a->egl_display != EGL_NO_DISPLAY) {
        eglTerminate(a->egl_display);
        a->egl_display = EGL_NO_DISPLAY;
    }
    if (a->keyboard) drop_keyboard(a);
    if (a->viewport) { wp_viewport_destroy(a->viewport); a->viewport = NULL; }
    if (a->viewporter) { wp_viewporter_destroy(a->viewporter); a->viewporter = NULL; }
    if (a->layer_surface) { zwlr_layer_surface_v1_destroy(a->layer_surface); a->layer_surface = NULL; }
    if (a->xdg_toplevel) { xdg_toplevel_destroy(a->xdg_toplevel); a->xdg_toplevel = NULL; }
    if (a->xdg_surface)  { xdg_surface_destroy(a->xdg_surface);  a->xdg_surface  = NULL; }
    if (a->surface) { wl_surface_destroy(a->surface); a->surface = NULL; }
    if (a->wm_base)      { xdg_wm_base_destroy(a->wm_base);      a->wm_base      = NULL; }
    if (a->layer_shell) {
        if (zwlr_layer_shell_v1_get_version(a->layer_shell) >= ZWLR_LAYER_SHELL_V1_DESTROY_SINCE_VERSION)
            zwlr_layer_shell_v1_destroy(a->layer_shell);
        else wl_proxy_destroy((struct wl_proxy *)a->layer_shell);
        a->layer_shell = NULL;
    }
    if (a->pointer) drop_pointer(a);
    if (a->seat) {
        if (wl_seat_get_version(a->seat) >= WL_SEAT_RELEASE_SINCE_VERSION) wl_seat_release(a->seat);
        else wl_seat_destroy(a->seat);
        a->seat = NULL;
    }
    if (a->output) {
        if (wl_output_get_version(a->output) >= WL_OUTPUT_RELEASE_SINCE_VERSION) wl_output_release(a->output);
        else wl_output_destroy(a->output);
        a->output = NULL;
    }
#ifdef HAVE_WP_FRACTIONAL_SCALE
    if (a->fractional_scale) { wp_fractional_scale_v1_destroy(a->fractional_scale); a->fractional_scale = NULL; }
    if (a->fractional_manager) { wp_fractional_scale_manager_v1_destroy(a->fractional_manager); a->fractional_manager = NULL; }
#endif
    if (a->compositor) { wl_compositor_destroy(a->compositor); a->compositor = NULL; }
    if (a->registry) { wl_registry_destroy(a->registry); a->registry = NULL; }
    if (a->display) { wl_display_disconnect(a->display); a->display = NULL; }
}

static void atexit_app_fini(void) {
    if (g_app) { app_fini(g_app); g_app = NULL; }
}

/* See the doc comment in ncz_gl.h. Safe to call at any point,
 * including before g_app is assigned (early setup failures). */
void ncz_harness_die(int code) {
    if (g_app) { app_fini(g_app); g_app = NULL; }
    exit(code);
}


/* Adaptive render scale (continuous).
 *
 * The old discrete ladder (1 -> 0.75 -> 0.5 -> 0.35, one step per 3 s, never
 * back up) is replaced by the continuous controller in ncz_render.c: every
 * presented frame feeds its measured frame time into an EMA, and the scale
 * moves proportionally towards the pacer target (40 ms). The controller has
 * its own hysteresis (a dead band around the target) and quantises the scale
 * to 1/32, so it converges instead of oscillating, and it only asks for a
 * render-target reallocation at most once every NCZ_RENDER_REALLOC_FRAMES
 * frames.
 *
 * Only in render-scale-mode=auto, and only when the compositor can upscale
 * the smaller buffer (wp_viewporter). Savers that adapt internally (Black
 * Hole returns scale 1.0 and adapts its ray steps) keep their own policy:
 * their internal controller is the only one that moves. */
static void adapt_render(struct app *a, unsigned long frame) {
    if (!ncz_cfg_scale_auto() || !a->viewporter || !a->configured) return;
    if (!a->rctrl_ready) return;
    double dt = ncz_stats_last_frame_ms();
    if (!(dt > 0.0)) return;
    double old_scale = a->rscale;
    if (!ncz_render_scale_update(&a->rctrl, dt, frame)) return;
    double ns = ncz_render_scale_value(&a->rctrl);
    a->rscale = ns;
    int ow = a->width, oh = a->height;
    apply_render_size(a, a->nat_w, a->nat_h);
    if (a->width != ow || a->height != oh) {
        fprintf(stderr, "[diag] gles3_harness: adaptive render scale %.3f -> %.3f (%dx%d, frame %.1f ms)\n",
                old_scale, ns, a->width, a->height, dt);
        commit_render_size(a);
    }
}

/* While the hack sizes its own picture, draw at the configured size. */
static bool hack_sizes_itself(struct app *a) {
    static bool own;
    static double before;
    bool now = ncz_hack_sizes_itself && ncz_hack_sizes_itself();
    if (now == own || (now && !ncz_cfg_scale_auto()) || !a->viewporter || !a->configured || !a->rctrl_ready) return now;
    own = now;
    if (now) before = a->rscale;
    if (ncz_render_scale_restart(&a->rctrl, now ? 1.0 : before)) {
        int ow = a->width, oh = a->height;
        a->rscale = ncz_render_scale_value(&a->rctrl);
        apply_render_size(a, a->nat_w, a->nat_h);
        if (a->width != ow || a->height != oh) commit_render_size(a);
    }
    return now;
}

static volatile sig_atomic_t g_stats_req;
static void on_usr1(int sig) { (void)sig; g_stats_req = 1; }

/* ----------------------------------------------------------------------- */
/* main                                                                    */
/* ----------------------------------------------------------------------- */

/* Scene rotation (scene=random): replace this process with a fresh copy of itself, same pid and arguments, so a
 * wrapper that waits on the saver sees one long run. Returns only on failure, which leaves the scene running.
 * Not in the lock-hosted frame-source mode: that child belongs to the feed, which restarts and rotates it. */
static char **g_relaunch_argv;
static char **g_relaunch_env;
static size_t g_last_slot;
int ncz_harness_relaunch(void) {
    if (!g_relaunch_env || getenv("NCZ_FEED_SOCKET")) return 0;
    char values[3][128];
    if (!ncz_relaunch_update(g_relaunch_env + g_last_slot, values)) return 0;
    execve("/proc/self/exe", g_relaunch_argv, g_relaunch_env);
    g_relaunch_env[g_last_slot] = NULL;
    perror("gles3_harness: relaunch");
    return 0;
}

/* Hybrid laptops (Intel or AMD iGPU driving the panel plus an NVIDIA GPU on
 * the proprietary driver) render on the iGPU by default, which is several
 * times slower for a ray tracer. When the NVIDIA driver and its EGL vendor
 * file are present, ask libglvnd for NVIDIA PRIME render offload before any
 * EGL call. The compositor keeps scanning out on the iGPU. NCZ_GPU=integrated
 * keeps the default GPU; an offload variable the user already set wins. */
static void ncz_prefer_discrete_gpu(void) {
    const char *pref = getenv("NCZ_GPU");
    if (pref && !strcmp(pref, "integrated")) return;
    if (getenv("__NV_PRIME_RENDER_OFFLOAD") || getenv("__EGL_VENDOR_LIBRARY_FILENAMES") ||
        getenv("__EGL_VENDOR_LIBRARY_DIRS") || getenv("DRI_PRIME"))
        return;
    if (access("/proc/driver/nvidia/version", R_OK) != 0) return;
    static const char *const vendor[] = {
        "/usr/share/glvnd/egl_vendor.d/10_nvidia.json",
        "/etc/glvnd/egl_vendor.d/10_nvidia.json",
    };
    for (size_t i = 0; i < sizeof vendor / sizeof vendor[0]; i++) {
        if (access(vendor[i], R_OK) != 0) continue;
        setenv("__NV_PRIME_RENDER_OFFLOAD", "1", 1);
        setenv("__EGL_VENDOR_LIBRARY_FILENAMES", vendor[i], 1);
        setenv("__GLX_VENDOR_LIBRARY_NAME", "nvidia", 1);
        fprintf(stderr, "[diag] gles3_harness: NVIDIA GPU present, rendering on it (NCZ_GPU=integrated to keep the default GPU)\n");
        return;
    }
}

int main(int argc, char **argv, char **envp) {
    g_relaunch_argv = argv;
    ncz_prefer_discrete_gpu();
    /* Options, --help, --list-options, --version, --dump-schema: all handled
     * before any Wayland or EGL work. Unknown options are an error (exit 2). */
    /* Hack hook (weak): engines that randomize their own scene/preset re-roll
     * before the option set is resolved, so the rolled values flow through the
     * normal precedence chain. */
    extern void ncz_hack_preinit(int argc, char **argv) __attribute__((weak));
    if (ncz_hack_preinit) {
        if (!getenv("NCZ_FEED_SOCKET") && !getenv("WAYLAND_SOCKET"))
            g_relaunch_env = ncz_linux_relaunch_env(envp, &g_last_slot);
        ncz_hack_preinit(argc, argv);
    }
    int early = ncz_harness_cfg_init(argc, argv);
    if (early >= 0) return early;
    /* Shared audio/beat layer: reads audio-reactive / audio-intensity and
     * creates the engine bus -- but only for a hack that opts in with
     * ncz_hack_audio_optin() (docs/AUDIO-REACTIVITY.md). One engine per
     * process: a saver with its own beat bus (magmasimplex) must not opt in,
     * or a real source would start a second capture child. With
     * audio-reactive=off (the default) there is no bus and no capture thread
     * either way. Safe before any Wayland or EGL work.
     *
     * The audio phase slots are dynamic (src/ncz_audio_layer.h): a saver
     * that needs phase slots declares them with the weak
     * ncz_hack_audio_phase_slots() hook, and the layer allocates exactly
     * those. A saver that declares none keeps the compatibility path (the
     * four canonical slots), so every existing saver works unchanged. */
    {
        const char *names[NCZ_AUDIO_PHASE_MAX_SLOTS];
        int n = ncz_hack_audio_phase_slots
                    ? ncz_hack_audio_phase_slots(names, NCZ_AUDIO_PHASE_MAX_SLOTS)
                    : 0;
        if (n > 0) ncz_audio_layer_phase_register(n, names);
    }
    ncz_audio_layer_configure_optin(ncz_harness_opts(),
                                    ncz_hack_audio_optin ? (ncz_hack_audio_optin() != 0) : 0);

    /* Off-screen frame-source mode (ncz-screensaver-feed): render this hack
     * into an FBO and stream frames over a Unix socket, with no compositor and
     * no Wayland connection. Selected per-process by NCZ_FEED_SOCKET, so a
     * normal run never enters it. See src/ncz_feed_render.c. */
    if (getenv("NCZ_FEED_SOCKET"))
        return ncz_feed_render_main(hack, argc, argv);

    ncz_stats_start();
    static struct app app;
    memset(&app, 0, sizeof app);
    app.thermal_scale = 1.0;
    app.egl_display = EGL_NO_DISPLAY;
    app.egl_surface = EGL_NO_SURFACE;
    app.egl_context = EGL_NO_CONTEXT;
    app.running = 1;
    app.output_scale = 1;
    app.preferred_buffer_scale = 1;
    app.scale_120 = 0;

    g_app = &app;
    atexit(ncz_stats_print);
    if (atexit(atexit_app_fini) != 0) {
        fprintf(stderr, "gles3_harness: atexit failed\n");
        ncz_harness_die(1);
    }

    /* Signal handlers. */
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaddset(&sa.sa_mask, SIGINT);
    sigaddset(&sa.sa_mask, SIGTERM);
    DIE(sigaction(SIGINT,  &sa, NULL), 0, "sigaction(SIGINT) failed");
    DIE(sigaction(SIGTERM, &sa, NULL), 0, "sigaction(SIGTERM) failed");
    struct sigaction ign;
    memset(&ign, 0, sizeof ign);
    ign.sa_handler = SIG_IGN;
    sigemptyset(&ign.sa_mask);
    DIE(sigaction(SIGPIPE, &ign, NULL), 0, "sigaction(SIGPIPE) failed");
    {
        struct sigaction u1;
        memset(&u1, 0, sizeof u1);
        u1.sa_handler = on_usr1;
        sigemptyset(&u1.sa_mask);
        sigaction(SIGUSR1, &u1, NULL);
    }

    /* Headless capture must not need a compositor: decide before touching
     * Wayland and skip the whole connect/bind block if so. */
    {
        const char *hl = getenv("NCZ_HARNESS_HEADLESS");
        g_headless = hl && *hl && strcmp(hl, "0") != 0;
        if (g_headless) fprintf(stderr, "[diag] gles3_harness: headless (no compositor)\n");
    }
    if (!g_headless) {
    /* Wayland connect + bind. */
    {
        const char *wo = getenv("NCZ_OUTPUT"), *lo = getenv("NCZ_LIST_OUTPUTS");
        g_multi_out = (wo && *wo) || (lo && *lo && strcmp(lo, "0") != 0);
    }
    app.display = wl_display_connect(NULL);
    if (!app.display) {
        fprintf(stderr, "gles3_harness: wl_display_connect failed\n");
        ncz_harness_die(1);
    }
    app.registry = wl_display_get_registry(app.display);
    wl_registry_add_listener(app.registry, &reg_listener, &app);
    if (wl_display_roundtrip(app.display) < 0) ncz_harness_die(1);
    if (!app.compositor || !app.seat || (!app.layer_shell && !app.wm_base)) {
        fprintf(stderr,
            "gles3_harness: missing Wayland globals "
            "(compositor=%d seat=%d layer_shell=%d xdg_wm_base=%d)\n",
            !!app.compositor, !!app.seat, !!app.layer_shell, !!app.wm_base);
        ncz_harness_die(1);
    }
    wl_seat_add_listener(app.seat, &seat_listener, &app);
    if (wl_display_roundtrip(app.display) < 0) ncz_harness_die(1);
    if (g_multi_out) {
        if (wl_display_roundtrip(app.display) < 0) ncz_harness_die(1);
        if (getenv("NCZ_LIST_OUTPUTS")) {
            /* One line per real output: name, position, current size. */
            for (int i = 0; i < g_nouts; i++)
                if (g_outs[i].name[0] && g_outs[i].w > 0 && g_outs[i].h > 0)
                    printf("output %s %d %d %d %d\n", g_outs[i].name, g_outs[i].x, g_outs[i].y, g_outs[i].w, g_outs[i].h);
            fflush(stdout);
            exit(0);
        }
        const char *want = getenv("NCZ_OUTPUT");
        for (int i = 0; want && *want && i < g_nouts; i++)
            if (!strcmp(g_outs[i].name, want)) {
                g_chosen_output = g_outs[i].o;
                app.output = g_outs[i].o;
                app.output_name = g_outs[i].reg_name;
                break;
            }
        if (want && *want)
            fprintf(stderr, g_chosen_output ? "[diag] output %s selected\n"
                                            : "[diag] output %s not found; the compositor chooses\n", want);
    }
    }

    /* EGL. */
    init_egl(&app);

    /* The GLES3 runtime (shader + scratch VBO/VAO) needs a current
     * context. The hack's init_cb will set up state, but the runtime
     * itself must be live before any ncz_* helper runs. Bind a
     * placeholder current context — we don't have a surface yet, but
     * the EGL spec lets us bind the context with EGL_NO_SURFACE for
     * client-side compilation. */
    DIE(eglMakeCurrent(app.egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE,
                       app.egl_context), EGL_TRUE,
        "eglMakeCurrent (no surface) failed");
    /* Never software render on a machine that has a GPU: fail before any shader work. */
    guard_renderer("startup");

    /* Explicitly disable GL_FRAMEBUFFER_SRGB. The GLES3.2 spec
     * default for this toggle is DISABLED — we're not opting into
     * sRGB writes — but Mesa and NVIDIA both report
     * `glIsEnabled(GL_FRAMEBUFFER_SRGB) = ON` here even though we
     * never called glEnable, because their tokens track the surface
     * tag rather than the glEnable state. Pinning this explicitly to
     * off removes one avenue for vendor drift and makes the harness
     * spec-conformant. After this call, report_framebuffer's
     * `srgb=ON|off` log will read `off` on every box. See
     * docs/audit/blackhole-black-floor-evidence/ROOTCAUSE.md §11. */
    if (srgb_control_available())
        glDisable(GL_FRAMEBUFFER_SRGB);

    /* Log GL strings now. */
    fprintf(stderr, "[diag] GL_VERSION=%s\nRENDERER=%s\nVENDOR=%s\nGLSL=%s\n",
            (const char*)glGetString(GL_VERSION),
            (const char*)glGetString(GL_RENDERER),
            (const char*)glGetString(GL_VENDOR),
            (const char*)glGetString(GL_SHADING_LANGUAGE_VERSION));
    /* Headless run (NCZ_HARNESS_HEADLESS=WxH, or 1 for 256x144): never create a
     * Wayland surface, so nothing can appear on screen or take keyboard focus
     * (an overlay layer surface with exclusive keyboard interactivity closes
     * the Singularity settings sidebar even when no buffer is ever attached).
     * The context stays surfaceless: the default framebuffer is unusable, which
     * is exactly right for hacks whose capture mode renders into its own
     * framebuffer and exits by itself (Black Hole --capture, used by
     * `ncz-screensaver still` for the settings preview). The hack is driven by
     * repeated draw_cb calls with no swap; a hack that never exits is stopped
     * after a bounded number of draws so a misuse fails instead of spinning. */
    const char *headless = getenv("NCZ_HARNESS_HEADLESS");
    if (headless && *headless && strcmp(headless, "0") != 0) {
        int hw = 0, hh = 0;
        if (sscanf(headless, "%dx%d", &hw, &hh) != 2 || hw < 16 || hh < 16 ||
            hw > 16384 || hh > 16384) {
            hw = 256;
            hh = 144;
        }
        app.width = hw;
        app.height = hh;
        app.nat_w = hw;
        app.nat_h = hh;
        /* A headless run with no capture is a benchmark. Bound its size: a large
         * unpresented target on a busy GPU is how a test run froze a laptop. */
        {
            const char *cap = getenv("NCZ_BLACKHOLE_CAPTURE");
            int capture = (cap && *cap) || getenv("NCZ_HARNESS_HEADLESS_ANY_SIZE");
            for (int i = 1; i < argc && !capture; i++)
                if (!strncmp(argv[i], "--capture=", 10) && argv[i][10]) capture = 1;
            if (!capture && (long)hw * (long)hh > 1536L * 960L) {
                fprintf(stderr, "gles3_harness: headless %dx%d refused: over the %d-pixel budget for "
                                "a run without a capture\n", hw, hh, 1536 * 960);
                return 2;
            }
        }
        fprintf(stderr, "[diag] gles3_harness: headless %dx%d (no surface)\n", hw, hh);
        hack_init_once(&app);
        /* Never an unpaced draw loop: with no swap to wait on, frames used to
         * be queued as fast as the CPU could issue them, and the GPU then
         * worked through a backlog nothing could interrupt. Each frame is
         * finished before the next is issued, and a lost context ends the run. */
        for (unsigned long i = 0; i < 100000UL && app.running; i++) {
            hack->draw_cb(&app.mi);
            glFinish();
            if (glGetError() == 0x0507 /* GL_CONTEXT_LOST */) {
                fprintf(stderr, "gles3_harness: GL context lost; exiting\n");
                app_fini(&app);
                g_app = NULL;
                return 3;
            }
        }
        fprintf(stderr, "gles3_harness: headless run ended without the hack exiting\n");
        app_fini(&app);
        g_app = NULL;
        return 1;
    }

    /* Detach for the surface-config phase to rebind to the layer
     * surface. */
    eglMakeCurrent(app.egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE,
                   EGL_NO_CONTEXT);

    /* Layer surface. */
    app.surface = wl_compositor_create_surface(app.compositor);
    if (!app.surface) {
        fprintf(stderr, "gles3_harness: create_surface failed\n");
        ncz_harness_die(1);
    }
    /* Add surface listener before creating fractional scale to avoid missing events */
    wl_surface_add_listener(app.surface, &surface_listener, &app);
#ifdef HAVE_WP_FRACTIONAL_SCALE
    if (app.fractional_manager) {
        app.fractional_scale = wp_fractional_scale_manager_v1_get_fractional_scale(app.fractional_manager, app.surface);
        if (app.fractional_scale) {
            wp_fractional_scale_v1_add_listener(app.fractional_scale, &fractional_scale_listener, &app);
        } else {
            fprintf(stderr, "gles3_harness: wp_fractional_scale_manager_v1_get_fractional_scale failed, falling back to integer scale\n");
            app.fractional_scale = NULL;
        }
    }
#endif
    if (!app.layer_shell) {
        fprintf(stderr, "[diag] no zwlr_layer_shell_v1; "
                        "falling back to a fullscreen xdg_toplevel\n");
        app.xdg_surface = xdg_wm_base_get_xdg_surface(app.wm_base, app.surface);
        if (!app.xdg_surface) {
            fprintf(stderr, "gles3_harness: get_xdg_surface failed\n");
            ncz_harness_die(1);
        }
        xdg_surface_add_listener(app.xdg_surface, &xdg_surf_listener, &app);
        app.xdg_toplevel = xdg_surface_get_toplevel(app.xdg_surface);
        if (!app.xdg_toplevel) {
            fprintf(stderr, "gles3_harness: get_toplevel failed\n");
            ncz_harness_die(1);
        }
        xdg_toplevel_add_listener(app.xdg_toplevel, &xdg_top_listener, &app);
        xdg_toplevel_set_title(app.xdg_toplevel, "ncz-gles3");
        xdg_toplevel_set_app_id(app.xdg_toplevel, "org.nclawzero.screensaver");
        /* NULL, not the first advertised wl_output: on a multi-connector
         * board (Sky1 board: DP-1/DP-2/DP-3 + 6 writeback pseudo-outputs) is not
         * necessarily the one actually connected to a monitor. Passing NULL
         * tells the compositor to pick a real output itself, per the
         * xdg_toplevel.set_fullscreen protocol spec. Fixed 2026-09-22 after
         * a live Sky1 board test rendered 4500+ correct frames with zero errors
         * while showing nothing on the actual (DP-2) display -- it was
         * fullscreening onto a disconnected output the whole time. */
        xdg_toplevel_set_fullscreen(app.xdg_toplevel, g_chosen_output);
        wl_surface_commit(app.surface);
        for (int i = 0; i < 50 && !app.configured; i++) {
            if (wl_display_roundtrip(app.display) < 0) ncz_harness_die(1);
        }
        goto shell_ready;
    }

    /* NULL output -- see the comment on the xdg_toplevel_set_fullscreen
     * fallback path above; same reasoning applies to the layer-shell path. */
    app.layer_surface = zwlr_layer_shell_v1_get_layer_surface(
        app.layer_shell, app.surface, g_chosen_output,
        ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "gles3-hack");
    if (!app.layer_surface) {
        fprintf(stderr, "gles3_harness: get_layer_surface failed\n");
        ncz_harness_die(1);
    }
    zwlr_layer_surface_v1_set_anchor(app.layer_surface,
        ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM
        | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(app.layer_surface, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(
        app.layer_surface, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    zwlr_layer_surface_v1_add_listener(app.layer_surface, &ls_listener, &app);
    wl_surface_commit(app.surface);
    /* A single roundtrip is not always enough: some compositor/renderer
     * combinations (observed on nvidia's proprietary EGL path) take more
     * than one dispatch cycle to emit zwlr_layer_surface_v1.configure.
     * Keep round-tripping, bounded, rather than assuming one is enough. */
    for (int i = 0; i < 50 && !app.configured; i++) {
        if (wl_display_roundtrip(app.display) < 0) ncz_harness_die(1);
    }

shell_ready:
    if (!app.configured) {
        fprintf(stderr, "gles3_harness: never configured\n");
        ncz_harness_die(1);
    }

    /* Draw + swap once BEFORE asking for a frame callback. See the
     * long comment in glmatrix_harness.c — the same applies here. */
    if (ncz_hack_thermal_limits) {
        int fps;
        ncz_hack_thermal_limits(&app.thermal_scale, &fps);
        if (app.thermal_scale < 1.) {
            int old_w = app.width, old_h = app.height;
            apply_render_size(&app, app.nat_w, app.nat_h);
            if (app.width != old_w || app.height != old_h) commit_render_size(&app);
        }
    }
    fprintf(stderr, "[diag] initial draw: %dx%d configured=%d\n",
            app.width, app.height, (int)app.configured);
    hack->draw_cb(&app.mi);
    fprintf(stderr, "[diag] initial draw_cb returned; swapping\n");
    if (!eglSwapBuffers(app.egl_display, app.egl_surface)) {
        fprintf(stderr, "gles3_harness: initial eglSwapBuffers failed (0x%x)\n",
                (unsigned int)eglGetError());
        ncz_harness_die(1);
        return 1;
    }
    {
        static unsigned long _nframes = 0;
        while (app.running) {
            if (wl_display_dispatch_pending(app.display) < 0) {
                app.running = 0;
                break;
            }
            if (wl_display_flush(app.display) < 0 && errno != EAGAIN) {
                app.running = 0;
                break;
            }
            int thermal_fps = 0;
            struct timespec thermal_start;
            if (ncz_hack_thermal_limits) {
                double ceiling;
                ncz_hack_thermal_limits(&ceiling, &thermal_fps);
                if (app.thermal_scale != ceiling) {
                    int old_w = app.width, old_h = app.height;
                    app.thermal_scale = ceiling;
                    apply_render_size(&app, app.nat_w, app.nat_h);
                    if (app.width != old_w || app.height != old_h) commit_render_size(&app);
                }
                if (thermal_fps) clock_gettime(CLOCK_MONOTONIC, &thermal_start);
            }
            _nframes++;
            /* Print "frame #N" for the first 5 frames and every 60th.
             * The "N" printed is the call number of the upcoming draw_and_swap
             * (0-based), matching the convention the validator expects in its
             * [diag] framebuffer frame=N grep. Also call report_framebuffer
             * at frame 4 and every 60th frame so the validator sees the
             * nonblack-pixel sample it needs to distinguish PASS from FAIL.
             *
             * Previously this used a post-increment pattern
             * (`fprintf frame #N; _nframes++; draw_and_swap(N+1)`) which
             * skipped frame 4 entirely — the validator's FIRST_FRAME=4
             * grep never matched and every rss-sdl2 hack got labeled
             * FAIL black despite rendering correctly. See
             * docs/superpowers/rounds/2026-09-26-rss-sdl2-rootcause.md. */
            unsigned long _report_idx = _nframes - 1;
            if (_report_idx < 5 || (_report_idx > 0 && (_report_idx % 60) == 0))
                fprintf(stderr, "[diag] frame #%lu\n", _report_idx);
            draw_and_swap(&app, _nframes, _report_idx);
            ncz_stats_frame();
            if (g_stats_req) { g_stats_req = 0; ncz_stats_print(); }
            if (!hack_sizes_itself(&app) && !thermal_fps && app.thermal_scale >= 1.) adapt_render(&app, _nframes);
            if (thermal_fps) {
                struct timespec end;
                clock_gettime(CLOCK_MONOTONIC, &end);
                long long remain = 1000000000LL / thermal_fps -
                    ((end.tv_sec - thermal_start.tv_sec) * 1000000000LL +
                     end.tv_nsec - thermal_start.tv_nsec);
                if (remain > 0) {
                    const struct timespec rest = {0, (long)remain};
                    nanosleep(&rest, NULL);
                }
            }
        }
    }
    if (app.display) wl_display_roundtrip(app.display);

    /* Run cleanup explicitly here, synchronously, before main() returns
     * and exit() atexit chain runs. Previously this relied solely on
     * atexit(atexit_app_fini) -- but atexit handlers run LIFO, and the
     * NVIDIA GLES/EGL driver registers its own atexit/destructor
     * teardown during context creation, which lands AFTER ours in
     * registration order and therefore runs BEFORE ours at exit time.
     * That tore down GL dispatch trampolines out from under our
     * glDelete* calls -- confirmed via gdb: SIGSEGV jumping to an
     * unmapped address (Cannot access memory) inside
     * ncz_gles3_runtime_fini(), reproduced identically on NVIDIA RTX
     * 2060 and RTX 4500 Ada, never on Mesa/Mali. Calling app_fini()
     * here runs our GL teardown before any other library atexit
     * chain begins; atexit_app_fini g_app-NULL guard makes the
     * still-registered atexit call a safe no-op afterward. */
    app_fini(&app);
    g_app = NULL;
    ncz_audio_layer_shutdown();
    return 0;
}
