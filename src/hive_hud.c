/* SPDX-License-Identifier: Apache-2.0 */
/* Compose the graphical Hive dashboard for SHM, GL and headless captures. */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hive_hud.h"
#include "hive_panel.h"
#include "blackhole_overlay.h"

#ifdef NCZ_GLES3_BUILD
#include <GLES3/gl32.h>
#endif

/* ---- palette ---------------------------------------------------------- */

/* A bright green phosphor (0.35, 1.0, 0.45), the Black Hole HUD's amber, and
 * a plain white. The dim ink of each is HH_DIM_FRAC of the bright one. */
const float HH_PHOSPHOR_BRIGHT[3] = {0.35f, 1.00f, 0.45f};
const float HH_AMBER_BRIGHT[3] = {BHO_COLOR_R, BHO_COLOR_G, BHO_COLOR_B};
const float HH_MONO_BRIGHT[3] = {1.00f, 1.00f, 1.00f};
/* Retain warm amber alerts for the single-hue palettes. */
const float HH_FAIL_INK[3] = {1.00f, 0.63f, 0.20f};

static const char *const HH_PALETTE_NAMES[] = {"color", "phosphor", "amber", "mono"};

int hh_palette_parse(const char *name, int *known) {
    if (known) *known = 0;
    if (!name || !*name) return HH_PALETTE_COLOR;
    for (int i = 0; i <= HH_PALETTE_MONO; i++)
        if (strcmp(name, HH_PALETTE_NAMES[i]) == 0) {
            if (known) *known = 1;
            return i;
        }
    return HH_PALETTE_COLOR;
}

const char *hh_palette_name(int p) {
    if (p < 0 || p > HH_PALETTE_MONO) return "";
    return HH_PALETTE_NAMES[p];
}

void hh_palette_fill(hh_fields *f, int p) {
    if (!f) return;
    if (p < 0 || p > HH_PALETTE_MONO) p = HH_PALETTE_COLOR;
    const float *bright = p == HH_PALETTE_AMBER ? HH_AMBER_BRIGHT
                        : p == HH_PALETTE_MONO ? HH_MONO_BRIGHT
                                               : HH_PHOSPHOR_BRIGHT;
    f->palette_id = p;
    for (int i = 0; i < 3; i++)
        f->palette[HH_INK_NORMAL][i] = bright[i];
    for (int i = 0; i < 3; i++)
        f->palette[HH_INK_DIM][i] = bright[i] * HH_DIM_FRAC;
    for (int i = 0; i < 3; i++)
        f->palette[HH_INK_FAIL][i] = HH_FAIL_INK[i];
    for (int i = 0; i < 3; i++)
        f->palette[HH_INK_CURSOR][i] = bright[i];
    f->palette[HH_INK_NORMAL][3] = 1.0f;
    f->palette[HH_INK_DIM][3] = 1.0f;
    f->palette[HH_INK_FAIL][3] = 1.0f;
    f->palette[HH_INK_CURSOR][3] = 1.0f;
    /* Near black with a faint tint of the bright ink. */
    for (int i = 0; i < 3; i++) f->bg[i] = bright[i] * HH_BG_LUM;
    /* The single-hue palettes draw every section in their own ink. */
    for (int k = HH_INK_HEAD; k < HH_INK_COUNT; k++) {
        for (int i = 0; i < 3; i++) f->palette[k][i] = bright[i];
        f->palette[k][3] = 1.0f;
    }
    if (p == HH_PALETTE_COLOR) {
        static const float inks[HH_INK_COUNT][3] = {
            [HH_INK_NORMAL] = {0.30f, 1.00f, 0.44f}, [HH_INK_DIM] = {0.38f, 0.74f, 0.48f},
            [HH_INK_FAIL]   = {1.00f, 0.30f, 0.28f}, [HH_INK_CURSOR] = {0.35f, 1.00f, 0.45f},
            [HH_INK_HEAD]   = {1.00f, 1.00f, 1.00f}, [HH_INK_LABEL] = {0.28f, 0.93f, 1.00f},
            [HH_INK_RULE]   = {0.30f, 0.50f, 1.00f}, [HH_INK_JOB] = {1.00f, 0.90f, 0.30f},
        };
        for (int k = 0; k < HH_INK_COUNT; k++)
            for (int i = 0; i < 3; i++) f->palette[k][i] = inks[k][i];
        for (int i = 0; i < 3; i++) f->bg[i] = 0;
    }
    f->glow = HH_GLOW_ALPHA;
    f->scanline = HH_SCANLINE_ALPHA;
}

int hh_cursor_blink(double t) {
    if (!(t > 0.0)) t = 0.0; /* also catches NaN */
    double period = HH_CURSOR_ON_S + HH_CURSOR_OFF_S;
    double pos = fmod(t, period);
    if (pos < 0) pos += period;
    return pos < HH_CURSOR_ON_S;
}

float hh_frame_hz(int visible, int low_power) {
    if (!visible) return HH_DATA_HZ; /* off-screen: minimum, the data cadence */
    if (low_power) return HH_LOW_HZ;
    return HH_RENDER_HZ;
}

int hh_frame_due(double t, double last_out, float hz) {
    if (hz <= 0.f) return 1;
    if (last_out < 0.0) return 1;
    double since = t - last_out;
    return since >= 1.0 / (double)hz;
}

/* ---- strings ---------------------------------------------------------- */

void hh_trunc(char *out, size_t n, const char *in, int max_chars) {
    if (!out || n == 0) return;
    out[0] = 0;
    if (!in) return;
    size_t len = strlen(in);
    if (max_chars >= 0 && len > (size_t)max_chars) len = (size_t)max_chars;
    if (len >= n) len = n - 1;
    memcpy(out, in, len);
    out[len] = 0;
}

void hh_elapsed(char *out, size_t n, long seconds) {
    if (!out || n == 0) return;
    if (seconds < 0) seconds = 0;
    long m = seconds / 60, s = seconds % 60;
    snprintf(out, n, "%ld:%02ld", m, s);
}

void hh_age(char *out, size_t n, long s) {
    if (!out || n == 0) return;
    if (s < 0) s = 0;
    if (s < 60) snprintf(out, n, "%lds", s);
    else if (s < 3600) snprintf(out, n, "%ldm", s / 60);
    else if (s < 86400) snprintf(out, n, "%ldh%02ldm", s / 3600, s / 60 % 60);
    else snprintf(out, n, "%ldd%ldh", s / 86400, s / 3600 % 24);
}

