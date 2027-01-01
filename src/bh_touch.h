/* SPDX-License-Identifier: Apache-2.0 */
/* The viewer's own turn on a touch screen, on top of the scene's camera. Only
 * builds with BH_TOUCH_VIEW have it (ports/ios); every other build keeps the
 * shader and the camera it had. */
#ifndef BH_TOUCH_H
#define BH_TOUCH_H

#ifdef BH_TOUCH_VIEW
#define BH_TOUCH_DEFINE "#define BH_TOUCH_VIEW 1\n"
/* From the harness, on the render thread, fixed for the length of a frame:
 * [0..3]  the turn: yaw, pitch (radians), zoom (1 = the scene's own size), roll
 * [4..7]  a piloted eye: its place in r_s, and how much of it applies (0..1)
 * [8..11] where the piloted eye looks (unit vector), then 0
 * [12..15] a pan of the gaze: x, y in half screen heights (the picture moves
 *          right and up), then 0, 0
 * With weight 0 the scene's own camera flies (the autopilot). Both renderers
 * place the real eye there, so the bending of light follows it. */
#define BH_TOUCH_FLOATS 16
void bh_touch_view(float view[BH_TOUCH_FLOATS]);
/* The single hole's eye after framing and touch, in Schwarzschild radii. */
void bh_touch_camera(const float place[3]);
/* The scene's clock, for share codes: where this start begins, whether the
 * viewer's host holds it still, and what the frame being drawn shows. */
double bh_touch_start_time(void);
int bh_touch_held(void);
double bh_touch_hold_at(void); /* the clock stops on reaching it; 0: none */
void bh_touch_drew_time(double seconds);
#define bh_touch_upload(location) \
    do { float view_[BH_TOUCH_FLOATS]; bh_touch_view(view_); glUniform4fv((location), 4, view_); } while (0)
#else
#define BH_TOUCH_DEFINE ""
#define bh_touch_upload(location) ((void)sizeof(location))
#endif

#endif
