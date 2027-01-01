/* SPDX-License-Identifier: Apache-2.0 */
/* test_hive_hud.c - the hive data screen's layout.
 *
 * Pure C over floats and strings, like tests/test_blackhole_overlay.c: every
 * section is composed at 1366x768, 1920x1080 and 3072x1920, the job sections
 * carry the right rows and fields, and the motion helpers are pure functions
 * of scene time. tests/test_hive_burnin.c covers overlap, clipping and how
 * long anything stays lit.
 *
 * Run by meson ('hive-hud-layout').
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hive_hud.h"

static int failed, checks;

static void check(const char *name, int ok) {
    checks++;
    if (ok) printf("  PASS: %s\n", name);
    else { printf("  FAIL: %s\n", name); failed++; }
}

static void fixture(hh_fields *f) {
    memset(f, 0, sizeof *f);
    snprintf(f->host, sizeof f->host, "%s", "workshop-a");
    strcpy(f->clock, "2026-12-22 14:15:16");
    f->worker_active = 1;
    f->slots = 22;
    f->drain = 2;
    f->build_gate = 0;
    f->hosts_online = 7;
    f->queued = 13;
    f->claimed = 22;
    f->completed = 41;
    f->njobs = 4;
    const char *ids[4] = {"01a28fad", "01a28fbc", "01a28fc1", "01a28fd0"};
    const char *repos[4] = {"ncz-screensavers", "ncz-screensavers", "hive-orchestrator", "hive-bus"};
    const char *branches[4] = {"hv/la-hive-saver-20261219", "hv/la-hive-saver-20261219",
                               "hv/la-queue-fix", "main"};
    const char *models[4] = {"deepseek", "deepseek", "deepseek", "deepseek"};
    long el[4] = {0, 95, 600, 3725};
    for (int i = 0; i < 4; i++) {
        snprintf(f->jobs[i].short_id, sizeof f->jobs[i].short_id, "%s", ids[i]);
        snprintf(f->jobs[i].repo, sizeof f->jobs[i].repo, "%s", repos[i]);
        snprintf(f->jobs[i].branch, sizeof f->jobs[i].branch, "%s", branches[i]);
        snprintf(f->jobs[i].model, sizeof f->jobs[i].model, "%s", models[i]);
        snprintf(f->jobs[i].status, sizeof f->jobs[i].status, "%s", "running");
        f->jobs[i].elapsed_s = el[i];
        f->jobs[i].local = 1;
    }
    f->stale = 0;
    f->stale_age_s = 0;
    static const hh_seat seats[] = {
        {"freebuff", "annex", "01a2a150", "ds-flash", "", HH_SEAT_IN_USE, 1},
        {"codex", "lab", "", "gpt-a, gpt-b", "", HH_SEAT_IDLE, 0},
        {"agy", "lab", "", "", "", HH_SEAT_IDLE, 0},
        {"grok", "attic", "01a2a161", "grok-build", "", HH_SEAT_IN_USE, 2},
        {"muse-code", "", "", "", "cooling", HH_SEAT_HELD, 0},
        {"hanzo", "", "", "", "", HH_SEAT_OFFLINE, 0},
    };
    f->nseats = 6;
    memcpy(f->seats, seats, sizeof seats);
    {
        const char *wk[] = {"workers 20 online, 3 on a job","model slots 1 of 16  verify 0 of 4","models qwen38","gate idle","shared storage ok","power medium  perf score 8.64","heartbeat 4s ago  0.9.2"};
        const char *mc[] = {"NCZ-OS 26.10 Cygnus Desktop","kernel 7.4.0-t2-ncz x86_64","Intel(R) Core(TM) i7-10750H CPU @ 2.60GHz x12","load 1.09 0.98  cpu 0%","ram 8 of 39 GB  20%","gpu RTX 2060 0% 2/6144 MB 39C","temp cpu 39C nvme 38C  ok","fans 2400 2700 rpm","disk /  919 GB free  3% used","disk /srv/ncz-offload  561 GB free  40% used","up 0d 15h 30m"};
        f->nwork = 7;
        f->nmach = 11;
        for (int i = 0; i < f->nwork; i++) snprintf(f->work[i], sizeof f->work[i], "%s", wk[i]);
        for (int i = 0; i < f->nmach; i++) snprintf(f->mach[i], sizeof f->mach[i], "%s", mc[i]);
    }
}

static const hh_block *find(const hh_layout *l, int q) {
    for (int i = 0; i < l->n; i++) if (l->b[i].q == q) return &l->b[i];
    return NULL;
}

/* The first line of a block holding every one of the given words, or -1. */
static int row_with(const hh_block *b, const char *const *words) {
    for (int k = 0; b && k < b->line_count; k++) {
        int all = 1;
        for (int i = 0; words[i]; i++) all &= strstr(b->lines[k], words[i]) != NULL;
        if (all) return k;
    }
    return -1;
}
#define ROW(b, ...) row_with(b, (const char *const[]){__VA_ARGS__, NULL})