/* All positions are relative to a single moving origin. The grid and the
 * four row budgets depend only on the display, including on a short page. */
typedef struct {
    int x, y, cols, scale, pitch, tick, alt, flip, console, compact;
} grid;

static int clamp(int n, int lo, int hi) {
    return n < lo ? lo : n > hi ? hi : n;
}

static hh_block *block(hh_layout *l, const grid *g, int q, int col, int row,
                       int width, int rows) {
    hh_block *b = &l->b[l->n++];
    int adv = g->console ? 1 : HH_ADVANCE * g->scale;
    b->q = q;
    b->x = g->x + col * adv;
    b->y = g->y + row * g->pitch;
    b->w = width * adv;
    b->h = rows * g->pitch;
    b->px = g->console ? 1 : BHO_CELL_H * g->scale;
    b->pitch = g->pitch;
    b->max_chars = width;
    return b;
}

/* Place a field at a fixed character offset. Pad missing cells and mark a
 * shortened value at its right edge. Never shift a later column. */
static int field(hh_block *b, int row, int col, int width, const char *s) {
    if (row < 0 || row >= HH_MAX_LINES || col < 0 || col >= b->max_chars) return 0;
    if (width > b->max_chars - col) width = b->max_chars - col;
    if (width <= 0) return 0;
    while (b->line_count <= row) {
        int k = b->line_count++;
        b->line_y[k] = b->y + k * b->pitch;
        b->line_alpha[k] = 1;
    }
    int len = (int)strlen(s), n = len < width ? len : width;
    char *line = b->lines[row];
    if (col > b->line_chars[row]) memset(line + b->line_chars[row], ' ', col - b->line_chars[row]);
    memcpy(line + col, s, n);
    if (len > width) line[col + n - 1] = '~';
    if (col + n > b->line_chars[row]) b->line_chars[row] = col + n;
    return n;
}

static void line(hh_block *b, int row, const char *s, int ink) {
    field(b, row, 0, b->max_chars, s);
    b->line_ink[row] = ink;
}

/* A field can carry its own ink inside a heading or a row of data. */
static void paint_field(hh_block *b, int row, int col, int width, const char *s, int ink) {
    int n = field(b, row, col, width, s);
    if (n) memset(b->cell_ink[row] + col, ink + 1, n);
}

static void header(hh_layout *l, const grid *g, const hh_fields *f) {
    hh_block *b = block(l, g, HH_Q_BRAND, 0, 0, g->cols, 1);
    int center = (g->cols - 18) / 2;
    line(b, 0, "HIVE", HH_INK_HEAD);
    paint_field(b, 0, 6, 7, g->alt ? "SYSTEM=" : "APPLID=", HH_INK_LABEL);
    paint_field(b, 0, 13, center - 14, f->host, HH_INK_JOB);
    field(b, 0, center, 18, g->alt ? "HIVE MONITOR PANEL" : "HIVE FLEET INQUIRY");
    paint_field(b, 0, g->cols - 19, 19, f->clock, HH_INK_NORMAL);
}

static void summary(hh_layout *l, const grid *g, const hh_fields *f, int y) {
    int alt = g->alt, half = g->cols / 2, step = half / 2;
    hh_block *host = block(l, g, HH_Q_TL, 0, y, half, 2);
    hh_block *fleet = block(l, g, HH_Q_TR, half, y, g->cols - half, 2);
    if (f->stale_age_s < 0) {
        line(host, 0, alt ? "SYSTEM UNAVAILABLE" : "WORKER UNAVAILABLE", HH_INK_JOB);
        line(fleet, 0, alt ? "HIVE UNAVAILABLE" : "FLEET UNAVAILABLE", HH_INK_JOB);
        return;
    }
    const char *labels[] = {alt ? "SERVICE" : "WORKER", alt ? "CAPACITY" : "SLOTS",
                            alt ? "ONLINE" : "HOSTS UP", alt ? "PENDING" : "QUEUED",
                            alt ? "BUILD LOCK" : "BUILD GATE", alt ? "DRAINING" : "DRAIN",
                            alt ? "COMPLETED" : "DONE", alt ? "ASSIGNED" : "CLAIMED"};
    int counts[] = {f->worker_active, f->slots, f->hosts_online, f->queued,
                    f->build_gate, f->drain, f->completed, f->claimed};
    for (int i = 0; i < 8; i++) {
        if (counts[i] < 0) continue;
        hh_block *b = i % 4 < 2 ? host : fleet;
        /* Give the first field the odd cell so even "offline" and
         * "! HOLD" have a separator at 74 columns. */
        int x = i % 2 * (half - step), row = i / 4;
        int width = (i % 2 ? step : half - step) - 1;
        int offset = clamp(step - 7, 11, 18);
        if (i == 4 && offset < 12) offset = 12;
        char label[24], value[24];
        snprintf(label, sizeof label, "%-*s", offset, labels[i]);
        for (int j = (int)strlen(labels[i])+1; j < offset - 3; j += 2) label[j] = '.';
        label[offset - 2] = ':';
        paint_field(b, row, x, offset, label, HH_INK_LABEL);
        int warn = 0;
        if (i == 0) {
            strcpy(value, f->worker_active ? "active" : "offline");
            warn = !f->worker_active;
        } else if (i == 4) {
            strcpy(value, f->build_gate ? "! HOLD" : "OPEN");
            warn = f->build_gate;
        } else {
            snprintf(value, sizeof value, "%d", counts[i]);
            warn = i == 5 && f->drain;
        }
        paint_field(b, row, x + offset, width - offset, value, warn ? HH_INK_JOB : HH_INK_NORMAL);
    }
}

