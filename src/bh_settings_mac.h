/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_SETTINGS_MAC_H
#define BH_SETTINGS_MAC_H

#include <stddef.h>
#include "ncz_options.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Native macOS settings window for the viewer (AppKit). The controls are
 * built from the engine's own option table, so types, defaults, ranges and
 * choices always match what the renderer accepts. Saved values go to the
 * same blackhole.conf the renderer reads at start. */

/* Register the option table and add "Settings..." (Command-comma) to the
 * application menu. Call once, after the SDL window exists. */
void bh_settings_mac_init(const ncz_opt_def *defs, size_t n, const char *group);

/* The viewer's own NSWindow, so the settings window always stacks above it
 * (fullscreen included). */
void bh_settings_mac_set_host(void *nswindow);

/* Returns 1 once after View > Enter/Exit Full Screen (Control-Command-F). */
int bh_settings_mac_take_fullscreen_toggle(void);

/* Keep the View menu item title in step with the current mode. */
void bh_settings_mac_note_fullscreen(int on);

/* Show the window (no-op before init). Safe to call repeatedly. */
void bh_settings_mac_open(void);
/* Whether the Settings window is on screen (a scene change waits until it closes). */
int bh_settings_mac_is_open(void);

/* Returns 1 once after the user pressed "Apply and Restart": the caller
 * restarts the renderer so the new values take effect. */
int bh_settings_mac_take_apply(void);

/* --settings: run only the settings window as its own app (used by the
 * direct-download screen saver's Options button). Save writes and quits. */
int bh_settings_mac_run_standalone(const ncz_opt_def *defs, size_t n, const char *group);

/* --idle-watch (store build launch agent): start the view as a screen saver
 * after the idle time set in Settings. Does not return. */
int bh_idle_mac_watch(void);

/* The view that the helper starts is a screen saver without macOS's own saver
 * window around it: put its window over the Dock, the menu bar and every Space.
 * The first call for the main display also takes the focus and hides the pointer.
 * Call it again now and then: SDL sets the level back when the focus moves. */
void bh_idle_mac_cover(void *nswindow, int main_display);

/* The app's own full-screen view starts in front of the other apps. */
void bh_mac_activate(void);

/* At app start: repair the login item that runs --idle-watch when it belongs to
 * another build or does not start. Works in the background; no-op without one. */
void bh_idle_mac_check(void);

/* Headless round trip of the model and the config writer, for tests:
 * returns 0 on success and prints the reason on failure. */
int bh_settings_mac_selftest(const ncz_opt_def *defs, size_t n, const char *group,
                             const char *conf_path);

#ifdef __cplusplus
}
#endif

#endif
