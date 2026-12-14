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
enum { NCZ_SS_DATA = 0, NCZ_SS_MIRROR = 1, NCZ_SS_SCENE = 2, NCZ_SS_OFF = 3, NCZ_SS_INVALID = -1 };
enum { NCZ_ROLE_SCENE = 0, NCZ_ROLE_DATA = 1 };

/* "data" (also NULL and ""), "mirror", "scene" or "off". */
static inline int ncz_ss_parse(const char *s)
{
    if (!s || !*s || !strcmp(s, "data")) return NCZ_SS_DATA;
    if (!strcmp(s, "mirror")) return NCZ_SS_MIRROR;
    if (!strcmp(s, "scene")) return NCZ_SS_SCENE;
    if (!strcmp(s, "off")) return NCZ_SS_OFF;
    return NCZ_SS_INVALID;
}

/* Turn a display plan (indices of every display to cover) into the processes to
 * run: the primary display first and rendering the scene, then the others with the
 * role the mode gives them. Mode off keeps the primary only. A primary that is not
 * in the plan falls back to its first entry. plan[] is rewritten in place and
 * roles[] filled (same capacity); returns the process count. */
static inline int ncz_ss_assign(int *plan, int *roles, int n, int primary, int mode)
{
    if (n <= 0) return 0;
    int at = 0;
    for (int i = 0; i < n; i++) if (plan[i] == primary) { at = i; break; }
    int first = plan[at];
    for (int i = at; i > 0; i--) plan[i] = plan[i - 1];
    plan[0] = first;
    roles[0] = NCZ_ROLE_SCENE;
    if (mode == NCZ_SS_OFF) return 1;
    for (int i = 1; i < n; i++) roles[i] = mode == NCZ_SS_DATA ? NCZ_ROLE_DATA : NCZ_ROLE_SCENE;
    return n;
}

#endif