static void check_frame(int w, int h) {
    hh_fields f;
    hh_layout l;
    fixture(&f);
    char name[128];
    int ok = hh_layout_build(&l, &f, w, h) == 0;
    snprintf(name, sizeof name, "%dx%d layout builds", w, h);
    check(name, ok);
    if (!ok) return;
    int all = 1;
    for (int q = 0; q < HH_Q_COUNT; q++) all &= find(&l, q) != NULL;
    snprintf(name, sizeof name, "%dx%d holds every section", w, h);
    check(name, all);
    snprintf(name, sizeof name, "%dx%d job row fields", w, h);
    check(name, ROW(find(&l, HH_Q_JOBS), "running", "ncz-screensavers", "hv/la-hive-saver",
                    "deepseek", "1:35") > 0);
}

static void set_job(hh_job *j, const char *status, const char *host, const char *repo,
                    const char *branch, const char *model, long elapsed, long ago) {
    memset(j, 0, sizeof *j);
    snprintf(j->status, sizeof j->status, "%s", status);
    snprintf(j->host, sizeof j->host, "%s", host);
    snprintf(j->repo, sizeof j->repo, "%s", repo);
    snprintf(j->branch, sizeof j->branch, "%s", branch);
    snprintf(j->model, sizeof j->model, "%s", model);
    j->elapsed_s = elapsed;
    j->ended_ago_s = ago;
}

/* What is running and what just finished, across the fleet. */
static void check_sections(void) {
    hh_fields f;
    hh_layout l;
    memset(&f, 0, sizeof f);
    f.claimed = 3;
    f.njobs = f.jobs_total = 1;
    set_job(&f.jobs[0], "claimed", "workshop-a", "etlantis", "hv/io-lift", "m3", 95, -1);
    f.jobs[0].local = 1;
    f.nothers = 2;
    set_job(&f.others[0], "running", "lab", "mnemos", "main", "vendor/big-550b", 11100, -1);
    set_job(&f.others[1], "claimed", "", "", "", "", -1, -1);
    f.ndone = 4;
    set_job(&f.done[0], "failed", "lab", "installer", "hv/dup", "m3", -1, 8);
    set_job(&f.done[1], "done", "workshop-a", "fleet", "hv/b", "m3", -1, 340);
    f.done[1].local = 1;
    set_job(&f.done[2], "canceled", "", "fleet", "hv/c", "", -1, 7300);
    set_job(&f.done[3], "done", "lab", "fleet", "hv/d", "m3", -1, -1);
    check("sections: layout builds", hh_layout_build(&l, &f, 1920, 1080) == 0);
    const hh_block *run = find(&l, HH_Q_JOBS), *done = find(&l, HH_Q_DONE);
    check("working now counts fleet and local rows",
          ROW(run, "WORKING NOW", "Jobs", "3", "On this host", "1") == 0);
    check("both lists have column headings", ROW(run, "Job ID", "Host", "Repo", "Branch", "Model", "Elapsed") == 1 &&
          ROW(done, "Job ID", "Ended") == 1);
    check("local first, marked and bright",
          ROW(run, "> * claimed", "workshop-a", "etlantis", "hv/io-lift", "m3", "1:35") == 3 &&
          run->line_alpha[3] > run->line_alpha[4] && hh_line_ink(run, 3) == HH_INK_JOB);
    check("other host, including model prefix", ROW(run, "* running", "lab", "mnemos", "main",
          "vendor/big-550b", "3h05m") == 4 && !strchr(run->lines[4], '>'));
    check("missing cells are blank", run && run->line_count == 6 &&
          strspn(run->lines[5], " *claimed") == strlen(run->lines[5]));
    check("heading counts failures", ROW(done, "RECENTLY FINISHED", "Failed", "1") == 0);
    check("failure has symbol, word and ink",
          ROW(done, "! FAILED", "lab", "installer", "hv/dup", "m3", "8s ago") == 3 &&
          done->line_ink[3] == HH_INK_FAIL);
    check("finished local stands out",
          ROW(done, "> + done", "workshop-a", "5m ago") == 4 && done->line_ink[4] == HH_INK_JOB);
    check("canceled is not a failure",
          ROW(done, "- canceled", "2h01m ago") == 5 && done->line_ink[5] == HH_INK_DIM);
    f.t = HH_HOLD_S;
    hh_layout_build(&l, &f, 1920, 1080);
    done = find(&l, HH_Q_DONE);
    check("unknown end time omitted, on the second page",
          ROW(done, "Page 2/2") == 0 && ROW(done, "+ done", "hv/d") == 3 &&
          !strstr(done->lines[3], "ago"));
    f.t = 0;
    f.njobs = f.jobs_total = 0;
    f.claimed = 2;
    hh_layout_build(&l, &f, 1920, 1080);
    check("zero local count", ROW(find(&l, HH_Q_JOBS), "On this host", "0") == 0);
    f.nothers = f.claimed = f.ndone = 0;
    hh_layout_build(&l, &f, 1920, 1080);
    check("empty sections say so", ROW(find(&l, HH_Q_JOBS), "no jobs running") == 3 &&
          ROW(find(&l, HH_Q_DONE), "nothing finished yet") == 3 &&
          find(&l, HH_Q_WORK) && find(&l, HH_Q_MACHINE));
}

