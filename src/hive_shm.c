/* SPDX-License-Identifier: Apache-2.0 */
#define _GNU_SOURCE
#include <errno.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <wayland-client.h>

#include "hive_bus.h"
#include "hive_panel.h"
#include "lock_framesrc_proto.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"

#define BUFFER_COUNT 3   /* Same ring size as the existing session-lock producer. */
#define MAX_FRAME_BYTES (128 * 1024 * 1024)

struct rect { int x0, y0, x1, y1; };

struct buffer {
    int fd;
    uint32_t *pixels;
    size_t size;
    struct wl_buffer *wl;
    bool busy, painted;
    hh_layout layout;
};

struct app {
    bool running, status_only, ready, presented;
    int feed, width, height, next_slot, palette;
    uint32_t hash, seq;
    int64_t start, next_frame;
    panel_order work, mach;
    struct buffer buffers[BUFFER_COUNT];
    hh_layout last;
    hive_snapshot snap;
    struct wl_display *display;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct wl_keyboard *keyboard;
    struct wl_pointer *pointer;
    struct wl_touch *touch;
    struct zwlr_layer_shell_v1 *shell;
    struct zwlr_layer_surface_v1 *layer;
    struct xdg_wm_base *wm;
    struct xdg_surface *xdg;
    struct xdg_toplevel *top;
    struct wl_surface *surface;
    int pending_width, pending_height;
};

static int64_t monotonic_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static struct rect clip(struct rect r, struct rect bounds) {
    if (r.x0 < bounds.x0) r.x0 = bounds.x0;
    if (r.y0 < bounds.y0) r.y0 = bounds.y0;
    if (r.x1 > bounds.x1) r.x1 = bounds.x1;
    if (r.y1 > bounds.y1) r.y1 = bounds.y1;
    return r;
}

static bool empty(struct rect r) { return r.x0 >= r.x1 || r.y0 >= r.y1; }

static struct rect join(struct rect a, struct rect b) {
    if (empty(a)) return b;
    if (empty(b)) return a;
    return (struct rect){a.x0 < b.x0 ? a.x0 : b.x0, a.y0 < b.y0 ? a.y0 : b.y0,
                         a.x1 > b.x1 ? a.x1 : b.x1, a.y1 > b.y1 ? a.y1 : b.y1};
}

static struct rect block_rect(const hh_block *b) {
    if (b->h <= 0) return (struct rect){0};
    return (struct rect){(int)b->x, (int)b->y, (int)ceilf(b->x + b->w),
                         (int)ceilf(b->y + b->h)};
}

static struct rect damage(const hh_layout *old, const hh_layout *new, bool valid) {
    struct rect bounds = {0, 0, new->w, new->h};
    if (!valid || old->w != new->w || old->h != new->h ||
        memcmp(old->bg, new->bg, sizeof new->bg) ||
        memcmp(old->ink, new->ink, sizeof new->ink))
        return bounds;
    struct rect r = {0};
    for (size_t i = 0; i < sizeof new->b / sizeof new->b[0]; ++i) {
        if (memcmp(&old->b[i], &new->b[i], sizeof new->b[i])) {
            r = join(r, block_rect(&old->b[i]));
            r = join(r, block_rect(&new->b[i]));
        }
    }
    return clip(r, bounds);
}

static uint32_t rgb(const float color[3], const float bg[3], float a) {
    uint32_t pixel = 0xff000000;
    for (int i = 0; i < 3; ++i)
        pixel |= (uint32_t)((bg[i] + (color[i] - bg[i]) * a) * 255 + 0.5f)
                 << (16 - 8 * i);
    return pixel;
}

static void fill(uint32_t *pixels, int stride, struct rect r, uint32_t pixel) {
    for (int y = r.y0; y < r.y1; ++y)
        for (int x = r.x0; x < r.x1; ++x)
            pixels[(size_t)y * stride + x] = pixel;
}