static void status(hh_layout *l, const grid *g, const hh_fields *f, int y) {
    hh_block *b = block(l, g, HH_Q_STATUS, 0, y, g->cols, 3 - g->compact);
    int missing = f->stale_age_s < 0;
    const char *bus = g->alt ? "BUS LINK" : "HIVE BUS";
    char text[180], age[32];
    if (f->status_only) {
        snprintf(text, sizeof text, "HIV0004I  %s", f->bus_status);
        line(b, 0, text, HH_INK_HEAD);
    } else if (missing) {
        snprintf(text, sizeof text, "HIV0003E  %s  ! %s", bus, f->bus_status);
        line(b, 0, text, HH_INK_FAIL);
    } else if (f->stale) {
        hh_elapsed(age, sizeof age, f->stale_age_s);
        snprintf(text, sizeof text, "HIV0002W  %s  ! STALE %-10s  %s", bus, age, f->bus_status);
        line(b, 0, text, HH_INK_JOB);
        b->line_alpha[0] = hh_cursor_blink(f->t) ? 1 : .4f;
    } else {
        hh_age(age, sizeof age, f->stale_age_s);
        snprintf(text, sizeof text, "HIV0001I  %s  live   %s ago", bus, age);
        line(b, 0, text, HH_INK_NORMAL);
    }
    if (!f->shell_input) line(b, 1, "ANY KEY=END", HH_INK_LABEL);
    if (!f->status_only) {
        paint_field(b, 1, 16, 14, "AUTO PAGE=15s", HH_INK_LABEL);
        if (!g->compact && g->cols >= 100)
            paint_field(b, 1, g->cols - 55, 55, "> Local    * Active    + Done    ! Failed    - Canceled", HH_INK_LABEL);
    }
    const char *state = f->status_only ? "PAUSED" : missing ? "WAIT" : f->stale ? "CHECK" : "READY";
    if (g->compact) {
        paint_field(b, 1, 33, 7, state, HH_INK_HEAD);
        paint_field(b, 1, 41, g->cols - 41, f->host, HH_INK_JOB);
        return;
    }
    line(b, 2, state, HH_INK_HEAD);
    paint_field(b, 2, 8, 48, f->host, HH_INK_JOB);
    paint_field(b, 2, g->cols - 12, 12, "READ ONLY", HH_INK_LABEL);
    if (hh_cursor_blink(f->t)) paint_field(b, 2, g->cols - 1, 1, "_", HH_INK_CURSOR);
}

static int page(hh_block *b, const grid *g, int count, int slots) {
    if (count <= slots) return 0;
    int pages = (count + slots - 1) / slots, current = g->tick % pages;
    char text[32];
    snprintf(text, sizeof text, "%s %d/%d", g->alt ? "View" : "Page", current + 1, pages);
    int right = b->max_chars;
    if (right >= 46) {
        paint_field(b, 0, right - 21, 11, text, HH_INK_LABEL);
        snprintf(text, sizeof text, "MORE: %c %c", current ? '-' : ' ', current + 1 < pages ? '+' : ' ');
        paint_field(b, 0, right - 9, 9, text, HH_INK_LABEL);
    } else {
        paint_field(b, 0, right - 12, 12, text, HH_INK_LABEL);
    }
    return current * slots;
}

static int outcome_failed(const hh_job *j) {
    return strcmp(j->status, "done") && strcmp(j->status, "canceled");
}

/* The console leaves one blank line between groups of four. */
static int slot(const grid *g, int i) { return i + (g->console ? i / 4 : 0); }

static void table_row(hh_block *b, const grid *g, int row, const char *const cells[7], int ink) {
    int gap = g->console ? (b->max_chars >= 100 ? 3 : 1) : (b->max_chars >= 110 ? 2 : 1);
    int extra = b->max_chars - 74 - 6 * (gap - 1);
    int host = extra / (g->console ? 6 : 8);
    int widths[] = {12, 8, 10 + host, 9 + extra / 4,
                    10 + extra - host - 2 * (extra / 4), 9 + extra / 4, 10};
    int x = 0;
    for (int c = 0; c < 7; c++) {
        field(b, row, x, widths[c], cells[c]);
        if (row == 1 && !g->compact)
            field(b, 2, x, widths[c], "--------");
        x += widths[c] + gap;
    }
    b->line_ink[row] = ink;
    if (row == 1) {
        if (g->compact) paint_field(b, 1, 7, 5, "-----", HH_INK_RULE);
        else b->line_ink[2] = HH_INK_RULE;
    }
}

static void table(hh_layout *l, const grid *g, const hh_fields *f, int done, int y, int slots) {
    hh_block *b = block(l, g, done ? HH_Q_DONE : HH_Q_JOBS, 0, y, g->cols, 4 - g->compact + slot(g, slots-1));
    int mine = clamp(f->njobs, 0, HH_JOB_LINES);
    int n = done ? clamp(f->ndone, 0, HH_DONE_ROWS) : mine + clamp(f->nothers, 0, HH_JOB_LINES);
    int alt = g->alt;
    char text[96];
    line(b, 0, done ? (alt ? "03 LATEST RESULTS" : "03 RECENTLY FINISHED")
                    : (alt ? "01 IN PROGRESS" : "01 WORKING NOW"), HH_INK_HEAD);
    if (f->stale_age_s >= 0) {
        int local = f->jobs_total > mine ? f->jobs_total : mine;
        int total = f->claimed > n ? f->claimed : n;
        if (local > total) total = local;
        int bad = 0;
        if (done) for (int i = 0; i < n; i++) bad += outcome_failed(&f->done[i]);
        int x = g->cols < 90 ? 22 : 26;
        paint_field(b, 0, x, 7, done ? (alt ? "Results" : "Recent") : (alt ? "Tasks" : "Jobs"), HH_INK_LABEL);
        snprintf(text, sizeof text, "%d", done ? n : total);
        paint_field(b, 0, x + 8, 4, text, HH_INK_NORMAL);
        x = g->cols < 90 ? 35 : 43;
        paint_field(b, 0, x, 12, done ? (alt ? "Failures" : "Failed") : (alt ? "Local" : "On this host"), HH_INK_LABEL);
        snprintf(text, sizeof text, "%d", done ? bad : local);
        paint_field(b, 0, x + 13, 4, text, done ? (bad ? HH_INK_FAIL : HH_INK_NORMAL) : HH_INK_JOB);
        if (!done && total > n) {
            snprintf(text, sizeof text, "+%d", total - n);
            paint_field(b, 0, g->cols < 90 ? 15 : 62, 6, text, HH_INK_JOB);
        }
    }
    int first = page(b, g, n, slots);
    const char *labels[] = {alt ? "Status" : "State", alt ? "Task ID" : "Job ID",
                            alt ? "Node" : "Host", alt ? "Project" : "Repo",
                            alt ? "Git ref" : "Branch", alt ? "Engine" : "Model",
                            done ? (alt ? "Finished" : "Ended") : (alt ? "Runtime" : "Elapsed")};
    table_row(b, g, 1, labels, HH_INK_LABEL);
    for (int i = first; i < n && i < first + slots; i++) {
        int row = 3 - g->compact + slot(g, i-first);
        const hh_job *j = done ? &f->done[i] : i < mine ? &f->jobs[i] : &f->others[i - mine];
        int fail = done && outcome_failed(j), canceled = done && !strcmp(j->status, "canceled");
        const char *status = fail ? "! FAILED" : canceled ? "- canceled" : done ? "+ done"
                           : !strcmp(j->status, "claimed") ? "* claimed" : "* running";
        char state[20], time[40] = "";
        snprintf(state, sizeof state, "%c %s", j->local ? '>' : ' ', status);
        long seconds = done ? j->ended_ago_s : j->elapsed_s;
        if (seconds >= 0) {
            if (!done && seconds < 3600) hh_elapsed(time, sizeof time, seconds);
            else hh_age(time, sizeof time, seconds);
            if (done) strcat(time, " ago");
        }
        const char *values[] = {state, j->id_from_repo ? "" : j->short_id, j->host,
                                j->repo, j->branch, j->model, time};
        if (g->console) {
            const char *model = strrchr(j->model, '/');
            if (model && model[1]) values[5] = model + 1;
        }
        int ink = fail ? HH_INK_FAIL : j->local ? HH_INK_JOB : canceled ? HH_INK_DIM : HH_INK_NORMAL;
        table_row(b, g, row, values, ink);
        if (!j->local && !fail) b->line_alpha[row] = .8f;
    }
    if (!n && f->stale_age_s >= 0)
        line(b, 3 - g->compact, done ? "nothing finished yet" : f->claimed ? "job details unavailable"
                                                           : "no jobs running", HH_INK_DIM);
}