static int column(const char *s, const char *word) {
    const char *p = strstr(s, word);
    return p ? (int)(p - s) : -1;
}

static int ink_at(const hh_block *b, int row, const char *word) {
    int col = row >= 0 && row < b->line_count ? column(b->lines[row], word) : -1;
    return col < 0 ? -1 : hh_cell_ink(b, row, col);
}

/* Subscription seats: two to a row, each in its own cell. */
static void check_seats(void) {
    hh_fields f;
    hh_layout l;
    fixture(&f);
    check("seats: layout builds", hh_layout_build(&l, &f, 1920, 1080) == 0);
    const hh_block *b = find(&l, HH_Q_SEATS), *run = find(&l, HH_Q_JOBS),
                   *done = find(&l, HH_Q_DONE);
    if (!b || !run || !done) { check("seats: section present", 0); return; }
    check("seat list sits between the running and finished jobs",
          run->y < b->y && b->y < done->y);
    check("heading counts the seats and those in use",
          ROW(b, "02 SEATS", "Seats   6", "In use       2") == 0);
    const char *second = strstr(b->lines[1], "Model");
    check("column labels for both seats of a row",
          ROW(b, "State", "Seat", "Host", "Job ID", "Model") == 1 && second &&
          strstr(second, "Seat") && hh_cell_ink(b, 1, 2) == HH_INK_LABEL);
    check("a seat in use names its host, job and model",
          ROW(b, "* in use", "Freebuff", "annex", "01a2a150", "ds-flash") == 2 &&
          ink_at(b, 2, "Freebuff") == HH_INK_JOB && ink_at(b, 2, "01a2a150") == HH_INK_JOB);
    check("an idle seat lists the models it offers",
          ROW(b, "idle", "Codex", "lab", "gpt-a, gpt-b") == 2 &&
          ink_at(b, 2, "Codex") == HH_INK_NORMAL);
    check("several jobs on one seat are counted",
          ROW(b, "* 2 in use", "Grok", "attic", "01a2a161", "grok-build") == 3 &&
          ROW(b, "idle", "Antigravity") == 3);
    check("a held seat gives its reason",
          ROW(b, "- cooling", "Muse Code") == 4 && ink_at(b, 4, "Muse Code") == HH_INK_DIM);
    check("an offline seat stays listed, with marker, word and ink",
          ROW(b, "! OFFLINE", "Hanzo") == 4 && ink_at(b, 4, "! OFFLINE") == HH_INK_FAIL &&
          ink_at(b, 4, "Hanzo") == HH_INK_FAIL);
    int codex = column(b->lines[2], "Codex"), hanzo = column(b->lines[4], "Hanzo");
    memset(&f.seats[0], 0, sizeof f.seats[0]);
    strcpy(f.seats[0].key, "freebuff");
    f.seats[0].state = HH_SEAT_OFFLINE;
    hh_layout_build(&l, &f, 1920, 1080);
    b = find(&l, HH_Q_SEATS);
    check("a seat that stops keeps its cell and its neighbors theirs",
          ROW(b, "! OFFLINE", "Freebuff", "idle", "Codex") == 2 &&
          column(b->lines[2], "Codex") == codex && column(b->lines[4], "Hanzo") == hanzo &&
          ROW(b, "In use       1") == 0);

    fixture(&f);
    f.nseats = HH_SEATS;
    for (int i = 6; i < HH_SEATS; i++) {
        memset(&f.seats[i], 0, sizeof f.seats[i]);
        snprintf(f.seats[i].key, sizeof f.seats[i].key, "seat-%02d", i);
    }
    hh_layout_build(&l, &f, 1920, 1080);
    b = find(&l, HH_Q_SEATS);
    check("more seats than cells turn pages", ROW(b, "Seats   12", "Page 1/2") == 0 &&
          ROW(b, "Freebuff") == 2 && ROW(b, "seat-06") == -1);
    f.t = HH_HOLD_S;
    hh_layout_build(&l, &f, 1920, 1080);
    b = find(&l, HH_Q_SEATS);
    check("second page of seats on the next beat", ROW(b, "Page 2/2") == 0 &&
          ROW(b, "seat-06", "seat-07") == 2 && ROW(b, "seat-11") == 4 && ROW(b, "Freebuff") == -1);

    fixture(&f);
    f.t = 75;
    hh_layout_build(&l, &f, 1920, 1080);
    b = find(&l, HH_Q_SEATS);
    check("seat heading and labels change wording with the rest",
          ROW(b, "02 SUBSCRIPTIONS", "Listed", "Busy") == 0 &&
          ROW(b, "Status", "Account", "Node", "Task ID", "Engine") == 1 &&
          ROW(b, "* in use", "Freebuff") == 2);

    fixture(&f);
    hh_console_layout(&l, &f, 80, 25);
    b = find(&l, HH_Q_SEATS);
    check("a narrow console keeps the marker, name and job, three across",
          b && b->line_count == 2 && ROW(b, "02 SEATS", "Page 1/2") == 0 &&
          ROW(b, "* Freebuff    01a2a150", "  Codex       idle", "  Antigravity idle") == 1);
    f.t = 15;
    hh_console_layout(&l, &f, 80, 25);
    b = find(&l, HH_Q_SEATS);
    check("narrow second page", b && ROW(b, "* Grok        01a2a161", "- Muse Code   cooling",
                                         "! Hanzo       OFFLINE") == 1);

    fixture(&f);
    f.nseats = 0;
    hh_layout_build(&l, &f, 1920, 1080);
    b = find(&l, HH_Q_SEATS);
    check("no seats says so", ROW(b, "Seats   0") == 0 && ROW(b, "no seats reported") == 2);
    fixture(&f);
    check("a short frame omits the seat list and keeps the jobs",
          hh_layout_build(&l, &f, 800, 300) == 0 && !find(&l, HH_Q_SEATS) &&
          find(&l, HH_Q_JOBS) && find(&l, HH_Q_DONE) && find(&l, HH_Q_MACHINE));
}

