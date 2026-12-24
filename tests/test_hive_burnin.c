/* SPDX-License-Identifier: Apache-2.0 */
/* Two hours of static snapshots. Count a pixel once per second whenever
 * any glyph or even its faint GL glow covers it, regardless of ink. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hive_hud.h"

#define RUN_S 7200
#define HOLDS (RUN_S / HH_HOLD_S)
/* A still frame lights the same pixels for a whole hold, and different text
 * can cover a pixel in several holds in a row. */
#define MAX_LIT_SHARE 0.36
#define MAX_LIT_RUN_S (15 * HH_HOLD_S)

static int failed, checks;

static void check(const char *name, int ok) {
    checks++;
    printf("  %s: %s\n", ok ? "PASS" : "FAIL", name);
    failed += !ok;
}

static void job(hh_job *j, int i, const char *status) {
    static const char *const hosts[] = {"workshop-a", "workshop-b", "lab", "big-builder"};
    static const char *const repos[] = {"ncz-screensavers", "etlantis", "installer", "fleet-ops"};
    static const char *const branches[] = {
        "hv/la-hive-saver-20261219", "main", "hv/a-rather-long-branch-name-for-one-row-20261218-r2"};
    static const char *const models[] = {"deepseek-flash", "vendor/a-large-model-550b", "m3"};
    memset(j, 0, sizeof *j);
    snprintf(j->short_id, sizeof j->short_id, "01a2%04d", i);
    snprintf(j->host, sizeof j->host, "%s", hosts[i % 4]);
    snprintf(j->repo, sizeof j->repo, "%s", repos[i % 4]);
    snprintf(j->branch, sizeof j->branch, "%s", branches[i % 3]);
    snprintf(j->model, sizeof j->model, "%s", models[i % 3]);
    snprintf(j->status, sizeof j->status, "%s", status);
    j->local = i % 4 == 0;
    j->elapsed_s = j->ended_ago_s = 40 + 700L * i;
}

enum { QUIET, BUSY };
static const char *const case_name[] = {"quiet", "busy"};

static void fixture(hh_fields *f, int which) {
    memset(f, 0, sizeof *f);
    snprintf(f->host, sizeof f->host, "workshop-a");
    strcpy(f->clock, "2026-12-22 14:15:16");
    f->worker_active = 1;
    f->slots = f->drain = f->build_gate = -1;
    f->hosts_online = 16;
    f->njobs = which == QUIET ? 0 : HH_JOB_LINES;
    f->nothers = which == QUIET ? 0 : HH_JOB_LINES;
    f->ndone = which == QUIET ? 1 : HH_DONE_ROWS;
    f->jobs_total = f->njobs;
    f->claimed = f->njobs + f->nothers;
    for (int i = 0; i < f->njobs; i++) job(&f->jobs[i], i * 4, "running");
    for (int i = 0; i < f->nothers; i++) job(&f->others[i], i % 3 + 1 + i / 3 * 4, "claimed");
    for (int i = 0; i < f->ndone; i++)
        job(&f->done[i], i, i % 4 == 1 ? "failed" : i % 5 == 3 ? "canceled" : "done");
    f->nwork = f->nmach = which == QUIET ? 1 : HH_PANEL_LINES;
    for (int i = 0; i < f->nwork; i++) {
        snprintf(f->work[i], sizeof f->work[i], "/srv/volume-%d 500 of 900 GB free 40%%", i);
        snprintf(f->mach[i], sizeof f->mach[i], "machine line %d with a 32-core processor", i);
    }
    if (which == BUSY) f->mach_ink[1] = HH_INK_FAIL;
    static const char *const names[] = {"freebuff", "codex", "agy", "grok", "muse-code", "hanzo"};
    f->nseats = which == QUIET ? 6 : HH_SEATS;
    for (int i = 0; i < f->nseats; i++) {
        hh_seat *s = &f->seats[i];
        if (i < 6) snprintf(s->key, sizeof s->key, "%s", names[i]);
        else snprintf(s->key, sizeof s->key, "seat-number-%02d", i % 100);
        if (which == QUIET) continue;
        s->state = i % 4;
        s->jobs = 1 + i % 2;
        snprintf(s->note, sizeof s->note, "cooling");
        if (s->state == HH_SEAT_OFFLINE) continue;
        snprintf(s->host, sizeof s->host, "big-builder-%02d", i);
        snprintf(s->model, sizeof s->model, "vendor/a-large-model-550b");
        if (s->state == HH_SEAT_IN_USE) snprintf(s->job, sizeof s->job, "01a3%04d", i);
    }
}