static const char *seat_name(const char *key) {
    static const char *const names[][2] = {
        {"freebuff", "Freebuff"}, {"codex", "Codex"}, {"agy", "Antigravity"},
        {"grok", "Grok"}, {"muse-code", "Muse Code"}, {"hanzo", "Hanzo"},
    };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (!strcmp(key, names[i][0])) return names[i][1];
    return key;
}

/* Seats share a row, so every field carries its own ink. A wide cell has
 * all five columns. A narrow one keeps the marker, the name and the job,
 * or the state when there is no job. A null seat draws the column labels. */
static void seat_cell(hh_block *b, int row, int x, int width, const hh_seat *s, int alt) {
    static const int inks[] = {HH_INK_NORMAL, HH_INK_JOB, HH_INK_DIM, HH_INK_FAIL};
    const char *cells[] = {alt ? "  Status" : "  State", alt ? "Account" : "Seat",
                           alt ? "Node" : "Host", alt ? "Task ID" : "Job ID",
                           alt ? "Engine" : "Model"};
    const char *brief = alt ? "Activity" : "Job or state";
    char state[24];
    int ink = HH_INK_LABEL;
    if (s) {
        ink = inks[clamp(s->state, 0, 3)];
        if (s->state == HH_SEAT_IN_USE && s->jobs > 1)
            snprintf(state, sizeof state, "* %d in use", s->jobs);
        else if (s->state == HH_SEAT_HELD)
            snprintf(state, sizeof state, "- %s", s->note[0] ? s->note : "held");
        else
            snprintf(state, sizeof state, "%s", s->state == HH_SEAT_IN_USE ? "* in use"
                        : s->state == HH_SEAT_OFFLINE ? "! OFFLINE" : "  idle");
        cells[0] = state;
        cells[1] = seat_name(s->key);
        cells[2] = s->host;
        cells[3] = s->job;
        cells[4] = s->model;
        brief = s->job[0] ? s->job : state + 2;
    }
    if (width < 50) {
        char mark[2] = {cells[0][0], 0};
        paint_field(b, row, x, 1, mark, ink);
        paint_field(b, row, x + 2, 11, cells[1], ink);
        paint_field(b, row, x + 14, width - 14, brief, ink);
        return;
    }
    int rest = width - 33, host = rest / 3 > 8 ? rest / 3 : 8;
    int widths[] = {10, 11, host, 8, rest - host};
    for (int c = 0; c < 5; c++) {
        paint_field(b, row, x, widths[c], cells[c], ink);
        x += widths[c] + 1;
    }
}

/* Every listed seat keeps its cell, whatever it is doing. */
static void seat_list(hh_layout *l, const grid *g, const hh_fields *f, int y, int slots) {
    int head = g->compact ? 1 : 2, alt = g->alt;
    hh_block *b = block(l, g, HH_Q_SEATS, 0, y, g->cols, head + slots);
    int n = clamp(f->nseats, 0, HH_SEATS);
    int across = g->cols >= 108 ? 2 : 3, width = (g->cols - 2 * (across - 1)) / across;
    line(b, 0, alt ? "02 SUBSCRIPTIONS" : "02 SEATS", HH_INK_HEAD);
    if (f->stale_age_s < 0) return;
    int used = 0;
    for (int i = 0; i < n; i++) used += f->seats[i].state == HH_SEAT_IN_USE;
    char text[16];
    int x = g->cols < 90 ? 22 : 26;
    paint_field(b, 0, x, 7, alt ? "Listed" : "Seats", HH_INK_LABEL);
    snprintf(text, sizeof text, "%d", n);
    paint_field(b, 0, x + 8, 4, text, HH_INK_NORMAL);
    x = g->cols < 90 ? 35 : 43;
    paint_field(b, 0, x, 12, alt ? "Busy" : "In use", HH_INK_LABEL);
    snprintf(text, sizeof text, "%d", used);
    paint_field(b, 0, x + 13, 4, text, used ? HH_INK_JOB : HH_INK_NORMAL);
    int first = page(b, g, n, across * slots);
    if (!g->compact)
        for (int c = 0; c < across; c++) seat_cell(b, 1, c * (width + 2), width, NULL, alt);
    for (int i = first; i < n && i < first + across * slots; i++)
        seat_cell(b, head + (i - first) / across, (i - first) % across * (width + 2),
                  width, &f->seats[i], alt);
    if (!n) line(b, head, "no seats reported", HH_INK_DIM);
}