/* The message area stays visible even when the body swaps order. */
static void check_stale(void) {
    hh_fields f;
    hh_layout l;
    fixture(&f);
    f.stale = 1;
    f.stale_age_s = 95;
    int ok = hh_layout_build(&l, &f, 1920, 1080) == 0;
    check("stale layout builds", ok);
    if (!ok) return;
    const hh_block *status = find(&l, HH_Q_STATUS);
    check("stale mark and age in message line", ROW(status, "HIV0002W", "! STALE", "1:35") == 0);
    fixture(&f);
    hh_layout_build(&l, &f, 1920, 1080);
    check("no STALE line on a fresh read", ROW(find(&l, HH_Q_STATUS), "STALE") == -1);
    memset(&f, 0, sizeof f);
    f.stale = 1;
    f.stale_age_s = -1;
    strcpy(f.bus_status, "no bus configured");
    hh_layout_build(&l, &f, 1280, 720);
    check("no bus keeps headings without inventing counts or outcomes",
          l.n == HH_Q_COUNT && ROW(find(&l, HH_Q_STATUS), "! no bus configured") == 0 &&
          ROW(find(&l, HH_Q_TR), "HOSTS UP") == -1 &&
          ROW(find(&l, HH_Q_DONE), "nothing finished yet") == -1);
    f.shell_input = 1;
    hh_layout_build(&l, &f, 1280, 720);
    check("shell owns lock feed input", ROW(find(&l, HH_Q_STATUS), "ANY KEY") < 0);
    f.status_only = 1;
    strcpy(f.bus_status, "Graphics paused for Hive");
    hh_layout_build(&l, &f, 1280, 720);
    check("status-only guard omits the tables", !find(&l, HH_Q_JOBS) &&
          ROW(find(&l, HH_Q_STATUS), f.bus_status) == 0);
}