static void paint(struct buffer *buf, const hh_layout *l) {
    struct rect r = damage(&buf->layout, l, buf->painted);
    fill(buf->pixels, l->w, r, rgb(l->bg, l->bg, 1));
    for (int i = 0; i < l->n; ++i) {
        const hh_block *b = &l->b[i];
        struct rect area = clip(r, block_rect(b));
        if (empty(area)) continue;
        int gh = bho_font_height(BHO_FONT_HUD), gw = bho_font_width(BHO_FONT_HUD);
        int scale = b->px / gh;
        for (int line = 0; line < b->line_count; ++line) {
            const char *str = b->lines[line];
            if (b->line_alpha[line] <= 0) continue;
            int y = (int)b->line_y[line];
            for (int j = 0; str[j] && j < b->line_chars[line]; ++j) {
                int glyph = str[j] - ' ';
                if (glyph <= 0 || glyph >= BHO_NGLYPHS) continue;
                int role = hh_cell_ink(b, line, j);
                uint32_t ink = rgb(l->ink[role], l->bg, b->line_alpha[line]);
                int x = (int)b->x + j * HH_ADVANCE * scale;
                for (int row = 0; row < gh; ++row) {
                    for (int col = 0; col < gw; ++col) {
                        if (!bho_glyph_texel(glyph, col, row)) continue;
                        int gx = x + col * scale, gy = y + row * scale;
                        struct rect dot = {gx, gy, gx + scale, gy + scale};
                        fill(buf->pixels, l->w, clip(dot, area), ink);
                    }
                }
            }
        }
    }
    buf->layout = *l;
    buf->painted = true;
}

static void released(void *data, struct wl_buffer *wl) {
    (void)wl;
    ((struct buffer *)data)->busy = false;
}
static const struct wl_buffer_listener buffer_listener = {released};

static void free_buffer(struct buffer *b) {
    if (b->wl) wl_buffer_destroy(b->wl);
    if (b->pixels) munmap(b->pixels, b->size);
    if (b->fd >= 0) close(b->fd);
    *b = (struct buffer){.fd = -1};
}

static bool alloc_buffer(struct app *a, struct buffer *b) {
    b->size = (size_t)a->width * a->height * 4;
    b->fd = memfd_create("hive-shm", MFD_CLOEXEC);
    if (b->fd < 0 || ftruncate(b->fd, (off_t)b->size) < 0) return false;
    void *p = mmap(NULL, b->size, PROT_READ | PROT_WRITE, MAP_SHARED, b->fd, 0);
    if (p == MAP_FAILED) return false;
    b->pixels = p;
    if (a->shm) {
        struct wl_shm_pool *pool = wl_shm_create_pool(a->shm, b->fd, (int)b->size);
        if (!pool) return false;
        b->wl = wl_shm_pool_create_buffer(pool, 0, a->width, a->height, a->width * 4,
                                         WL_SHM_FORMAT_XRGB8888);
        wl_shm_pool_destroy(pool);
        if (!b->wl) return false;
        wl_buffer_add_listener(b->wl, &buffer_listener, b);
        close(b->fd);
        b->fd = -1;
    }
    return true;
}

static void resize(struct app *a, uint32_t w, uint32_t h) {
    if (!w || !h || w > 16384 || (uint64_t)w * h * 4 > MAX_FRAME_BYTES) {
        a->running = false;
        return;
    }
    if ((int)w == a->width && (int)h == a->height) return;
    for (int i = 0; i < BUFFER_COUNT; ++i) free_buffer(&a->buffers[i]);
    a->width = (int)w;
    a->height = (int)h;
    a->next_frame = 0;
    a->presented = false;
}

static bool feed_send(int sock, uint16_t type, const void *body, uint32_t size, int fd) {
    struct lfs_msg msg = {LFS_MAGIC, type, 0, size};
    struct iovec iov[2] = {{&msg, sizeof msg}, {(void *)body, size}};
    union { struct cmsghdr align; char bytes[CMSG_SPACE(sizeof(int))]; } rights;
    struct msghdr hdr = {.msg_iov = iov, .msg_iovlen = 2};
    if (fd >= 0) {
        hdr.msg_control = rights.bytes;
        hdr.msg_controllen = sizeof rights;
        struct cmsghdr *c = CMSG_FIRSTHDR(&hdr);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof fd);
        memcpy(CMSG_DATA(c), &fd, sizeof fd);
    }
    return sendmsg(sock, &hdr, MSG_NOSIGNAL) == (ssize_t)(sizeof msg + size);
}

