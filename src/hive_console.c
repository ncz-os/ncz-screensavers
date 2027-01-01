/* SPDX-License-Identifier: Apache-2.0 */
/* hive_console.c - the Hive data screen on a Linux virtual console. */
#define _POSIX_C_SOURCE 200809L

#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "hive_bus.h"
#include "hive_panel.h"

static volatile sig_atomic_t stopping;

static void stop(int sig) {
    (void)sig;
    stopping = 1;
}

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

/* One character cell: the glyph, its ANSI color 0-15, and reverse video. */
typedef struct { char ch; unsigned char color, reverse; } cell;

/* The console color nearest to an ink at a brightness. */
static int ansi(const float ink[4], float alpha) {
    int best = 7;
    float nearest = 9;
    for (int c = 1; c < 16; c++) {
        float d = 0;
        for (int i = 0; i < 3; i++) {
            float level = (c >> i & 1) * 0.67f + (c > 7) * 0.33f;
            d += (ink[i] * alpha - level) * (ink[i] * alpha - level);
        }
        if (d < nearest) { nearest = d; best = c; }
    }
    return best;
}

/* The shared composer uses terminal cells for this layout. Keep reverse
 * video confined to the failed state and critical panel readings. */
static int compose(cell *grid, int cols, int rows, const hh_fields *f) {
    memset(grid, 0, (size_t)cols * rows * sizeof *grid);
    hh_layout layout;
    int flip = hh_console_layout(&layout, f, cols, rows);
    int color[HH_INK_COUNT];
    for (int i = 0; i < HH_INK_COUNT; i++)
        color[i] = ansi(f->palette[i], f->stale && i == HH_INK_NORMAL ? .75f : 1);
    for (int i = 0; i < layout.n; i++) {
        const hh_block *b = &layout.b[i];
        for (int k = 0; k < b->line_count; k++) {
            int y = b->line_y[k];
            if (y >= rows) continue;
            for (int j = 0; j < b->line_chars[k]; j++) {
                int x = (int)b->x + j;
                if (x >= cols) break;
                char ch = b->lines[k][j];
                if (ch < ' ' || ch > '~') ch = '?';
                int ink = hh_cell_ink(b, k, j);
                int reverse = ink == HH_INK_FAIL && (b->q != HH_Q_DONE || j < 12);
                grid[y * cols + x] = (cell){ch, color[ink], reverse};
            }
        }
    }
    return flip;
}

/* Redraw only changed rows. Reset reverse video before erasing cells. */
static void frame(const cell *grid, cell *shown, int width, int height, int clear) {
    size_t cols = (size_t)width, size = cols * (size_t)height * sizeof *grid;
    if (clear) {
        printf("\033[0m\033[2J");
        memset(shown, 0, size);
    }
    for (int row = 0; row < height; row++) {
        const cell *now = grid + (size_t)row * cols;
        if (!memcmp(now, shown + (size_t)row * cols, cols * sizeof *now)) continue;
        printf("\033[%d;1H\033[0m\033[K", row + 1);
        int color = -1, blank = 1;
        for (size_t x = 0; x < cols; x++) {
            if (!now[x].ch) { blank = 1; continue; }
            int style = now[x].color | now[x].reverse << 4;
            if (blank) printf("\033[%d;%zuH", row + 1, x + 1);
            if (style != color)
                printf("\033[0;%s%s%dm", now[x].reverse ? "7;" : "",
                       now[x].color > 7 ? "1;" : "", 30 + now[x].color % 8);
            putchar(now[x].ch);
            color = style;
            blank = 0;
        }
    }
    memcpy(shown, grid, size);
}

int main(int argc, char **argv) {
    int cols = 0, rows = 0;
    unsigned idle = 86400;
    for (int i = 1; i + 1 < argc; i += 2) {
        char extra;
        if (!strcmp(argv[i], "--size")) {
            if (sscanf(argv[i + 1], "%dx%d%c", &cols, &rows, &extra) != 2)
                return 2;
        } else if (!strcmp(argv[i], "--idle")) {
            if (sscanf(argv[i + 1], "%u%c", &idle, &extra) != 1 || idle > 86400)
                return 2;
        } else return 2;
    }
    if (argc % 2 == 0 || !isatty(STDOUT_FILENO)) return 2;
    if (!cols || !rows) {
        struct winsize size;
        if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0) {
            cols = size.ws_col;
            rows = size.ws_row;
        }
        if (!cols || !rows) { cols = 80; rows = 25; }
    }
    if (cols < 2 || rows < 6 || cols > 1000 || rows > 1000) return 2;

    struct sigaction signals = {.sa_handler = stop};
    sigemptyset(&signals.sa_mask);
    sigaction(SIGTERM, &signals, NULL);
    sigaction(SIGINT, &signals, NULL);
    sigaction(SIGHUP, &signals, NULL);
    hive_snapshot snap = {0};
    hh_fields fields;
    hive_display_init(&snap);
    int palette = hh_palette_parse(getenv("NCZ_HIVE_PALETTE"), NULL);
    const char *url = getenv(HIVE_BUS_URL_ENV);
    struct hive_bus_reader *reader = url && *url ? hive_bus_reader_start(url, 2.0) : NULL;
    if (url && *url && !reader)
        snprintf(snap.last_error, sizeof snap.last_error, "Hive reader unavailable");
    panel_order work = {0}, mach = {0};
    int previous = 0;
    cell *grid = calloc((size_t)cols * rows, sizeof *grid);
    cell *shown = grid ? calloc((size_t)cols * rows, sizeof *shown) : NULL;
    if (!grid || !shown) {
        free(grid);
        free(shown);
        return 1;
    }
    printf("\033[?25l\033[0m\033[H\033[J");
    double start = now();
    struct pollfd input = {.fd = STDIN_FILENO, .events = POLLIN};
    while (!stopping && now() - start < idle) {
        hive_bus_reader_snapshot(reader, &snap);
        double t = now() - start;
        hive_display_fields(&fields, &snap, t, palette);
        pin_rows(&work, fields.work, fields.work_ink, &fields.nwork);
        pin_rows(&mach, fields.mach, fields.mach_ink, &fields.nmach);
        int arrangement = compose(grid, cols, rows, &fields);
        frame(grid, shown, cols, rows, arrangement != previous);
        previous = arrangement;
        if (fflush(stdout) == EOF || poll(&input, 1, 250) > 0) break;
    }
    printf("\033[0m\033[H\033[J\033[?25h");
    fflush(stdout);
    hive_bus_reader_stop(reader);
    free(grid);
    free(shown);
    return 0;
}