/* Truncation and elapsed helpers. */
static void check_helpers(void) {
    char buf[16];
    hh_trunc(buf, sizeof buf, "a-long-identifier", 6);
    check("truncate to 6", !strcmp(buf, "a-long"));
    hh_trunc(buf, sizeof buf, "short", -1);
    check("truncate -1 keeps", !strcmp(buf, "short"));
    hh_trunc(buf, sizeof buf, "12345678901234567890", 40);
    check("truncate beyond storage clamps", strlen(buf) == sizeof buf - 1);
    hh_elapsed(buf, sizeof buf, 95);
    check("elapsed 95 = 1:35", !strcmp(buf, "1:35"));
    hh_elapsed(buf, sizeof buf, -3);
    check("elapsed negative = 0:00", !strcmp(buf, "0:00"));
    hh_elapsed(buf, sizeof buf, 3725);
    check("elapsed 3725 = 62:05", !strcmp(buf, "62:05"));
}

/* A block never composes more lines or longer lines than its bounds. */
static void check_bounds(void) {
    hh_fields f;
    hh_layout l;
    memset(&f, 0, sizeof f);
    snprintf(f.host, sizeof f.host, "%s", "a-host-with-a-long-name-0123456789abcdef0123456");
    f.njobs = HH_JOB_LINES;
    for (int i = 0; i < HH_JOB_LINES; i++) {
        snprintf(f.jobs[i].short_id, sizeof f.jobs[i].short_id, "%s", "0123456789abcde");
        snprintf(f.jobs[i].repo, sizeof f.jobs[i].repo, "%s",
                 "a-repository-name-that-is-long");
        snprintf(f.jobs[i].branch, sizeof f.jobs[i].branch, "%s",
                 "hv/a-branch-name-that-is-long-enough-to-truncate");
        snprintf(f.jobs[i].model, sizeof f.jobs[i].model, "%s", "a-model-name-that-is-long");
        snprintf(f.jobs[i].status, sizeof f.jobs[i].status, "%s", "running");
        f.jobs[i].elapsed_s = 100000 + i;
    }
    int ok = hh_layout_build(&l, &f, 1366, 768) == 0;
    check("long strings still lay out at 1366x768", ok);
    if (!ok) return;
    int bounded = 1;
    for (int i = 0; i < l.n; i++) {
        if (l.b[i].line_count > HH_MAX_LINES) bounded = 0;
        for (int k = 0; k < l.b[i].line_count; k++)
            if (strlen(l.b[i].lines[k]) > HH_MAX_CHARS) bounded = 0;
    }
    check("no block exceeds its line or char bound", bounded);
    check("a small preview still displays the host",
          !hh_layout_build(&l, &f, 320, 180) &&
          ROW(find(&l, HH_Q_TL), "a-host-with-a-long-name") >= 0);
}

/* A line truncated at exactly the physical storage bound must stay inside the
 * row: the terminator lands on the last byte of the buffer, never past it. */
static void check_trunc_bounds(void) {
    char row[HH_MAX_CHARS + 1];
    char big[HH_MAX_CHARS * 4];
    memset(big, 'x', sizeof big - 1);
    big[sizeof big - 1] = 0;
    memset(row, 0x5a, sizeof row);
    hh_trunc(row, sizeof row, big, HH_MAX_CHARS);
    check("truncate at HH_MAX_CHARS keeps the terminator in the row",
          strlen(row) == HH_MAX_CHARS && row[HH_MAX_CHARS] == 0);
    /* The layout call sites go through field with the same
     * bound, and must produce the same row. */
    hh_fields f;
    hh_layout l;
    memset(&f, 0, sizeof f);
    snprintf(f.host, sizeof f.host, "%s", big);
    f.njobs = 1;
    snprintf(f.jobs[0].repo, sizeof f.jobs[0].repo, "%s", big);
    f.jobs[0].elapsed_s = 1;
    int ok = hh_layout_build(&l, &f, 3072, 1920) == 0;
    check("layout with over-long text builds", ok);
    if (!ok) return;
    int in_bounds = 1;
    for (int i = 0; i < l.n; i++)
        for (int k = 0; k < l.b[i].line_count; k++)
            if (strlen(l.b[i].lines[k]) > HH_MAX_CHARS) in_bounds = 0;
    check("no composed line exceeds HH_MAX_CHARS", in_bounds);
}

/* ---- palette selection ------------------------------------------------- */