static bool connect_feed(struct app *a, const char *name) {
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    if (strlen(name) >= sizeof addr.sun_path) return false;
    strcpy(addr.sun_path, name);
    a->feed = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    struct lfs_hello hello = {LFS_VERSION, LFS_TRANSPORT_SHM, 0};
    return a->feed >= 0
        && connect(a->feed, (struct sockaddr *)&addr, sizeof addr) == 0
        && feed_send(a->feed, LFS_HELLO, &hello, sizeof hello, -1);
}

static void feed_event(struct app *a) {
    struct {
        struct lfs_msg msg;
        union {
            struct { struct lfs_welcome welcome; struct lfs_output output; } init;
            struct lfs_ack ack;
        } body;
    } packet;
    ssize_t n = recv(a->feed, &packet, sizeof packet, MSG_TRUNC);
    if (n < (ssize_t)sizeof packet.msg || packet.msg.magic != LFS_MAGIC ||
        n > (ssize_t)sizeof packet || packet.msg.len != n - (ssize_t)sizeof packet.msg) {
        a->running = false;
        return;
    }
    if (packet.msg.type == LFS_WELCOME && packet.msg.len == sizeof packet.body.init &&
        packet.body.init.welcome.abi == LFS_VERSION &&
        packet.body.init.welcome.transport == LFS_TRANSPORT_SHM &&
        packet.body.init.welcome.n_outputs == 1 && !a->width) {
        const struct lfs_output *out = &packet.body.init.output;
        resize(a, out->width, out->height);
        a->hash = out->name_hash;
        a->ready = true;
    } else if (packet.msg.type == LFS_READY && packet.msg.len == sizeof packet.body.ack &&
               a->seq && packet.body.ack.seq == a->seq - 1) {
        a->ready = true;
    } else {
        a->running = false;
    }
}

static struct buffer *available(struct app *a) {
    if (!a->width) return NULL;
    if (a->feed >= 0) return a->ready ? &a->buffers[a->next_slot] : NULL;
    for (int i = 0; i < BUFFER_COUNT; ++i)
        if (!a->buffers[i].busy) return &a->buffers[i];
    return NULL;
}

static bool draw(struct app *a, struct buffer *b) {
    hh_layout l;
    hh_fields f;
    int64_t now = monotonic_ms();
    hive_display_fields(&f, &a->snap, (double)(now - a->start) / 1000, a->palette);
    f.status_only = a->status_only;
    f.shell_input = a->feed >= 0;
    pin_rows(&a->work, f.work, f.work_ink, &f.nwork);
    pin_rows(&a->mach, f.mach, f.mach_ink, &f.nmach);
    hh_layout_build(&l, &f, a->width, a->height);
    l.w = a->width;
    l.h = a->height;
    a->next_frame = now + (int64_t)(1000 / hh_frame_hz(1, f.stale_age_s < 0));
    struct rect r = damage(&a->last, &l, a->presented);
    if (empty(r)) return true;
    if (!b->pixels && !alloc_buffer(a, b)) return false;
    paint(b, &l);
    if (a->feed >= 0) {
        struct lfs_frame f = {.seq = a->seq++, .output_hash = a->hash,
            .width = a->width, .height = a->height, .stride = a->width * 4,
            .format = LFS_FMT_XRGB8888};
        if (!feed_send(a->feed, LFS_FRAME, &f, sizeof f, b->fd)) return false;
        a->next_slot = (a->next_slot + 1) % BUFFER_COUNT;
        a->ready = false;
    } else {
        wl_surface_attach(a->surface, b->wl, 0, 0);
        wl_surface_damage(a->surface, r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0);
        wl_surface_commit(a->surface);
        b->busy = true;
    }
    a->last = l;
    a->presented = true;
    return true;
}

