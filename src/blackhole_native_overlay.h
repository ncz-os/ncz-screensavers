/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_native_overlay.h - which pass draws the text overlay this frame.
 *
 * The engine draws the scene into the frame the harness gives it. When that
 * frame is smaller than the drawable (render scale below 1, a render-height
 * cap), the harness upscales it to the drawable, and text drawn into the scene
 * frame is resampled with the picture and comes out soft. A harness that can
 * draw after its own upscale announces the drawable size before the scene draw
 * (bhn_announce); the scene draw then leaves the overlay owed instead of
 * drawing it (bhn_scene_done) and the harness collects it once, at drawable
 * size, with the default framebuffer bound (bhn_take).
 *
 * A harness that never announces (the Wayland harness, where the compositor
 * does the upscale) is never deferred: the scene draw draws the overlay itself,
 * exactly as before. So is a frame whose scene size equals the drawable.
 *
 * Pure state, no GL: tests/test_blackhole_overlay_native.c drives it.
 */
#ifndef BLACKHOLE_NATIVE_OVERLAY_H
#define BLACKHOLE_NATIVE_OVERLAY_H

typedef struct {
    int want_w, want_h;     /* drawable size announced for the next scene draw; 0 = none */
    int apart;              /* leave the scene frame without text whatever its size */
    int owed;               /* the last scene draw deferred its overlay */
    int w, h;               /* drawable size the owed overlay is drawn at */
    int scene_w, scene_h;   /* scene frame size of the deferred frame */
} bh_native_overlay;

/* Harness: the drawable is w x h; call before the scene draw. A non-positive
 * size withdraws the announcement. */
static inline void bhn_announce(bh_native_overlay *n, int w, int h)
{
    n->want_w = w > 0 && h > 0 ? w : 0;
    n->want_h = w > 0 && h > 0 ? h : 0;
}

/* Scene draw: called once per frame after the scene pass with the scene frame
 * size. Returns nonzero when the overlay is left for the harness (it is then
 * owed), zero when the scene draw must draw it now. Consumes the announcement,
 * so a harness that stops announcing is back to in-scene drawing next frame. */
static inline int bhn_scene_done(bh_native_overlay *n, int scene_w, int scene_h)
{
    int defer = n->want_w > 0 && n->want_h > 0 &&
                (n->apart || n->want_w != scene_w || n->want_h != scene_h);
    n->owed = defer;
    if (defer) {
        n->w = n->want_w;
        n->h = n->want_h;
        n->scene_w = scene_w;
        n->scene_h = scene_h;
    }
    n->want_w = n->want_h = 0;
    return defer;
}

/* Harness: after the upscale, drawable bound. Returns nonzero exactly once per
 * deferred frame and fills the sizes; zero when nothing is owed. */
static inline int bhn_take(bh_native_overlay *n, int *w, int *h, int *scene_w, int *scene_h)
{
    if (!n->owed) return 0;
    n->owed = 0;
    *w = n->w;
    *h = n->h;
    *scene_w = n->scene_w;
    *scene_h = n->scene_h;
    return 1;
}

#endif