static void check_palette(void) {
    int known = -1;
    check("palette: color", hh_palette_parse("color", &known) == HH_PALETTE_COLOR && known == 1);
    check("palette: phosphor",
          hh_palette_parse("phosphor", &known) == HH_PALETTE_PHOSPHOR && known == 1);
    check("palette: amber", hh_palette_parse("amber", &known) == HH_PALETTE_AMBER && known == 1);
    check("palette: mono", hh_palette_parse("mono", &known) == HH_PALETTE_MONO && known == 1);
    check("palette: empty is color, unknown",
          hh_palette_parse("", &known) == HH_PALETTE_COLOR && known == 0);
    check("palette: NULL is color, unknown",
          hh_palette_parse(NULL, &known) == HH_PALETTE_COLOR && known == 0);
    check("palette: typo is color, unknown",
          hh_palette_parse("neon", &known) == HH_PALETTE_COLOR && known == 0);
    check("palette: names round-trip",
          !strcmp(hh_palette_name(HH_PALETTE_PHOSPHOR), "phosphor") &&
          !strcmp(hh_palette_name(HH_PALETTE_AMBER), "amber") &&
          !strcmp(hh_palette_name(HH_PALETTE_MONO), "mono"));
    check("palette: out of range name is empty", hh_palette_name(9)[0] == 0);

    hh_fields f;
    memset(&f, 0, sizeof f);
    hh_palette_fill(&f, HH_PALETTE_PHOSPHOR);
    check("palette: phosphor bright is (0.35,1.0,0.45)",
          fabsf(f.palette[HH_INK_NORMAL][0] - 0.35f) < 1e-4f &&
          fabsf(f.palette[HH_INK_NORMAL][1] - 1.00f) < 1e-4f &&
          fabsf(f.palette[HH_INK_NORMAL][2] - 0.45f) < 1e-4f);
    check("palette: dim is about 40 percent of bright",
          fabsf(f.palette[HH_INK_DIM][0] - 0.35f * HH_DIM_FRAC) < 1e-4f &&
          fabsf(f.palette[HH_INK_DIM][1] - 1.00f * HH_DIM_FRAC) < 1e-4f &&
          fabsf(f.palette[HH_INK_DIM][2] - 0.45f * HH_DIM_FRAC) < 1e-4f);
    check("palette: background is near black with a faint green tint",
          f.bg[0] < 0.05f && f.bg[1] > f.bg[0] && f.bg[1] < 0.05f && f.bg[2] < 0.05f);
    /* Failures are warm amber in phosphor, never red. */
    check("palette: failure ink is warm amber, not red",
          f.palette[HH_INK_FAIL][0] > 0.8f && f.palette[HH_INK_FAIL][1] > 0.4f &&
          f.palette[HH_INK_FAIL][1] < 0.8f && f.palette[HH_INK_FAIL][2] < 0.4f);
    hh_palette_fill(&f, HH_PALETTE_AMBER);
    check("palette: amber is the Black Hole amber",
          fabsf(f.palette[HH_INK_NORMAL][0] - BHO_COLOR_R) < 1e-4f &&
          fabsf(f.palette[HH_INK_NORMAL][1] - BHO_COLOR_G) < 1e-4f);
    hh_palette_fill(&f, HH_PALETTE_MONO);
    check("palette: mono is white",
          f.palette[HH_INK_NORMAL][0] > 0.99f && f.palette[HH_INK_NORMAL][1] > 0.99f &&
          f.palette[HH_INK_NORMAL][2] > 0.99f);
    check("palette: out-of-range id clamps to color",
          (hh_palette_fill(&f, 99), f.palette_id == HH_PALETTE_COLOR));

    /* An unfilled layout still has readable terminal colors. */
    hh_layout l;
    memset(&f, 0, sizeof f);
    fixture(&f);
    hh_layout_build(&l, &f, 1920, 1080);
    check("layout: unfilled palette defaults to terminal colors on black",
          !l.bg[0] && !l.bg[1] && !l.bg[2] && l.ink[HH_INK_NORMAL][0] < 0.4f && l.ink[HH_INK_NORMAL][1] > 0.9f &&
          l.ink[HH_INK_NORMAL][2] < 0.6f);
    fixture(&f);
    hh_palette_fill(&f, HH_PALETTE_AMBER);
    hh_layout_build(&l, &f, 1920, 1080);
    check("layout: amber palette carried into the layout",
          fabsf(l.ink[HH_INK_NORMAL][0] - BHO_COLOR_R) < 1e-4f);
    check("layout: glow and scanline recorded",
          l.glow > 0.f && l.scanline > 0.f && l.scanline <= 0.1f);
}