static void panel(hh_layout *l, const grid *g, const hh_fields *f, int machine, int y, int slots, int pitch) {
    int width = (g->cols - 2) / 2, x = (machine ^ g->flip) ? g->cols - width : 0;
    hh_block *b = block(l, g, machine ? HH_Q_MACHINE : HH_Q_WORK, x, y, width,
                        1 + pitch * (slot(g, slots-1) + 1));
    const char (*lines)[HH_PANEL_CHARS] = machine ? f->mach : f->work;
    const unsigned char *inks = machine ? f->mach_ink : f->work_ink;
    int n = clamp(machine ? f->nmach : f->nwork, 0, HH_PANEL_LINES);
    line(b, 0, machine ? (g->alt ? "05 HOST HARDWARE" : "05 THIS MACHINE")
                       : (g->alt ? "04 LOCAL WORKER" : "04 HIVE WORKER"), HH_INK_HEAD);
    if (f->stale_age_s >= 0) {
        int readings = 0;
        for (int i = 0; i < n; i++) readings += lines[i][0] != 0;
        char count[16];
        snprintf(count, sizeof count, g->alt ? "(%d)" : "[%d]", readings);
        paint_field(b, 0, 18, 4, count, HH_INK_LABEL);
    }
    int first = page(b, g, n, slots);
    for (int i = first; i < n && i < first + slots; i++) {
        if (!lines[i][0]) continue;
        int row = 1 + pitch * slot(g, i-first);
        char text[HH_PANEL_CHARS + 20];
        int label = panel_text(text, lines[i], g->alt, inks[i] == HH_INK_FAIL, width);
        if (pitch == 2 && (int)strlen(text) > width) {
            line(b, row+1, text+width, inks[i]);
            text[width] = 0;
        }
        line(b, row, text, inks[i]);
        if (label && inks[i] != HH_INK_FAIL)
            memset(b->cell_ink[row] + 2, HH_INK_LABEL + 1, label);
    }
}

/* Keep the transaction and operator lines at the edges. Reverse the body
 * sections and exchange the two panels as a single arrangement. A frame
 * too short for the seat list passes zero seat rows and omits it. */
static int compose_blocks(hh_layout *l, const grid *g, const hh_fields *f, int running,
                          int seats, int done, int panels, int pitch, int padding) {
    int jobs_h = 4 - g->compact + slot(g, running-1);
    /* The seat list has no rule under its labels. Count the gap below it. */
    int seats_h = seats ? 3 - g->compact + seats : 0;
    int done_h = 4 - g->compact + slot(g, done-1);
    int panels_h = 1 + pitch * (slot(g, panels-1) + 1);
    int start = 1 + padding;
    int end = start + 2 + jobs_h + seats_h + done_h + panels_h + 3;
    header(l, g, f);
    if (f->status_only) {
        status(l, g, f, 2);
        return 5;
    }
    int panels_y = g->flip ? start : end - panels_h;
    summary(l, g, f, g->flip ? end - 2 : start);
    table(l, g, f, 0, g->flip ? end - 3 - jobs_h : start + 3, running);
    if (seats)
        seat_list(l, g, f, g->flip ? start + panels_h + done_h + 2 : start + jobs_h + 4, seats);
    table(l, g, f, 1, g->flip ? start + panels_h + 1 : start + jobs_h + seats_h + 4, done);
    panel(l, g, f, 0, panels_y, panels, pitch);
    panel(l, g, f, 1, panels_y, panels, pitch);
    status(l, g, f, end + padding);
    return end + padding + 3 - g->compact;
}

/* Fraction of the travel added at each move, one per axis. These powers of
 * the plastic number visit the whole area evenly without repeating, and
 * each move crosses at least a quarter of either axis. */
#define STEP_X 0.7548776662466927
#define STEP_Y 0.5698402909980532

/* The frame rests for HH_HOLD_S, then jumps. Moving a pixel at a time makes
 * small text shimmer. Every glyph shares this origin and moves together. */
static int resting_place(double t, int room, int border, double step) {
    int span = room - 2 * border;
    double at = fmod(.5 + floor(t / HH_HOLD_S) * step, 1);
    return border + (int)round(span * at);
}

/* A thumbnail may be too narrow or short to hold even one job per
 * table. Keep the moving host and bus status legible while resizing. */
static void preview(hh_layout *l, const hh_fields *f, double t) {
    int cols = clamp(l->w / HH_ADVANCE - 2, 1, HH_MAX_CHARS);
    grid g = {.scale = 1, .pitch = 16,
              .x = resting_place(t, l->w - cols * HH_ADVANCE, 4, STEP_X),
              .y = resting_place(t, l->h - 48, 4, STEP_Y)};
    hh_block *b = block(l, &g, HH_Q_TL, 0, 0, cols, 3);
    line(b, 0, (int)(t / 75) % 2 ? "FLEET" : "HIVE", HH_INK_HEAD);
    line(b, 1, f->host, HH_INK_NORMAL);
    if (f->stale_age_s < 0 || f->status_only) line(b, 2, f->bus_status, HH_INK_NORMAL);
    else if (f->stale) line(b, 2, "! STALE", HH_INK_FAIL);
    else if (f->worker_active >= 0)
        line(b, 2, f->worker_active ? "Worker active" : "Worker offline", HH_INK_NORMAL);
}

static void move_blocks(hh_layout *l, int x, int y) {
    for (int i = 0; i < l->n; i++) {
        hh_block *b = &l->b[i];
        b->x += x;
        b->y += y;
        for (int k = 0; k < b->line_count; k++) b->line_y[k] += y;
    }
}

static void dashboard(hh_layout *l, const hh_fields *f, double t) {
    int w = l->w, h = l->h;
    int scale = clamp(w / 896, 1, h >= 500 ? h / 500 : 1);
    int adv = HH_ADVANCE * scale;
    int cols = clamp(w / adv - (scale == 1 ? 12 : 8), 74, HH_MAX_CHARS);
    /* Preserve the original page budgets. Tighter leading makes room for
     * the two underlines and the three operator lines. */
    int leading = scale == 1 && h >= 640;
    int budget = h / ((leading ? 20 : 16) * scale) - 14;
    /* The seat list takes its rows from the three lists below. */
    int seats = budget >= 13 ? 3 : budget >= 9 ? 1 : 0;
    if (seats) budget -= seats + 3;
    int running = clamp((budget + 2) / 3, 1, HH_MAX_LINES - 3);
    int done = clamp((budget + 1) / 4, 1, HH_DONE_ROWS);
    int panels = clamp(budget - running - done, 1, HH_PANEL_LINES);
    grid g = {
        .cols = cols, .scale = scale, .pitch = (leading ? 17 : 13) * scale,
        .tick = (int)(t / HH_HOLD_S), .alt = (int)(t / 75) % 2, .flip = (int)(t / 300) % 2
    };
    int height = compose_blocks(l, &g, f, running, seats, done, panels, 1, scale > 1);
    move_blocks(l, resting_place(t, w - cols * adv, 6 * scale, STEP_X),
                resting_place(t, h - height * g.pitch, 5 * scale, STEP_Y));
}

