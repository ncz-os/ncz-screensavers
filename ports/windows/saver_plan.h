/* SPDX-License-Identifier: Apache-2.0 */
/* Pure decision logic for the Windows .scr launcher. No Windows headers, so it
 * builds and runs on any host with plain cc (tests/test_windows_saver_plan.c). */
#ifndef NCZ_SAVER_PLAN_H
#define NCZ_SAVER_PLAN_H

#include <stddef.h>
#include "../../include/ncz_display_map.h"

enum saver_mode { SAVER_IGNORE = 0, SAVER_RUN, SAVER_PREVIEW, SAVER_CONFIG };

struct saver_cmd {
    enum saver_mode mode;
    unsigned long long hwnd; /* /p <hwnd>, /c:<hwnd>; 0 when absent */
    const char *extra;       /* /s only: extra engine arguments after the mode (diagnostics); "" normally */
};

#define SAVER_MAX_DISPLAYS 8
/* A child that exits non-zero this soon after start failed to start (bad
 * display, no GPU); the launcher ignores it and keeps the other monitors. */
#define SAVER_EARLY_FAIL_MS 5000

static inline int saver_lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

/* Windows passes /s, /c, /c:<hwnd>, /p <hwnd>, /p:<hwnd>, /a <hwnd>; '-' is
 * accepted too. An empty command line means configure, per the .scr
 * convention (double-click on the file). Anything unknown is ignored. */
static inline struct saver_cmd saver_parse(const char *cmd)
{
    struct saver_cmd r = { SAVER_IGNORE, 0, "" };
    if (!cmd) cmd = "";
    while (*cmd == ' ' || *cmd == '\t') cmd++;
    if (!*cmd) { r.mode = SAVER_CONFIG; return r; }
    if (*cmd != '/' && *cmd != '-') return r;
    int c = saver_lower((unsigned char)cmd[1]);
    const char *p = cmd + 2;
    if (c == 's' && (!*p || *p == ' ' || *p == ':')) r.mode = SAVER_RUN;
    else if (c == 'c' && (!*p || *p == ' ' || *p == ':')) r.mode = SAVER_CONFIG;
    else if (c == 'p' && (!*p || *p == ' ' || *p == ':')) r.mode = SAVER_PREVIEW;
    else return r;
    if (r.mode == SAVER_RUN && *p == ' ') {
        while (*p == ' ') p++;
        r.extra = p;
    } else if (*p == ':' || *p == ' ') {
        while (*p == ':' || *p == ' ') p++;
        unsigned long long v = 0;
        int digits = 0;
        while (*p >= '0' && *p <= '9' && digits < 20) { v = v * 10 + (unsigned)(*p - '0'); p++; digits++; }
        r.hwnd = v;
    }
    if (r.mode == SAVER_PREVIEW && !r.hwnd) r.mode = SAVER_IGNORE;
    return r;
}

/* One engine process per monitor. out[i] is the --display=N value. When the
 * monitor count is unknown (<= 0) run a single process with no --display
 * (out[0] = -1), which is the previous behaviour. Returns the process count. */
static inline int saver_plan_displays(int monitor_count, int *out, int cap)
{
    if (cap < 1) return 0;
    if (monitor_count <= 0) { out[0] = -1; return 1; }
    int n = monitor_count > SAVER_MAX_DISPLAYS ? SAVER_MAX_DISPLAYS : monitor_count;
    if (n > cap) n = cap;
    for (int i = 0; i < n; i++) out[i] = i;
    return n;
}

/* Second screen (docs/BLACKHOLE-DATA-SCREEN.md). The registry value SecondScreen
 * (data, mirror, scene, off; default data) says what the monitors other than the
 * primary one do. saver_plan_roles turns the plan from saver_plan_displays into the
 * processes to start: the primary monitor first (scene), then the rest as
 * data (role NCZ_ROLE_DATA) or as scenes. With one monitor, or a plan of one, it
 * changes nothing. An unknown value means data. Returns the process count. */
static inline int saver_second_screen_mode(const char *value)
{
    int m = ncz_ss_parse(value);
    return m == NCZ_SS_INVALID ? NCZ_SS_DATA : m;
}

static inline int saver_plan_roles(int n, int *plan, int *roles, int primary, int mode)
{
    if (n <= 1) {
        if (n == 1) roles[0] = NCZ_ROLE_SCENE;
        return n;
    }
    return ncz_ss_assign(plan, roles, n, primary, mode);
}

/* A child exiting normally (input on its monitor) ends the whole saver. An
 * early non-zero exit is a launch failure of that one monitor only. */
static inline int saver_child_exit_ends_saver(unsigned long exit_code, unsigned long runtime_ms)
{
    return !(exit_code != 0 && runtime_ms < SAVER_EARLY_FAIL_MS);
}

#endif