static void check_motion(void) {
    /* Cadence: data at HH_DATA_HZ, render at HH_RENDER_HZ while visible,
     * HH_LOW_HZ on battery or a weak GPU class. */
    check("cadence: visible = 10 fps", hh_frame_hz(1, 0) == HH_RENDER_HZ);
    check("cadence: not visible = data rate", hh_frame_hz(0, 0) == HH_DATA_HZ);
    check("cadence: low power = 2 fps", hh_frame_hz(1, 1) == HH_LOW_HZ);
    check("cadence: HH_RENDER_HZ is a 10 fps cap", HH_RENDER_HZ >= 10.0f &&
          HH_RENDER_HZ <= 12.0f);
    check("frame pacing: first frame is due", hh_frame_due(0.0, -1.0, 10.0f) == 1);
    check("frame pacing: not due inside 1/10 s",
          hh_frame_due(0.05, 0.0, 10.0f) == 0);
    check("frame pacing: due at 1/10 s", hh_frame_due(0.1, 0.0, 10.0f) == 1);

    hh_fields f;
    hh_layout l;
    fixture(&f);
    f.stale = 1;
    f.stale_age_s = 12;
    hh_layout_build(&l, &f, 1920, 1080);
    const hh_block *status = find(&l, HH_Q_STATUS);
    check("stale data dims and warning uses yellow", status && status->line_ink[0] == HH_INK_JOB &&
          status->line_alpha[0] > .5f && find(&l, HH_Q_JOBS)->line_alpha[3] < .6f);
    f.t = HH_CURSOR_ON_S + 0.01;
    hh_layout_build(&l, &f, 1920, 1080);
    status = find(&l, HH_Q_STATUS);
    check("stale warning pulses", status && status->line_alpha[0] < .5f);
}