static int bounce(int step, int span) {
    if (span <= 0) return 0;
    int phase = (step + span/2) % (2*span);
    return phase > span ? 2*span - phase : phase;
}

int hh_console_layout(hh_layout *l, const hh_fields *f, int cols, int rows) {
    memset(l, 0, sizeof *l);
    int step = (int)(f->t / 30);
    int width = cols >= 170 ? clamp(cols - 24, 146, HH_MAX_CHARS) :
                cols >= 150 ? 146 : cols >= 80 ? cols - 6 : 74;
    grid g = {.console = 1, .pitch = 1, .cols = width, .tick = (int)(f->t / 15),
              .alt = (int)(f->t / 75) % 2, .flip = step / 10 % 2};
    int pitch = width >= 144 ? 1 : 2;
    int large = rows >= 84, medium = rows >= 44;
    int running = large ? 16 : medium ? 6 : 2;
    int done = large ? 11 : medium ? 4 : 1;
    int panels = large ? 16 / pitch : medium ? (pitch == 1 ? 7 : 3) : 1;
    g.compact = !medium;
    int height = compose_blocks(l, &g, f, running, medium ? 3 : 1, done, panels, pitch, medium);
    int border = cols > width + 1;
    move_blocks(l, border + bounce(step, cols - width - 2*border), bounce(step, rows - height));
    return g.flip;
}

int hh_layout_build(hh_layout *l, const hh_fields *f, int w, int h) {
    if (!l) return -1;
    memset(l, 0, sizeof *l);
    if (!f || w < 64 || h < 64) return -1;
    l->w = w;
    l->h = h;
    double t = isfinite(f->t) && f->t > 0 ? f->t : 0;
    if (w < 640 || h < 270) preview(l, f, t);
    else dashboard(l, f, t);

    if (f->stale)
        for (int i = 0; i < l->n; i++) {
            hh_block *b = &l->b[i];
            if (b->q == HH_Q_STATUS || b->q == HH_Q_BRAND) continue;
            for (int k = 0; k < b->line_count; k++)
                if (hh_line_ink(b, k) != HH_INK_HEAD) b->line_alpha[k] *= .55f;
        }

    /* A caller that filled f->palette gets those inks verbatim; an all-zero
     * palette is filled with the default, so the screen is never unreadable. */
    int zero = 1;
    for (int k = 0; k < HH_INK_COUNT && zero; k++)
        if (f->palette[k][0] != 0.f || f->palette[k][1] != 0.f || f->palette[k][2] != 0.f) zero = 0;
    hh_fields tmp;
    if (zero) {
        hh_palette_fill(&tmp, f->palette_id);
        f = &tmp;
    }
    memcpy(l->ink, f->palette, sizeof l->ink);
    memcpy(l->bg, f->bg, sizeof l->bg);
    l->glow = f->glow;
    l->scanline = f->scanline;
    return 0;
}

int hh_line_ink(const hh_block *b, int line) {
    int ink = (int)b->line_ink[line];
    return ink >= 0 && ink < HH_INK_COUNT ? ink : HH_INK_NORMAL;
}

int hh_cell_ink(const hh_block *b, int line, int col) {
    int ink = b->cell_ink[line][col];
    if (!ink) return hh_line_ink(b, line);
    ink--;
    return ink >= 0 && ink < HH_INK_COUNT ? ink : HH_INK_NORMAL;
}

/* ---- GL ---------------------------------------------------------------- */

#ifdef NCZ_GLES3_BUILD

#define HH_ATLAS_COLS 16
#define HH_ATLAS_PAD 1
#define HH_ATLAS_W (HH_ATLAS_COLS * (BHO_GLYPH_W + HH_ATLAS_PAD))
#define HH_ATLAS_H (((BHO_NGLYPHS + HH_ATLAS_COLS - 1) / HH_ATLAS_COLS) * (BHO_GLYPH_H + HH_ATLAS_PAD))

static const char *HH_VS =
    "#version 300 es\n"
    "layout(location=0) in vec2 corner;\n"
    "layout(location=1) in vec2 cell;\n"
    "layout(location=2) in float glyph;\n"
    "layout(location=3) in float opacity;\n"
    "uniform vec2 size;\n"
    "uniform vec2 cell_size;\n"
    "uniform float glyph_scale;\n"
    "uniform vec4 cell_pitch;\n"
    "out vec2 uv;\n"
    "out float line_opacity;\n"
    "void main(){\n"
    "  line_opacity = opacity;\n"
    "  vec2 px = cell + corner * cell_size * glyph_scale;\n"
    "  gl_Position = vec4(px.x / size.x * 2.0 - 1.0, 1.0 - px.y / size.y * 2.0, 0.0, 1.0);\n"
    "  float col = mod(glyph, cell_pitch.y);\n"
    "  float row = floor(glyph / cell_pitch.y);\n"
    "  vec2 origin = vec2(col * cell_pitch.x, row * cell_pitch.z);\n"
    "  uv = (origin + corner * cell_size) /\n"
    "       vec2(cell_pitch.x * cell_pitch.y, cell_pitch.z * ceil(cell_pitch.w / cell_pitch.y));\n"
    "}\n";
static const char *HH_FS =
    "#version 300 es\n"
    "precision highp float;\n"
    "in vec2 uv;\n"
    "in float line_opacity;\n"
    "uniform sampler2D atlas;\n"
    "uniform vec4 color;\n"
    "out vec4 o;\n"
    "void main(){\n"
    "  float a = texture(atlas, uv).r * line_opacity;\n"
    "  o = vec4(color.rgb * a * color.a, a * color.a);\n"
    "}\n";

static const char *HH_SCAN_VS =
    "#version 300 es\n"
    "layout(location=0) in vec2 corner;\n"
    "void main(){\n"
    "  gl_Position = vec4(corner, 0.0, 1.0);\n"
    "}\n";
static const char *HH_SCAN_FS =
    "#version 300 es\n"
    "precision highp float;\n"
    "uniform float alpha;\n"
    "out vec4 o;\n"
    "void main(){\n"
    "  /* the fragment's window row: every second pixel row is darkened */\n"
    "  int row = int(gl_FragCoord.y);\n"
    "  float dark = (row % 2 == 0) ? alpha : 0.0;\n"
    "  o = vec4(0.0, 0.0, 0.0, dark);\n"
    "}\n";