static void layer_configure(void *data, struct zwlr_layer_surface_v1 *layer,
                            uint32_t serial, uint32_t w, uint32_t h) {
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    resize(data, w, h);
}
static void layer_closed(void *data, struct zwlr_layer_surface_v1 *layer) {
    (void)layer;
    ((struct app *)data)->running = false;
}
static const struct zwlr_layer_surface_v1_listener layer_listener = {layer_configure, layer_closed};

static void wm_ping(void *data, struct xdg_wm_base *wm, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(wm, serial);
}
static const struct xdg_wm_base_listener wm_listener = {wm_ping};

static void xdg_configure(void *data, struct xdg_surface *xdg, uint32_t serial) {
    struct app *a = data;
    xdg_surface_ack_configure(xdg, serial);
    resize(a, a->pending_width, a->pending_height);
}
static const struct xdg_surface_listener xdg_listener = {xdg_configure};

static void top_configure(void *data, struct xdg_toplevel *top, int32_t w, int32_t h,
                          struct wl_array *states) {
    (void)top; (void)states;
    struct app *a = data;
    if (w > 0) a->pending_width = w;
    if (h > 0) a->pending_height = h;
}
static void top_close(void *data, struct xdg_toplevel *top) {
    (void)top;
    ((struct app *)data)->running = false;
}
static const struct xdg_toplevel_listener top_listener = {
    .configure = top_configure, .close = top_close,
};

static void keymap(void *data, struct wl_keyboard *k, uint32_t fmt, int32_t fd, uint32_t n) {
    (void)data; (void)k; (void)fmt; (void)n;
    close(fd);
}
static void key_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *w,
                      struct wl_array *keys) { (void)d; (void)k; (void)s; (void)w; (void)keys; }
static void key_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *w) {
    (void)d; (void)k; (void)s; (void)w;
}
static void key(void *d, struct wl_keyboard *k, uint32_t s, uint32_t t,
                uint32_t code, uint32_t state) {
    (void)k; (void)s; (void)t; (void)code;
    if (state == WL_KEYBOARD_KEY_STATE_PRESSED) ((struct app *)d)->running = false;
}
static void modifiers(void *d, struct wl_keyboard *k, uint32_t s, uint32_t pressed,
                      uint32_t latched, uint32_t locked, uint32_t group) {
    (void)d; (void)k; (void)s; (void)pressed; (void)latched; (void)locked; (void)group;
}
static const struct wl_keyboard_listener keyboard_listener = {
    .keymap = keymap, .enter = key_enter, .leave = key_leave, .key = key, .modifiers = modifiers,
};

static void pointer_enter(void *d, struct wl_pointer *p, uint32_t serial,
                          struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)s; (void)x; (void)y;
    wl_pointer_set_cursor(p, serial, NULL, 0, 0);
}
static void pointer_leave(void *d, struct wl_pointer *p, uint32_t s, struct wl_surface *w) {
    (void)d; (void)p; (void)s; (void)w;
}
static void motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y) {
    (void)p; (void)t; (void)x; (void)y;
    ((struct app *)d)->running = false;
}
static void button(void *d, struct wl_pointer *p, uint32_t s, uint32_t t,
                   uint32_t b, uint32_t state) {
    (void)p; (void)s; (void)t; (void)b;
    if (state == WL_POINTER_BUTTON_STATE_PRESSED) ((struct app *)d)->running = false;
}
static void axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t ax, wl_fixed_t v) {
    (void)p; (void)t; (void)ax; (void)v;
    ((struct app *)d)->running = false;
}
static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter, .leave = pointer_leave, .motion = motion, .button = button, .axis = axis,
};

