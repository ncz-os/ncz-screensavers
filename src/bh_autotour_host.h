/* SPDX-License-Identifier: Apache-2.0 */
/* bh_autotour_host.h - what a host shell (a touch screen, a "Tour" button) may
 * call on the running Black Hole engine. */
#ifndef BH_AUTOTOUR_HOST_H
#define BH_AUTOTOUR_HOST_H
#include <stdint.h>

/* The seed and the scene's clock of the picture on screen, for a share code.
 * 0 when nothing is drawn yet. */
int ncz_bh_share_state(uint32_t *seed, double *seconds);
/* A drag or pinch: degrees around and up, and a factor on the subject's size
 * (1 = none). The tour stops and the camera follows the user; it resumes by
 * itself after 45 s without input. */
void ncz_bh_autotour_drag(double daz_deg, double del_deg, double zoom);
void ncz_bh_autotour_resume(void);
/* A watch-sized screen: fewer views, the object larger. */
void ncz_bh_autotour_small_screen(int on);
/* Switch the tour on or off while running. */
void ncz_bh_autotour_set(int on);
/* Fly tour n of the scene's named tours (bh_autotour_flights.h), or -1 for
 * the random deal. */
void ncz_bh_autotour_choose(int n);
/* 0 off, 1 touring, 2 the user has the camera. */
int ncz_bh_autotour_state(void);
/* The name of the current view, "" when there is none. */
const char *ncz_bh_autotour_caption(void);
/* The tour camera of the last frame: angle round the axis and above the plane,
 * radians; the subject's size on screen; how far along the view is, 0..1.
 * Returns 0 when no tour is flying. */
int ncz_bh_autotour_pose(double out[4]);
/* Completed passes over the scene's views. */
long ncz_bh_autotour_rounds(void);
/* The scene's event cycle, for a host that changes scenes by itself: change
 * only when the value this returns has gone up since the scene was shown, so
 * no event is cut off. Returns the completed cycles, or -1 for a scene with no
 * event (change it at any time). cycle_seconds and into_seconds, when not
 * NULL, get the length of a cycle and the place in it, in seconds of play.
 * Call on the thread that draws. */
long ncz_bh_scene_cycle(double *cycle_seconds, double *into_seconds);

#endif