static void dashboard(int w, int h) {
    hh_fields f;
    hh_layout base, l;
    fixture(&f);
    f.njobs = f.nothers = HH_JOB_LINES;
    f.claimed = 200;
    f.ndone = HH_DONE_ROWS;
    f.nwork = f.nmach = HH_PANEL_LINES;
    for (int i = 0; i < 2 * HH_JOB_LINES; i++) {
        hh_job *j = i < HH_JOB_LINES ? &f.jobs[i] : &f.others[i - HH_JOB_LINES];
        set_job(j, "running", "workshop-a", "ncz-screensavers-long-name",
                "hv/very-long-name-keep-this-prefix-and-tail-cut-off-only",
                "basement-reviewer", 121, -1);
        snprintf(j->short_id, sizeof j->short_id, "job%03d", i);
    }
    for (int i = 0; i < f.ndone; i++) {
        f.done[i] = f.jobs[i];
        strcpy(f.done[i].status, "done");
        snprintf(f.done[i].short_id, sizeof f.done[i].short_id, "end%03d", i);
    }
    for (int i = 0; i < f.nwork; i++) {
        snprintf(f.work[i], HH_PANEL_CHARS, "worker%02d", i);
        snprintf(f.mach[i], HH_PANEL_CHARS, "sensor%02d", i);
    }
    f.mach_ink[0] = HH_INK_FAIL;
    hh_layout_build(&base, &f, w, h);
    const hh_block *jobs = find(&base, HH_Q_JOBS);
    check("indicator and count beyond retained rows", ROW(jobs, "Page 1/", "MORE:   +", "+72") == 0);
    const hh_block *header = find(&base, HH_Q_BRAND), *status = find(&base, HH_Q_STATUS);
    check("transaction header with local time", ROW(header, "HIVE ", "APPLID=workshop-a",
          "HIVE FLEET INQUIRY", "2026-12-22 14:15:16") == 0);
    check("message, dismissal and operator status", ROW(status, "HIV0001I", "HIVE BUS", "live") == 0 &&
          ROW(status, "ANY KEY=END", "AUTO PAGE=15s") == 1 && ROW(status, "READY", "workshop-a") == 2);
    const hh_block *fleet = find(&base, HH_Q_TR);
    int value = column(fleet->lines[0], "13");
    check("labels and data use different ink", ROW(fleet, "QUEUED .", ": 13") == 0 &&
          hh_cell_ink(fleet, 0, 0) == HH_INK_LABEL && value > 0 && hh_cell_ink(fleet, 0, value) == HH_INK_NORMAL);
    check("dashed column rules", ROW(jobs, "-----") == 2 && hh_cell_ink(jobs, 2, 0) == HH_INK_RULE);
    check("a panel alarm always has a marker", ROW(find(&base, HH_Q_MACHINE), "! sensor00") == 1);
    int holds = 1, rigid = 1, names = 1, titles = 1, seen[4] = {0};
    float last_x = 0, last_y = 0;
    float xmin = w, xmax = 0, ymin = h, ymax = 0;
    for (int frame = 0; frame <= 3000; frame++) {
        f.t = frame / 10.;
        hh_layout_build(&l, &f, w, h);
        const hh_block *run = find(&l, HH_Q_JOBS);
        if (!run || !jobs) { rigid = names = 0; break; }
        if (frame == 149) check("first page holds", ROW(run, "job000") == 3);
        if (frame == 150) check("next page at 15s", ROW(run, "Page 2/", "MORE: - +") == 0 && ROW(run, "job000") == -1);
        if (frame % 150 == 0) {
            seen[0] |= ROW(run, "job127") >= 3;
            seen[1] |= ROW(find(&l, HH_Q_DONE), "end011") >= 3;
            seen[2] |= ROW(find(&l, HH_Q_WORK), "worker15") >= 1;
            seen[3] |= ROW(find(&l, HH_Q_MACHINE), "sensor15") >= 1;
        }
        for (int k = 3; k < run->line_count; k++) {
            const char *s = run->lines[k];
            names &= strstr(s, "ncz-screensavers") && strstr(s, "hv/very-long") &&
                     strstr(s, "basement-reviewer") && strchr(s, '~') &&
                     column(s, "hv/") == column(jobs->lines[1], "Branch") &&
                     column(s, "basement") == column(jobs->lines[1], "Model");
        }
        if (frame == 3000) {
            const hh_block *done = find(&l, HH_Q_DONE), *work = find(&l, HH_Q_WORK);
            const hh_block *mach = find(&l, HH_Q_MACHINE), *tl = find(&l, HH_Q_TL);
            check("sections reverse and panels trade sides at five minutes",
                  work && mach && tl && done && mach->x < work->x && work->y < done->y &&
                  done->y < run->y && run->y < tl->y);
            break;
        }
        if (frame && frame % (10 * HH_HOLD_S)) holds &= run->x == last_x && run->y == last_y;
        else if (frame) holds &= run->x != last_x && run->y != last_y;
        last_x = run->x;
        last_y = run->y;
        xmin = fminf(xmin, run->x); xmax = fmaxf(xmax, run->x);
        ymin = fminf(ymin, run->y); ymax = fmaxf(ymax, run->y);
        for (int i = 0; i < base.n; i++) {
            const hh_block *a = &base.b[i], *b = find(&l, a->q);
            if (!b) { rigid = 0; continue; }
            rigid &= b->x - a->x == run->x - jobs->x && b->y - a->y == run->y - jobs->y;
            for (int k = 0; k < b->line_count && k < a->line_count; k++)
                rigid &= b->line_y[k] - a->line_y[k] == run->y - jobs->y;
            if (frame == 750) titles &= strcmp(a->lines[0], b->lines[0]) != 0;
        }
    }
    /* The longest list needs more beats than the five minutes above. */
    for (int beat = 0; beat < 2 * HH_JOB_LINES; beat++) {
        f.t = beat * HH_HOLD_S;
        hh_layout_build(&l, &f, w, h);
        seen[0] |= ROW(find(&l, HH_Q_JOBS), "job127") >= 3;
        seen[1] |= ROW(find(&l, HH_Q_DONE), "end011") >= 3;
        seen[2] |= ROW(find(&l, HH_Q_WORK), "worker15") >= 1;
        seen[3] |= ROW(find(&l, HH_Q_MACHINE), "sensor15") >= 1;
    }
    check("last row of every list reached", seen[0] && seen[1] && seen[2] && seen[3]);
    check("all headings change after 75s", titles);
    check("still at 10 Hz except for one jump every 15s", holds);
    check("one rigid offset visits both margins", rigid && xmax-xmin >= 2*jobs->px && ymax-ymin >= jobs->px);
    check("wide fixed columns preserve prefixes across all pages", names);
    f.t = 0;
    f.njobs = 1; f.nothers = f.nwork = f.ndone = 0;
    f.jobs[0].repo[0] = f.jobs[0].host[0] = 0;
    f.jobs[0].id_from_repo = 1;
    hh_layout_build(&l, &f, w, h);
    const hh_block *one = find(&l, HH_Q_JOBS);
    check("missing fields and shorter lists never reflow other fields",
          one && jobs && !strstr(one->lines[3], "job000") &&
          column(one->lines[3], "hv/") == column(jobs->lines[3], "hv/") &&
          find(&l, HH_Q_MACHINE)->y == find(&base, HH_Q_MACHINE)->y);
}

int main(void) {
    dashboard(1280, 720);
    dashboard(1366, 768);
    dashboard(1920, 1080);
    dashboard(3840, 2160);
    check_sections();
    check_seats();
    check_frame(1366, 768);
    check_frame(1920, 1080);
    check_frame(3072, 1920);
    check_stale();
    check_helpers();
    check_bounds();
    check_trunc_bounds();
    check_palette();
    check_motion();
    printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
