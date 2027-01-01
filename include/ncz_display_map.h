/* SPDX-License-Identifier: Apache-2.0 */
/* Pure display-selection helpers shared by the SDL harness and its unit test.
 * No SDL, no GPU: just integer rectangles and option strings. */
#ifndef NCZ_DISPLAY_MAP_H
#define NCZ_DISPLAY_MAP_H

#include <stdlib.h>
#include <string.h>

typedef struct { int x, y, w, h; } ncz_disp_rect;

enum { NCZ_DISP_INVALID = -1, NCZ_DISP_SINGLE = 0, NCZ_DISP_ALL = 1 };

/* Parse a --display value: "all" or a non-negative decimal index. */
static inline int ncz_disp_parse(const char *s, int *index)
{
    char *end = NULL;
    long v;
    if (!s || !*s) return NCZ_DISP_INVALID;
    if (!strcmp(s, "all")) { *index = -1; return NCZ_DISP_ALL; }
    v = strtol(s, &end, 10);
    if (*end || v < 0 || v > 63) return NCZ_DISP_INVALID;
    *index = (int)v;
    return NCZ_DISP_SINGLE;
}

/* Parse "x,y,w,h" (x and y may be negative); returns 1 on success. */
static inline int ncz_disp_parse_rect(const char *s, ncz_disp_rect *r)
{
    long v[4];
    char *end;
    if (!s || !*s) return 0;
    for (int i = 0; i < 4; i++) {
        v[i] = strtol(s, &end, 10);
        if (end == s || (i < 3 ? *end != ',' : *end != '\0')) return 0;
        s = end + (i < 3);
    }
    if (v[2] <= 0 || v[3] <= 0) return 0;
    r->x = (int)v[0]; r->y = (int)v[1]; r->w = (int)v[2]; r->h = (int)v[3];
    return 1;
}

static inline long ncz_disp_overlap(const ncz_disp_rect *a, const ncz_disp_rect *b)
{
    long x0 = a->x > b->x ? a->x : b->x, y0 = a->y > b->y ? a->y : b->y;
    long x1 = a->x + a->w < b->x + b->w ? a->x + a->w : b->x + b->w;
    long y1 = a->y + a->h < b->y + b->h ? a->y + a->h : b->y + b->h;
    return (x1 > x0 && y1 > y0) ? (x1 - x0) * (y1 - y0) : 0;
}

/* Index of the display whose bounds overlap `want` the most, or -1 if none. */
static inline int ncz_disp_match_rect(const ncz_disp_rect *disp, int n, const ncz_disp_rect *want)
{
    int best = -1;
    long best_area = 0;
    for (int i = 0; i < n; i++) {
        long a = ncz_disp_overlap(&disp[i], want);
        if (a > best_area) { best_area = a; best = i; }
    }
    return best;
}

/* Which displays an engine process must cover. mode/index come from
 * ncz_disp_parse (or NCZ_DISP_ALL by default when nothing was requested).
 * Writes display indices to out[] and returns how many; an out-of-range
 * single index falls back to display 0 so a hot-unplug never leaves a black
 * screen with no engine. */
static inline int ncz_disp_plan(int mode, int index, int count, int *out, int cap)
{
    int n = 0;
    if (count <= 0 || cap <= 0) return 0;
    if (mode == NCZ_DISP_ALL) {
        for (int i = 0; i < count && n < cap; i++) out[n++] = i;
        return n;
    }
    out[0] = (index >= 0 && index < count) ? index : 0;
    return 1;
}

/* Second screen (docs/BLACKHOLE-DATA-SCREEN.md): with several displays, one renders
 * the scene and the others show the data panel. Shared by the SDL harness and the
 * Windows .scr launcher (ports/windows/saver_plan.h wraps it). */
enum { NCZ_SS_DATA = 0, NCZ_SS_MIRROR = 1, NCZ_SS_SCENE = 2, NCZ_SS_OFF = 3, NCZ_SS_BLACK = 4,
       NCZ_SS_INVALID = -1 };
enum { NCZ_ROLE_SCENE = 0, NCZ_ROLE_DATA = 1, NCZ_ROLE_BLACK = 2 };

/* "data" (also NULL and ""), "mirror", "scene", "black" or "off". */
static inline int ncz_ss_parse(const char *s)
{
    if (!s || !*s || !strcmp(s, "data")) return NCZ_SS_DATA;
    if (!strcmp(s, "mirror")) return NCZ_SS_MIRROR;
    if (!strcmp(s, "scene")) return NCZ_SS_SCENE;
    if (!strcmp(s, "black")) return NCZ_SS_BLACK;
    if (!strcmp(s, "off")) return NCZ_SS_OFF;
    return NCZ_SS_INVALID;
}

/* Turn a display plan (indices of every display to cover) into the processes to
 * run: the primary display first and rendering the scene, then the others with the
 * role the mode gives them. Mode off keeps the primary only; mode black marks every
 * other display as a plain black window (no engine process). A primary that is not
 * in the plan falls back to its first entry. Both arrays must hold n elements;
 * returns 0 for a non-positive count or missing array. */
static inline int ncz_ss_assign(int *plan, int *roles, int n, int primary, int mode)
{
    if (n <= 0 || !plan || !roles) return 0;
    /* An out-of-range primary still falls back to plan[0], but clamp it to a
     * real plan entry rather than scanning with a stale index. */
    if (primary < 0 || primary >= n) primary = plan[0];
    int at = 0;
    for (int i = 0; i < n; i++) if (plan[i] == primary) { at = i; break; }
    int first = plan[at];
    for (int i = at; i > 0; i--) plan[i] = plan[i - 1];
    plan[0] = first;
    roles[0] = NCZ_ROLE_SCENE;
    if (mode == NCZ_SS_OFF) return 1;
    for (int i = 1; i < n; i++)
        roles[i] = mode == NCZ_SS_DATA ? NCZ_ROLE_DATA
                 : mode == NCZ_SS_BLACK ? NCZ_ROLE_BLACK : NCZ_ROLE_SCENE;
    return n;
}