typedef struct { int x0, y0, x1, y1; } box;
typedef struct { uint16_t last, streak, longest, total; } pixel;

/* Visit only lit pixels. A gap in the timestamps breaks a streak, even
 * when a different character next occupies that pixel. Start time at 1. */
static inline void hit(pixel *p, int t) {
    if (p->last == t) return;
    p->streak = p->last + 1 == t ? p->streak + 1 : 1;
    if (p->longest < p->streak) p->longest = p->streak;
    p->last = t;
    p->total++;
}

static void light(pixel *pixels, int w, const hh_block *b, int k, int t, int glow) {
    int scale = b->px / BHO_CELL_H;
    int adv = HH_ADVANCE * scale;
    for (int j = 0; j < b->line_chars[k]; j++) {
        int glyph = b->lines[k][j] - ' ';
        if (glyph <= 0) continue;
        pixel *origin = pixels + (int)b->line_y[k] * w + (int)b->x + j * adv;
        for (int y = 0; y < BHO_CELL_H; y++)
            for (int x = 0; x < BHO_CELL_W; x++) {
                if (!bho_glyph_texel(glyph, x, y)) continue;
                for (int dy = 0; dy < scale; dy++) {
                    pixel *row = origin + (y * scale + dy) * w + x * scale;
                    for (int dx = 0; dx < scale; dx++) {
                        hit(row + dx, t);
                        if (glow) hit(row + dx + HH_GLOW_DY * w + HH_GLOW_DX, t);
                    }
                }
            }
    }
}

static int apart(box a, box b) {
    return a.x1 <= b.x0 || b.x1 <= a.x0 || a.y1 <= b.y0 || b.y1 <= a.y0;
}

static int valid(const hh_layout *l) {
    box blocks[HH_Q_COUNT];
    unsigned seen = 0;
    for (int i = 0; i < l->n; i++) {
        const hh_block *b = &l->b[i];
        seen |= 1u << b->q;
        box r = {b->x, b->y, b->x + b->w, b->y + b->h};
        if (r.x0 <= 0 || r.y0 <= 0 || r.x1 >= l->w || r.y1 >= l->h ||
            b->line_count < 1 || b->line_count > HH_MAX_LINES) return 0;
        for (int j = 0; j < i; j++) if (!apart(blocks[j], r)) return 0;
        blocks[i] = r;
        int scale = b->px / BHO_CELL_H, bottom = r.y0;
        if (scale < 1 || b->px != BHO_CELL_H * scale) return 0;
        for (int k = 0; k < b->line_count; k++) {
            int len = strlen(b->lines[k]);
            int right = r.x0 + (len * HH_ADVANCE - 1) * scale + HH_GLOW_DX;
            if (len > b->max_chars || right > r.x1 || b->line_alpha[k] <= 0 ||
                b->line_chars[k] != len || b->line_y[k] < bottom) return 0;
            bottom = b->line_y[k] + b->px + HH_GLOW_DY;
            if (bottom > r.y1) return 0;
        }
    }
    return seen == (1u << HH_Q_COUNT) - 1;
}