static void touch_down(void *d, struct wl_touch *p, uint32_t s, uint32_t t,
                       struct wl_surface *w, int32_t id, wl_fixed_t x, wl_fixed_t y) {
    (void)p; (void)s; (void)t; (void)w; (void)id; (void)x; (void)y;
    ((struct app *)d)->running = false;
}
static void touch_up(void *d, struct wl_touch *p, uint32_t s, uint32_t t, int32_t id) {
    (void)d; (void)p; (void)s; (void)t; (void)id;
}
static void touch_motion(void *d, struct wl_touch *p, uint32_t t, int32_t id,
                         wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)p; (void)t; (void)id; (void)x; (void)y;
}
static void touch_frame(void *d, struct wl_touch *p) { (void)d; (void)p; }
static const struct wl_touch_listener touch_listener = {
    .down = touch_down, .up = touch_up, .motion = touch_motion,
    .frame = touch_frame, .cancel = touch_frame,
};

static void seat_caps(void *data, struct wl_seat *seat, uint32_t caps) {
    struct app *a = data;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !a->keyboard) {
        a->keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(a->keyboard, &keyboard_listener, a);
    }
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !a->pointer) {
        a->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(a->pointer, &pointer_listener, a);
    }
    if ((caps & WL_SEAT_CAPABILITY_TOUCH) && !a->touch) {
        a->touch = wl_seat_get_touch(seat);
        wl_touch_add_listener(a->touch, &touch_listener, a);
    }
}
static const struct wl_seat_listener seat_listener = {.capabilities = seat_caps};

static void global(void *data, struct wl_registry *r, uint32_t n, const char *iface, uint32_t v) {
    (void)v;
    struct app *a = data;
    if (!strcmp(iface, wl_compositor_interface.name))
        a->compositor = wl_registry_bind(r, n, &wl_compositor_interface, 1);
    else if (!strcmp(iface, wl_shm_interface.name))
        a->shm = wl_registry_bind(r, n, &wl_shm_interface, 1);
    else if (!a->seat && !strcmp(iface, wl_seat_interface.name)) {
        a->seat = wl_registry_bind(r, n, &wl_seat_interface, 1);
        wl_seat_add_listener(a->seat, &seat_listener, a);
    } else if (!strcmp(iface, zwlr_layer_shell_v1_interface.name))
        a->shell = wl_registry_bind(r, n, &zwlr_layer_shell_v1_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) {
        a->wm = wl_registry_bind(r, n, &xdg_wm_base_interface, 1);
        xdg_wm_base_add_listener(a->wm, &wm_listener, a);
    }
}
static void global_remove(void *d, struct wl_registry *r, uint32_t n) {
    (void)d; (void)r; (void)n;
}
static const struct wl_registry_listener registry_listener = {global, global_remove};