/* Monitor layout (Windows installer and settings program, docs/WINDOWS-INSTALL.md).
 * One setting with four choices decides what every monitor does:
 *   single      one monitor, or no twin detected: the scene on one display, nothing
 *               else touched (locked when the machine has one monitor);
 *   twin        every display shows the visual; with `independent` clear each
 *               display runs its own scene (mirror: one shared launch seed);
 *   single+data the visual on one chosen display, the science-facts data screen on
 *               every other;
 *   single+blank the visual on one chosen display, a plain black window on every
 *               other.
 * `chosen` is the display index that carries the visual; a value that no longer
 * exists falls back to `primary`, so a hot-unplug never leaves a black screen. */
enum { NCZ_LAYOUT_SINGLE = 0, NCZ_LAYOUT_TWIN = 1, NCZ_LAYOUT_DATA = 2, NCZ_LAYOUT_BLANK = 3,
       NCZ_LAYOUT_INVALID = -1 };

/* "single" (also NULL and ""), "twin", "single+data" or "single+blank". */
static inline int ncz_layout_parse(const char *s)
{
    if (!s || !*s || !strcmp(s, "single")) return NCZ_LAYOUT_SINGLE;
    if (!strcmp(s, "twin")) return NCZ_LAYOUT_TWIN;
    if (!strcmp(s, "single+data")) return NCZ_LAYOUT_DATA;
    if (!strcmp(s, "single+blank")) return NCZ_LAYOUT_BLANK;
    return NCZ_LAYOUT_INVALID;
}

/* Which monitor carries the visual: the chosen one when it still exists, else the
 * primary. `count` is the number of monitors now attached; <= 0 means unknown, and
 * then the chosen index is kept as it is. */
static inline int ncz_layout_display(int layout, int primary, int chosen, int count)
{
    /* Sanitize the fallback first: want is derived from primary below, so
     * clamping primary afterwards would only fix a dead local while want kept
     * the out-of-range index. */
    if (primary < 0) primary = 0;
    if (count > 0 && primary >= count) primary = 0;
    int want = (layout == NCZ_LAYOUT_DATA || layout == NCZ_LAYOUT_BLANK) ? chosen : primary;
    if (want < 0 || (count > 0 && want >= count)) want = primary;
    return want;
}

/* Fill plan[]/roles[] from the layout settings. plan[] holds every display to cover
 * (saver_plan_displays, or the SDL display list); roles[] is the same length and
 * the plan is rewritten in place so plan[0] is the display that renders the scene.
 * Returns the process count (1 for single, twin with one display, or an unknown
 * count; 0 when there are no displays at all). Extra monitors beyond the second
 * follow the second-screen role of the layout: data, scene, or a black window. */
static inline int ncz_layout_plan(int *plan, int *roles, int n, int primary, int chosen,
                                  int layout, int independent)
{
    if (n <= 0) return 0;
    if (layout == NCZ_LAYOUT_INVALID) layout = NCZ_LAYOUT_SINGLE;
    if (layout == NCZ_LAYOUT_SINGLE) {
        /* One display renders the scene. Move it to the front of the plan so plan[0]
         * is the display that actually draws, not whatever an earlier layout left. */
        int which = ncz_layout_display(NCZ_LAYOUT_SINGLE, primary, chosen, n);
        int at = 0;
        for (int i = 0; i < n; i++) if (plan[i] == which) { at = i; break; }
        int first = plan[at];
        for (int i = at; i > 0; i--) plan[i] = plan[i - 1];
        plan[0] = first;
        roles[0] = NCZ_ROLE_SCENE;
        return 1;
    }
    int which = ncz_layout_display(layout, primary, chosen, n);
    int at = 0;
    for (int i = 0; i < n; i++) if (plan[i] == which) { at = i; break; }
    int first = plan[at];
    for (int i = at; i > 0; i--) plan[i] = plan[i - 1];
    plan[0] = first;
    roles[0] = NCZ_ROLE_SCENE;
    if (layout == NCZ_LAYOUT_TWIN) {
        /* Twin is read as "two displays both showing the visual". The role is a scene
         * either way; the independent-scenes checkbox decides whether the displays
         * mirror (ncz_layout_mirror says so and the launcher shares one seed) or each
         * run their own scene, so the flag is not part of the role here. */
        (void)independent;
        for (int i = 1; i < n; i++) roles[i] = NCZ_ROLE_SCENE;
        return n;
    }
    if (layout == NCZ_LAYOUT_DATA) {
        for (int i = 1; i < n; i++) roles[i] = NCZ_ROLE_DATA;
        return n;
    }
    /* single+blank: the visual on one display, plain black windows on the others. */
    roles[0] = NCZ_ROLE_SCENE;
    for (int i = 1; i < n; i++) roles[i] = NCZ_ROLE_BLACK;
    return n;
}

/* Non-zero when a twin must share one launch seed, so both displays show the same
 * black hole. The independent-scenes checkbox means each display gets its own. */
static inline int ncz_layout_mirror(int layout, int independent)
{
    return layout == NCZ_LAYOUT_TWIN && !independent;
}

#endif