static void run(int w, int h, int which) {
    hh_fields f;
    hh_layout l;
    fixture(&f, which);
    hh_palette_fill(&f, HH_PALETTE_COLOR);
    size_t n = (size_t)w * h;
    pixel *pixels = calloc(n, sizeof *pixels);
    if (!pixels) exit(2);
    printf("%dx%d %s\n", w, h, case_name[which]);
    for (int t = 0; t < RUN_S; t++) {
        f.t = t;
        if (hh_layout_build(&l, &f, w, h) || !valid(&l)) {
            printf("invalid layout at %ds\n", t);
            check("all sections visible, in bounds and disjoint", 0);
            free(pixels);
            return;
        }
        for (int i = 0; i < l.n; i++)
            for (int k = 0; k < l.b[i].line_count; k++)
                light(pixels, w, &l.b[i], k, t + 1, l.glow > 0);
    }
    check("all sections visible, in bounds and disjoint", 1);
    int most = 0, longest = 0;
    for (size_t i = 0; i < n; i++) {
        if (pixels[i].longest > longest) longest = pixels[i].longest;
        if (pixels[i].total > most) most = pixels[i].total;
    }
    free(pixels);
    double share = (double)most / RUN_S;
    printf("  peak share %.2f%%, longest run %ds\n", 100 * share, longest);
    check("peak share within limit", most > 0 && share <= MAX_LIT_SHARE);
    check("continuous run within limit", longest > 0 && longest <= MAX_LIT_RUN_S);
}

static int place(int w, int h, double t, int *x, int *y) {
    hh_fields f;
    hh_layout l;
    fixture(&f, BUSY);
    f.t = t;
    if (hh_layout_build(&l, &f, w, h) || l.n < 1) return 0;
    *x = w;
    *y = h;
    for (int i = 0; i < l.n; i++) {
        if (l.b[i].x < *x) *x = l.b[i].x;
        if (l.b[i].y < *y) *y = l.b[i].y;
    }
    return 1;
}

/* The top left corner of all blocks is the frame's origin. It must rest for
 * each hold, move on both axes at the boundary and cover the travel evenly. */
static void positions(int w, int h, int travel_x, int travel_y) {
    static int xs[HOLDS], ys[HOLDS];
    int still = 1, moves = 1, distinct = 0;
    int x0 = w, y0 = h, x1 = 0, y1 = 0;
    printf("%dx%d positions\n", w, h);
    for (int k = 0; k < HOLDS; k++) {
        if (!place(w, h, k * HH_HOLD_S, &xs[k], &ys[k])) {
            check("every position lays out", 0);
            return;
        }
        for (int d = 1; d < HH_HOLD_S * 10; d++) {
            int x, y;
            still &= place(w, h, k * HH_HOLD_S + d * .1, &x, &y) && x == xs[k] && y == ys[k];
        }
        if (k) moves &= xs[k] != xs[k-1] && ys[k] != ys[k-1];
        int seen = 0;
        for (int j = 0; j < k; j++) seen |= xs[j] == xs[k] && ys[j] == ys[k];
        distinct += !seen;
        if (xs[k] < x0) x0 = xs[k];
        if (xs[k] > x1) x1 = xs[k];
        if (ys[k] < y0) y0 = ys[k];
        if (ys[k] > y1) y1 = ys[k];
    }
    int cells[4][4] = {{0}}, least = HOLDS;
    for (int k = 0; k < HOLDS; k++)
        cells[(xs[k] - x0) * 4 / (x1 - x0 + 1)][(ys[k] - y0) * 4 / (y1 - y0 + 1)]++;
    for (int i = 0; i < 16; i++)
        if (cells[i / 4][i % 4] < least) least = cells[i / 4][i % 4];
    printf("  %d distinct of %d, travel %dx%d, emptiest sixteenth %d\n",
           distinct, HOLDS, x1 - x0, y1 - y0, least);
    check("the frame rests between moves", still);
    check("each move changes both axes", moves);
    check("positions rarely repeat", distinct >= HOLDS * 3 / 4);
    check("the full travel is used", x1 - x0 >= travel_x * 95 / 100 && x1 - x0 <= travel_x &&
                                     y1 - y0 >= travel_y * 95 / 100 && y1 - y0 <= travel_y);
    check("positions spread over the whole area", least >= HOLDS / 32);
}

int main(void) {
    const int sizes[][2] = {{1280,720}, {1366,768}, {1920,1080}, {3840,2160}};
    positions(320, 180, 8, 124);
    positions(1280, 720, 84, 64);
    positions(1366, 768, 90, 78);
    positions(1920, 1080, 104, 98);
    positions(3840, 2160, 208, 196);
    for (int i = 0; i < 4; i++)
        for (int c = QUIET; c <= BUSY; c++) run(sizes[i][0], sizes[i][1], c);
    printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