static bool connect_wayland(struct app *a) {
    a->display = wl_display_connect(NULL);
    if (!a->display) return false;
    struct wl_registry *r = wl_display_get_registry(a->display);
    wl_registry_add_listener(r, &registry_listener, a);
    if (wl_display_roundtrip(a->display) < 0 || !a->compositor || !a->shm ||
        (!a->shell && !a->wm)) return false;
    a->surface = wl_compositor_create_surface(a->compositor);
    if (a->shell) {
        a->layer = zwlr_layer_shell_v1_get_layer_surface(a->shell, a->surface, NULL,
                        ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "ncz-hive-shm");
        zwlr_layer_surface_v1_add_listener(a->layer, &layer_listener, a);
        zwlr_layer_surface_v1_set_anchor(a->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_exclusive_zone(a->layer, -1);
        zwlr_layer_surface_v1_set_keyboard_interactivity(a->layer,
                        ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
    } else {
        a->pending_width = 1280;
        a->pending_height = 720;
        a->xdg = xdg_wm_base_get_xdg_surface(a->wm, a->surface);
        xdg_surface_add_listener(a->xdg, &xdg_listener, a);
        a->top = xdg_surface_get_toplevel(a->xdg);
        xdg_toplevel_add_listener(a->top, &top_listener, a);
        xdg_toplevel_set_title(a->top, "Hive Data Screen");
        xdg_toplevel_set_fullscreen(a->top, NULL);
    }
    wl_surface_commit(a->surface);
    return true;
}

static int run(struct app *a, struct hive_bus_reader *reader, int event_fd, int sig_fd) {
    struct pollfd fds[] = {
        {.fd = a->display ? wl_display_get_fd(a->display) : a->feed, .events = POLLIN},
        {.fd = event_fd, .events = POLLIN},
        {.fd = sig_fd, .events = POLLIN},
    };
    while (a->running) {
        int64_t now = monotonic_ms();
        struct buffer *b = available(a);
        if (b && now >= a->next_frame) {
            if (!draw(a, b)) return 1;
            b = available(a);
        }
        /* Without a free buffer the next event is a buffer or a signal. */
        int timeout = !b ? -1 : a->next_frame <= now ? 0 : (int)(a->next_frame - now);
        if (a->display) {
            if (wl_display_prepare_read(a->display) != 0) {
                if (wl_display_dispatch_pending(a->display) < 0) return 1;
                continue;
            }
            fds[0].events = POLLIN;
            if (wl_display_flush(a->display) < 0) {
                if (errno == EAGAIN) fds[0].events |= POLLOUT;
                else { wl_display_cancel_read(a->display); return 1; }
            }
        }
        int rc = poll(fds, sizeof fds / sizeof fds[0], timeout);
        if (a->display) {
            if (rc > 0 && (fds[0].revents & POLLIN)) {
                if (wl_display_read_events(a->display) < 0 ||
                    wl_display_dispatch_pending(a->display) < 0) return 1;
            } else wl_display_cancel_read(a->display);
        }
        if (rc < 0 && errno != EINTR) return 1;
        if (rc <= 0) continue;
        if (fds[2].revents) break;
        if (a->feed >= 0 && fds[0].revents) feed_event(a);
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) break;
        if (fds[1].revents & POLLIN) {
            uint64_t updates;
            if (read(event_fd, &updates, sizeof updates) == sizeof updates)
                hive_bus_reader_snapshot(reader, &a->snap);
        }
    }
    return 0;
}

int main(int argc, char **argv) {
    /* Catalog discovery uses this query even for entries without options. */
    if (argc == 2 && strcmp(argv[1], "--dump-schema") == 0) return 0;
    if (argc != 1) {
        fprintf(stderr, "usage: %s [--dump-schema]\n", argv[0]);
        return 2;
    }
    struct app a = {.running = true, .feed = -1};
    for (int i = 0; i < BUFFER_COUNT; ++i) a.buffers[i].fd = -1;
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGTERM);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGHUP);
    if (sigprocmask(SIG_BLOCK, &signals, NULL) < 0) return 1;
    int sig_fd = signalfd(-1, &signals, SFD_CLOEXEC);
    int event_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (sig_fd < 0 || event_fd < 0) return 1;

    a.start = monotonic_ms();
    a.status_only = getenv("NCZ_HIVE_STATUS_ONLY") != NULL;
    a.palette = hh_palette_parse(getenv("NCZ_HIVE_PALETTE"), NULL);
    hive_display_init(&a.snap);
    if (a.status_only)
        snprintf(a.snap.last_error, sizeof a.snap.last_error, "Graphics paused for Hive");
    const char *url = getenv(HIVE_BUS_URL_ENV);
    struct hive_bus_reader *reader = NULL;
    if (!a.status_only && url && *url) reader = hive_bus_reader_start_notify(url, 5, event_fd);

    const char *feed = getenv("NCZ_FEED_SOCKET");
    bool connected = feed && *feed ? connect_feed(&a, feed) : connect_wayland(&a);
    if (!connected) fprintf(stderr, "hive_shm: could not connect to the lock feed or Wayland\n");
    int rc = connected ? run(&a, reader, event_fd, sig_fd) : 1;
    hive_bus_reader_stop(reader);
    for (int i = 0; i < BUFFER_COUNT; ++i) free_buffer(&a.buffers[i]);
    if (a.display) wl_display_disconnect(a.display);
    if (a.feed >= 0) close(a.feed);
    close(event_fd);
    close(sig_fd);
    return rc;
}