static GLuint hh_tex, hh_prog, hh_vbo, hh_instances, hh_vao;
static GLuint hh_scan_prog, hh_scan_vao, hh_scan_vbo;
static GLint hh_u_size, hh_u_xf, hh_u_tex, hh_u_color, hh_u_scale, hh_u_cell;
static GLint hh_u_scan_alpha;
static int hh_state;


static GLuint hh_shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    if (!s) return 0;
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static int hh_init(void) {
    /* Called once per frame from hh_draw_ex: the GL objects are created on
     * the first call and reused after that. A failed init is latched (the
     * state stays -1) so a broken GL context is not retried every frame. */
    if (hh_state != 0) return hh_state > 0;
    hh_state = -1;
    static const float quad[16] = {0, 0, 1, 0, 0, 1, 0, 1, 1, 0, 1, 1};
    GLuint vs = hh_shader(GL_VERTEX_SHADER, HH_VS), fs = hh_shader(GL_FRAGMENT_SHADER, HH_FS);
    if (!vs || !fs) goto done;
    hh_prog = glCreateProgram();
    if (!hh_prog) goto done;
    glAttachShader(hh_prog, vs);
    glAttachShader(hh_prog, fs);
    glLinkProgram(hh_prog);
    {
        GLint ok = 0;
        glGetProgramiv(hh_prog, GL_LINK_STATUS, &ok);
        if (!ok) goto done;
    }
    hh_u_cell = glGetUniformLocation(hh_prog, "cell_size");
    hh_u_size = glGetUniformLocation(hh_prog, "size");
    hh_u_scale = glGetUniformLocation(hh_prog, "glyph_scale");
    hh_u_xf = glGetUniformLocation(hh_prog, "cell_pitch");
    hh_u_tex = glGetUniformLocation(hh_prog, "atlas");
    hh_u_color = glGetUniformLocation(hh_prog, "color");
    if (hh_u_cell < 0 || hh_u_size < 0 || hh_u_scale < 0 ||
        hh_u_xf < 0 || hh_u_tex < 0 || hh_u_color < 0) {
        goto done;
    }

    unsigned char *tex = calloc((size_t)HH_ATLAS_W * HH_ATLAS_H, 1);
    if (!tex) goto done;
    for (int g = 0; g < BHO_NGLYPHS; g++) {
        int cx = (g % HH_ATLAS_COLS) * (BHO_GLYPH_W + HH_ATLAS_PAD);
        int cy = (g / HH_ATLAS_COLS) * (BHO_GLYPH_H + HH_ATLAS_PAD);
        for (int row = 0; row < BHO_GLYPH_H; row++)
            for (int col = 0; col < BHO_GLYPH_W; col++)
                if (bho_font_texel(BHO_FONT_HUD, g, col, row))
                    tex[(size_t)(cy + row) * HH_ATLAS_W + (cx + col)] = 255;
    }
    glGenTextures(1, &hh_tex);
    glBindTexture(GL_TEXTURE_2D, hh_tex);
    GLint unpack;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpack);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, HH_ATLAS_W, HH_ATLAS_H, 0, GL_RED,
                 GL_UNSIGNED_BYTE, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, unpack);
    free(tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glGenVertexArrays(1, &hh_vao);
    glBindVertexArray(hh_vao);
    glGenBuffers(1, &hh_instances);
    glGenBuffers(1, &hh_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, hh_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof quad, quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, (const void *)0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);

    /* The scanline pass: one full-screen triangle pair over the frame, the
     * fragment shader darkening every second pixel row at the alpha. */
    {
        GLuint sv = hh_shader(GL_VERTEX_SHADER, HH_SCAN_VS);
        GLuint sf = hh_shader(GL_FRAGMENT_SHADER, HH_SCAN_FS);
        if (sv && sf) {
            hh_scan_prog = glCreateProgram();
            glAttachShader(hh_scan_prog, sv);
            glAttachShader(hh_scan_prog, sf);
            glLinkProgram(hh_scan_prog);
            GLint ok = 0;
            glGetProgramiv(hh_scan_prog, GL_LINK_STATUS, &ok);
            if (ok) {
                hh_u_scan_alpha = glGetUniformLocation(hh_scan_prog, "alpha");
                static const float fq[12] = {-1, -1, 1, -1, -1, 1, -1, 1, 1, -1, 1, 1};
                glGenVertexArrays(1, &hh_scan_vao);
                glBindVertexArray(hh_scan_vao);
                glGenBuffers(1, &hh_scan_vbo);
                glBindBuffer(GL_ARRAY_BUFFER, hh_scan_vbo);
                glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof fq, fq, GL_STATIC_DRAW);
                glEnableVertexAttribArray(0);
                glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, (const void *)0);
                glBindVertexArray(0);
            } else {
                glDeleteProgram(hh_scan_prog);
                hh_scan_prog = 0;
            }
        }
        if (sv) glDeleteShader(sv);
        if (sf) glDeleteShader(sf);
    }
    hh_state = 1;
done:
    if (vs) glDeleteShader(vs);
    if (fs) glDeleteShader(fs);
    return hh_state > 0;
}

#endif /* NCZ_GLES3_BUILD */

void hh_release(void) {
#ifdef NCZ_GLES3_BUILD
    if (hh_vbo) glDeleteBuffers(1, &hh_vbo);
    if (hh_instances) glDeleteBuffers(1, &hh_instances);
    if (hh_vao) glDeleteVertexArrays(1, &hh_vao);
    if (hh_prog) glDeleteProgram(hh_prog);
    if (hh_tex) glDeleteTextures(1, &hh_tex);
    if (hh_scan_vbo) glDeleteBuffers(1, &hh_scan_vbo);
    if (hh_scan_vao) glDeleteVertexArrays(1, &hh_scan_vao);
    if (hh_scan_prog) glDeleteProgram(hh_scan_prog);
    hh_tex = 0;
    hh_instances = hh_vbo = hh_vao = hh_prog = 0;
    hh_scan_vbo = hh_scan_vao = hh_scan_prog = 0;
    hh_state = 0;
#endif
}

#ifdef NCZ_GLES3_BUILD
typedef struct { float cell[2]; float glyph; float opacity; } hh_inst;

/* Build the glyph-quad instance list for one ink into inst[], returning the
 * count. The CPU capture and the shm renderer draw the same lines. */
