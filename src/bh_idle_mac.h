/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_IDLE_MAC_H
#define BH_IDLE_MAC_H

#import <Foundation/Foundation.h>
#import <ServiceManagement/ServiceManagement.h>

/* Registration of the idle helper (login item) of the store bundle. Shared by the
 * settings window and the launch check; see bh_idle_mac.m. */

#define BH_IDLE_AGENT @"com.ncz-os.blackhole.store.idle.plist"
#define BH_IDLE_ENABLED @"IdleSaverEnabled"
#define BH_IDLE_MINUTES @"IdleSaverMinutes"
#define BH_IDLE_PAUSED @"IdleSaverPaused"  /* Pause Idle Start in the helper's menu */
#define BH_IDLE_QUIT @"IdleHelperQuit"     /* the user quit the helper: do not repair it */

/* The helper asks a running app to show its settings window, and the app answers.
 * The object of both is the bundle identifier; a sandboxed app may send no more. */
#define BH_SETTINGS_SHOW @"com.ncz-os.blackhole.settings.show"
#define BH_SETTINGS_SHOWN @"com.ncz-os.blackhole.settings.shown"

typedef enum { BH_IDLE_NONE, BH_IDLE_ADD, BH_IDLE_REMOVE, BH_IDLE_READD, BH_IDLE_VERIFY } bh_idle_action;

/* What the registration needs, from the user's choice and what macOS reports. */
bh_idle_action bh_idle_mac_plan(BOOL want, SMAppServiceStatus status, BOOL same_build);

/* When the helper starts the view. All times in seconds. */
typedef struct { BOOL armed; double since; } bh_idle_state;
typedef struct { double now, idle; NSInteger minutes; BOOL on, paused, busy; } bh_idle_input;
BOOL bh_idle_mac_step(bh_idle_state *s, bh_idle_input in);

/* The bundle carries the helper (not in the direct-download build). */
BOOL bh_idle_mac_available(void);
SMAppService *bh_idle_mac_service(void);

/* The setting was applied: add, repair or remove the helper now. */
NSError *bh_idle_mac_commit(BOOL want);

/* The helper is registered but did not start, even after a repair. */
BOOL bh_idle_mac_not_starting(void);

int bh_idle_mac_selftest(void);

#endif