static size_t hh_collect(const hh_layout *l, int ink, int scale, hh_inst *inst,
                         size_t cap, int gh) {
    size_t n = 0;
    int adv = HH_ADVANCE * scale;
    for (int i = 0; i < l->n; i++) {
        const hh_block *b = &l->b[i];
        int bs = gh > 0 ? b->px / gh : 1;
        if (bs < 1) bs = 1;
        if (bs != scale) continue; /* draw the frame one glyph scale at a time */
        for (int line = 0; line < b->line_count; line++) {
            if (b->line_alpha[line] <= 0.f) continue;
            const char *t = b->lines[line];
            float y = b->line_y[line];
            for (int k = 0; k < b->line_chars[line]; k++) {
                if (t[k] <= ' ' || t[k] > '~') continue;
                if (hh_cell_ink(b, line, k) != ink) continue;
                float x = b->x + (float)(k * adv);
                if (n >= cap) return n;
                hh_inst *d = &inst[n++];
                d->cell[0] = x;
                d->cell[1] = y;
                d->glyph = (float)(t[k] - ' ');
                d->opacity = b->line_alpha[line];
            }
        }
    }
    return n;
}

#endif

void hh_draw_ex(const hh_layout *l, int w, int h, const hh_fields *f) {
    (void)f;
#ifdef NCZ_GLES3_BUILD
    if (!l || l->n == 0 || w <= 0 || h <= 0) return;
    if (!hh_init()) return;
    int gw = BHO_GLYPH_W, gh = BHO_GLYPH_H;
    size_t cap = (size_t)HH_Q_COUNT * (size_t)HH_MAX_LINES * (size_t)HH_MAX_CHARS;
    if (cap > ((size_t)-1) / sizeof(hh_inst)) return;
    hh_inst *inst = malloc(cap * sizeof *inst);
    if (!inst) return;

    GLint prev_prog = 0, prev_vbo = 0, prev_vao = 0, prev_unit = GL_TEXTURE0, prev_tex = 0;
    GLboolean blend_on = glIsEnabled(GL_BLEND), depth_on = glIsEnabled(GL_DEPTH_TEST),
              scissor_on = glIsEnabled(GL_SCISSOR_TEST);
    GLint prev_src = GL_SRC_ALPHA, prev_dst = GL_ONE_MINUS_SRC_ALPHA;
    GLint prev_eq = GL_FUNC_ADD;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_unit);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    glGetIntegerv(GL_BLEND_SRC_RGB, &prev_src);
    glGetIntegerv(GL_BLEND_DST_RGB, &prev_dst);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &prev_eq);

    glUseProgram(hh_prog);
    glBindVertexArray(hh_vao);
    glBindBuffer(GL_ARRAY_BUFFER, hh_instances);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, hh_tex);
    glUniform1i(hh_u_tex, 0);
    glUniform2f(hh_u_size, (float)w, (float)h);
    glUniform2f(hh_u_cell, (float)gw, (float)gh);
    glUniform4f(hh_u_xf, (float)(gw + HH_ATLAS_PAD),
                (float)HH_ATLAS_COLS, (float)(gh + HH_ATLAS_PAD), (float)BHO_NGLYPHS);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBlendEquation(GL_FUNC_ADD);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(hh_inst), (const void *)0);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(hh_inst),
                          (const void *)(2 * sizeof(float)));
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(hh_inst),
                          (const void *)offsetof(hh_inst, opacity));
    glVertexAttribDivisor(3, 1);
    glVertexAttribDivisor(1, 1);
    glVertexAttribDivisor(2, 1);

    /* One glyph scale at a time, and one
     * ink at a time (the ink is the uniform), each with a glow pass: the
     * same glyphs one pixel right and down at low alpha. */
    for (int i = 0; i < l->n; i++) {
        int scale = gh > 0 ? l->b[i].px / gh : 1;
        if (scale < 1) scale = 1;
        int done_scale = 0;
        for (int j = 0; j < i; j++) {
            int s2 = gh > 0 ? l->b[j].px / gh : 1;
            if (s2 < 1) s2 = 1;
            if (s2 == scale) done_scale = 1;
        }
        if (done_scale) continue;
        glUniform1f(hh_u_scale, (float)scale);
        for (int ink = 0; ink < HH_INK_COUNT; ink++) {
            size_t n = hh_collect(l, ink, scale, inst, cap, gh);
            if (!n) continue;
            glUniform4f(hh_u_color, l->ink[ink][0], l->ink[ink][1],
                        l->ink[ink][2], 1.0f);
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(n * sizeof *inst), inst,
                         GL_STREAM_DRAW);
            glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei)n);
            if (l->glow > 0.f) {
                glUniform4f(hh_u_color, l->ink[ink][0], l->ink[ink][1],
                            l->ink[ink][2], l->glow);
                for (size_t k = 0; k < n; k++) {
                    inst[k].cell[0] += (float)HH_GLOW_DX;
                    inst[k].cell[1] += (float)HH_GLOW_DY;
                }
                glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(n * sizeof *inst), inst,
                             GL_STREAM_DRAW);
                glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei)n);
            }
        }
    }
    /* Faint scanlines every two pixel rows: a full-screen pass with the
     * fragment shader darkening the even rows at the palette's strength. */
    if (l->scanline > 0.f && hh_scan_prog) {
        GLboolean sc_on = glIsEnabled(GL_SCISSOR_TEST);
        if (sc_on) glDisable(GL_SCISSOR_TEST);
        glUseProgram(hh_scan_prog);
        glBindVertexArray(hh_scan_vao);
        glUniform1f(hh_u_scan_alpha, l->scanline);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBindVertexArray(hh_vao);
        glUseProgram(hh_prog);
        if (sc_on) glEnable(GL_SCISSOR_TEST);
    }
    free(inst);

    glVertexAttribDivisor(1, 0);
    glVertexAttribDivisor(2, 0);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
    glVertexAttribDivisor(3, 0);
    glDisableVertexAttribArray(3);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    glActiveTexture((GLenum)prev_unit);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_vbo);
    glBindVertexArray((GLuint)prev_vao);
    glUseProgram((GLuint)prev_prog);
    glBlendEquation((GLenum)prev_eq);
    glBlendFunc((GLenum)prev_src, (GLenum)prev_dst);
    if (!blend_on) glDisable(GL_BLEND);
    if (depth_on) glEnable(GL_DEPTH_TEST);
    if (scissor_on) glEnable(GL_SCISSOR_TEST);
#else
    (void)l;
    (void)w;
    (void)h;
#endif
}

void hh_draw(const hh_layout *l, int w, int h) {
    hh_draw_ex(l, w, h, NULL);
}
