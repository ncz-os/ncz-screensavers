/* SPDX-License-Identifier: Apache-2.0 */
/* Exercise the console compositor and replay the actual ANSI updates. */
#define main hive_console_main
#include "../src/hive_console.c"
#undef main

#include <ctype.h>

static int failed, checks;

static void check(const char *name, int ok) {
    checks++;
    printf("  %s: %s\n", ok ? "PASS" : "FAIL", name);
    failed += !ok;
}

/* Replay the output onto the grid: cursor moves, colors, erase to the end. */
static void replay(const char *s, cell *grid, int cols, int rows) {
    int x = 0, y = 0, color = 7, reverse = 0;
    while (*s) {
        if (*s != '\033') {
            if (x < cols && y < rows) grid[y * cols + x] = (cell){*s, color, reverse};
            x++;
            s++;
            continue;
        }
        int arg[4] = {0}, n = 0;
        for (s += 2; isdigit((unsigned char)*s) || *s == ';'; s++) {
            if (*s == ';') n++;
            else if (n < 4) arg[n] = arg[n] * 10 + *s - '0';
        }
        if (*s == 'H') { y = arg[0] - 1; x = arg[1] - 1; }
        if (*s == 'J' && arg[0] == 2) memset(grid, 0, (size_t)cols * rows * sizeof *grid);
        if (*s == 'K') memset(grid + y * cols + x, 0, (size_t)(cols - x) * sizeof *grid);
        if (*s == 'm') {
            int bold = 0;
            color = 7;
            reverse = 0;
            for (int i = 0; i <= n; i++) {
                if (arg[i] == 1) bold = 8;
                if (arg[i] == 7) reverse = 1;
                if (arg[i] >= 30 && arg[i] < 38) color = arg[i] - 30;
            }
            color += bold;
        }
        s++;
    }
}

static void fixture(hh_fields *f, int busy) {
    memset(f, 0, sizeof *f);
    hh_palette_fill(f, HH_PALETTE_COLOR);
    strcpy(f->clock, "2026-12-22 14:15:16");
    strcpy(f->host, "workshop-a");
    f->worker_active = 1;
    f->hosts_online = 17;
    f->slots = 8;
    if (!busy) return;
    f->queued = 134;
    f->completed = 555;
    f->njobs = f->jobs_total = f->nothers = HH_JOB_LINES;
    f->claimed = f->njobs + f->nothers;
    f->ndone = HH_DONE_ROWS;
    f->stale = f->build_gate = 1;
    strcpy(f->bus_status, "jobs unreachable");
    for (int i = 0; i < f->claimed + f->ndone; i++) {
        hh_job *j = i < f->njobs ? &f->jobs[i] : i < f->claimed ?
                    &f->others[i - f->njobs] : &f->done[i - f->claimed];
        snprintf(j->short_id, sizeof j->short_id, "ab12%04d", i);
        j->local = i < f->njobs;
        strcpy(j->host, j->local ? "workshop-a" : "remote-builder-23");
        strcpy(j->repo, "ncz-screensavers");
        strcpy(j->branch, "hv/rework-the-console-and-test-very-long-branches");
        strcpy(j->model, "vendor/deepseek-flash");
        strcpy(j->status, i < f->claimed ? "running" : i == f->claimed + 1 ? "canceled" : "failed");
        j->elapsed_s = j->ended_ago_s = 95;
    }
    f->nseats = HH_SEATS;
    for (int i = 0; i < HH_SEATS; i++) {
        hh_seat *s = &f->seats[i];
        snprintf(s->key, sizeof s->key, "seat-%02d", i);
        s->state = (i + 1) % 4;
        s->jobs = 1 + i % 3;
        strcpy(s->note, "cooling");
        if (s->state == HH_SEAT_OFFLINE) continue;
        strcpy(s->host, "remote-builder-23");
        strcpy(s->model, "vendor/deepseek-flash");
        if (s->state == HH_SEAT_IN_USE) snprintf(s->job, sizeof s->job, "cd34%04d", i);
    }
    f->nwork = f->nmach = HH_PANEL_LINES;
    for (int i = 0; i < HH_PANEL_LINES; i++) {
        snprintf(f->work[i], HH_PANEL_CHARS, "! /srv/volume-%02d 100 of 900 GB free 89%%", i);
        f->work_ink[i] = HH_INK_FAIL;
        snprintf(f->mach[i], HH_PANEL_CHARS, "gpu accelerator-%02d 100%% 10123/11500 MB 79C", i);
    }
}

static int locate(const cell *grid, int w, int h, const char *needle) {
    int len = (int)strlen(needle);
    for (int y = 0; y < h; y++)
        for (int x = 0; x <= w - len; x++) {
            int i = y * w + x, k = 0;
            while (k < len && (grid[i+k].ch ? grid[i+k].ch : ' ') == needle[k]) k++;
            if (k == len) return i;
        }
    return -1;
}

#define FIND(text) locate(grid, w, h, text)

/* Check the original blocks before compose can clip or overwrite a cell. */
static int fits(const hh_fields *f, int w, int h) {
    hh_layout layout;
    hh_console_layout(&layout, f, w, h);
    if (layout.n != HH_Q_COUNT) return 0;
    for (int i = 0; i < layout.n; i++) {
        const hh_block *a = &layout.b[i];
        if (a->x < 0 || a->y < 0 || a->x + a->w > w || a->y + a->h > h ||
            a->line_count > a->h) return 0;
        for (int k = 0; k < a->line_count; k++)
            if (a->line_chars[k] > a->w || a->line_y[k] != a->y + k) return 0;
        for (int j = 0; j < i; j++) {
            const hh_block *b = &layout.b[j];
            if (a->x < b->x + b->w && b->x < a->x + a->w &&
                a->y < b->y + b->h && b->y < a->y + a->h) return 0;
        }
    }
    return 1;
}

static void run(int w, int h) {
    printf("%dx%d\n", w, h);
    hh_fields f;
    fixture(&f, 1);
    size_t size = (size_t)w * h * sizeof(cell);
    cell *grid = calloc(1, size), *shown = calloc(1, size), *tty = calloc(1, size);
    int replayed = 1, cleared = 1, previous = 0;
    const int times[] = {0, 1, 14, 15, 30, 299, 300, 301, 600};
    for (size_t i = 0; i < sizeof times / sizeof *times; i++) {
        f.t = times[i];
        f.stale_age_s = 95 + times[i];
        int arrangement = compose(grid, w, h, &f);
        char *out = NULL;
        size_t bytes = 0;
        FILE *real = stdout;
        stdout = open_memstream(&out, &bytes);
        frame(grid, shown, w, h, arrangement != previous);
        fclose(stdout);
        stdout = real;
        previous = arrangement;
        replay(out, tty, w, h);
        replayed &= !memcmp(tty, grid, size);
        const char *clear = strstr(out, "\033[2J");
        cleared &= (clear != NULL) == (f.t == 300 || f.t == 600) &&
                   (!clear || !strstr(clear + 1, "\033[2J"));
        free(out);
    }
    check("ANSI replay matches across page, move and layout changes", replayed);
    check("one clear per arrangement change", cleared);

    f.t = 0;
    f.stale_age_s = 95;
    compose(grid, w, h, &f);
    check("transaction header, status and keys", FIND("APPLID=workshop-a") >= 0 &&
          FIND("2026-12-22 14:15:16") >= 0 && FIND("HIV0002W") >= 0 &&
          FIND("ANY KEY=END") >= 0 && FIND("AUTO PAGE=15s") >= 0 && FIND("PF7") < 0);
    check("field leaders, rules and paging", FIND("QUEUED .") >= 0 && FIND(": 134") >= 0 &&
          FIND("-----") >= 0 && FIND("MORE:   +") >= 0);
    check("gate and drain fields stay separate", FIND("! HOLD ") >= 0);
    check("live host, counts and bus", FIND("14:15:16") >= 0 && FIND("workshop-a") >= 0 &&
          FIND("active") >= 0 && FIND("134") >= 0 && FIND("555") >= 0 &&
          FIND("STALE") >= 0 && FIND("jobs unreachable") >= 0 && FIND("! HOLD") >= 0);
    check("outcomes, age and ticker details", FIND("! FAILED") >= 0 &&
          FIND("1m ago") >= 0 && FIND("ab120128") >= 0 && FIND("hv/") >= 0);
    int offline = FIND("OFFLINE"), held = FIND("cooling"), used = FIND("cd340000");
    check("seats with their state, job and an alarm for the one offline",
          FIND("02 SEATS") >= 0 && FIND("seat-00") >= 0 && used >= 0 && grid[used].color == 11 &&
          !grid[used].reverse && held >= 0 && offline >= 0 && grid[offline].reverse &&
          FIND("seat-02") >= 0 && grid[FIND("seat-02")].reverse);
    /* The smallest console lists one outcome at a time. */
    int canceled = FIND("- canceled") >= 0;
    f.t = 15;
    compose(grid, w, h, &f);
    check("a canceled outcome on the first or second page", canceled || FIND("- canceled") >= 0);
    f.t = 0;
    compose(grid, w, h, &f);
    int critical = FIND("! /srv");
    check("critical panel line has a marker and reverse video", critical >= 0 && grid[critical].reverse);
    int job = FIND("ab120000"), repo = FIND("ncz-"), model = FIND("deep"), age = FIND("1:35");
    int done = FIND("RECENTLY FINISHED"), machine = FIND("THIS MACHINE"), count = FIND("134");
    check("first page and local first", FIND("Page 1/") >= 0 && job >= 0 && FIND(">") >= 0 &&
          FIND("ab120064") < 0 && repo >= 0 && model >= 0 && age >= 0);
    f.t = 12.5;
    compose(grid, w, h, &f);
    check("long values stay still until paging", FIND("hv/") >= 0 && FIND("~") >= 0 &&
          FIND("ab120000") == job && FIND("deep") == model);
    f.t = 14.99;
    f.njobs = f.jobs_total = 1;
    f.claimed = 1 + f.nothers;
    f.queued = 9;
    strcpy(f.jobs[0].host, "a");
    f.jobs[0].branch[0] = 0;
    f.jobs[0].elapsed_s = -1;
    compose(grid, w, h, &f);
    check("fixed columns and slots through a refresh", FIND("ab120000") == job &&
          FIND("ncz-") == repo && FIND("deep") == model && FIND("1:35") != age &&
          FIND("RECENTLY FINISHED") == done && FIND("THIS MACHINE") == machine &&
          FIND("ab120064") > job && count >= 0 && grid[count].ch == '9');
    fixture(&f, 1);
    f.t = 15;
    compose(grid, w, h, &f);
    check("second page in same slots", FIND("Page 2/") >= 0 && FIND("ab120000") < 0 &&
          FIND("ab12") == job && FIND("RECENTLY FINISHED") == done);
    int remote = 0, last = 0, panels = 0;
    for (int t = 0; t < 15 * 2 * HH_JOB_LINES; t += 15) {
        f.t = t;
        compose(grid, w, h, &f);
        remote |= FIND("ab120127") >= 0;
        last |= FIND("ab120139") >= 0;
        panels |= FIND("volume-15") >= 0 && FIND("accelerator-15") >= 0;
    }
    int seats = 0;
    for (int t = 0; t < 15 * HH_SEATS; t += 15) {
        f.t = t;
        compose(grid, w, h, &f);
        seats |= FIND("seat-11") >= 0;
    }
    check("pages reach the end of both lists and panels", remote && last && panels);
    check("pages reach the last seat", seats);
    fixture(&f, 0);
    f.slots = f.drain = f.worker_active = f.build_gate = -1;
    compose(grid, w, h, &f);
    int label = FIND("QUEUED"), data = FIND(": 0"), rule = FIND("-----");
    check("terminal colors and ready message", label >= 0 && grid[label].color == 14 &&
          data >= 0 && grid[data+2].color == 10 && rule >= 0 && grid[rule].color == 12 &&
          FIND("HIV0001I") >= 0 && FIND("READY") >= 0);
    check("empty lists, unknown fields omitted", FIND("no jobs running") >= 0 &&
          FIND("nothing finished yet") >= 0 && FIND("no seats reported") >= 0 &&
          FIND("SLOTS") < 0 && FIND("offline") < 0);
    f.stale_age_s = -1;
    strcpy(f.bus_status, "waiting for Hive bus");
    compose(grid, w, h, &f);
    check("before first read no invented counters", FIND("waiting for Hive bus") >= 0 &&
          FIND("QUEUED") < 0 && FIND("no jobs running") < 0 && FIND("no seats") < 0 &&
          FIND("02 SEATS") >= 0);
    free(grid);
    free(shown);
    free(tty);
}

/* Count occupied cells, including spaces with a lit background, every second. */
static void coverage(int w, int h, int busy) {
    enum { SECONDS = 7200 };
    hh_fields f;
    fixture(&f, busy);
    if (busy) {
        for (int i = 0; i < HH_PANEL_LINES; i++) {
            memset(f.work[i]+2, 'W', HH_PANEL_CHARS-3);
            memset(f.mach[i], 'M', HH_PANEL_CHARS-1);
        }
        for (int i = 0; i < f.claimed + f.ndone; i++) {
            hh_job *j = i < f.njobs ? &f.jobs[i] : i < f.claimed ?
                        &f.others[i - f.njobs] : &f.done[i - f.claimed];
            memset(j->host, 'H', sizeof j->host-1);
            memset(j->repo, 'R', sizeof j->repo-1);
            memset(j->branch, 'B', sizeof j->branch-1);
            memset(j->model, 'M', sizeof j->model-1);
        }
        for (int i = 0; i < f.nseats; i++) {
            hh_seat *s = &f.seats[i];
            if (s->state == HH_SEAT_OFFLINE) continue;
            memset(s->host, 'H', sizeof s->host-1);
            memset(s->model, 'M', sizeof s->model-1);
        }
    }
    cell *grid = calloc(w*h, sizeof *grid);
    int *lit = calloc(w*h, sizeof *lit), *run = calloc(w*h, sizeof *run);
    int most = 0, longest = 0, headings = 1, rigid = 1, bounded = 1;
    int last = -1, xmin = w, xmax = 0, ymin = h, ymax = 0;
    static const char *const labels[][2] = {
        {"HIVE FLEET", "HIVE MONITOR"}, {"WORKING NOW", "IN PROGRESS"},
        {"RECENTLY FINISHED", "LATEST RESULTS"}, {"SEATS", "SUBSCRIPTIONS"},
        {"Seats", "Listed"}, {"In use", "Busy"}, {"HIVE WORKER", "LOCAL WORKER"},
        {"THIS MACHINE", "HOST HARDWARE"}, {"State", "Status"}, {"Host ", "Node "},
        {"Repo", "Project"}, {"Branch", "Git ref"}, {"Model", "Engine"},
        {"Job ID", "Task ID"}, {"Elapsed", "Runtime"}, {"Ended", "Finished"},
        {"QUEUED", "PENDING"}, {"CLAIMED", "ASSIGNED"}, {"SLOTS", "CAPACITY"},
        {"DRAIN", "DRAINING"}, {"BUILD GATE", "BUILD LOCK"}, {"HIVE BUS", "BUS LINK"},
        {"APPLID=workshop", "SYSTEM=workshop"}, {"WORKER .", "SERVICE "}, {"HOSTS UP", "ONLINE"},
        {"DONE", "COMPLETED"}, {"On this host", "Local"}, {"Failed", "Failures"}
    };
    enum { N = sizeof labels / sizeof *labels };
    int offsets[N];
    for (int t = 0; t < SECONDS; t++) {
        snprintf(f.clock, sizeof f.clock, "2026-12-22 %02d:%02d:%02d", t/3600, t/60%60, t%60);
        f.t = t;
        f.stale_age_s = busy ? t : t % 2;
        compose(grid, w, h, &f);
        if (t % 15 == 0) {
            bounded &= fits(&f, w, h);
            int alt = t / 75 % 2;
            int a = FIND("HIVE  ");
            for (int i = 0; i < N; i++) {
                int pos = FIND(labels[i][alt]);
                headings &= pos >= 0;
                if (t % 300) rigid &= pos - a == offsets[i];
                offsets[i] = pos - a;
            }
            if (busy) headings &= FIND(alt ? "View " : "Page ") >= 0;
            if (t % 300) {
                if (t % 30) rigid &= a == last;
                else rigid &= abs(a / w - last / w) == 1 && abs(a % w - last % w) == 1;
            } else if (t) rigid &= (FIND(labels[4][alt]) < FIND(labels[1][alt])) == (t / 300 % 2);
            int top = a;
            if (a % w < xmin) xmin = a % w;
            if (a % w > xmax) xmax = a % w;
            if (top / w < ymin) ymin = top / w;
            if (top / w > ymax) ymax = top / w;
            last = a;
        }
        for (int i = 0; i < w*h; i++) {
            if (grid[i].reverse || (grid[i].ch && grid[i].ch != ' ')) {
                if (++lit[i] > most) most = lit[i];
                if (++run[i] > longest) longest = run[i];
            } else run[i] = 0;
        }
    }
    printf("%dx%d %s: busiest cell %.2f%%, longest %d seconds\n",
           w, h, busy ? "busy" : "quiet", 100.0 * most / SECONDS, longest);
    check("all blocks in bounds and disjoint", bounded);
    check("complete rotating headings and labels", headings);
    check("only rigid steps within each arrangement", rigid);
    check("walk spans both margins", xmin == 1 && xmax == w - (w == 80 ? 74 : w == 170 ? 146 : 196) - 1 &&
          ymin == 0 && ymax == h - (h == 25 ? 21 : h == 48 ? 43 : 75));
    check("every cell goes dark within ten minutes", most > 0 && most < SECONDS && longest <= 600);
    free(grid);
    free(lit);
    free(run);
}

/* panel_text places the reading's value in a column starting at out[20].
 * The source range is clamped to the buffer, but that alone only bounds the
 * read: with a short label the copy still had to be clamped to the room left
 * after the pad, or its destination ran past the end of out. A canary after
 * the array catches any such write, and every out must stay terminated. */
typedef struct { char out[HH_PANEL_CHARS + 20]; char canary[16]; } panel_buf;

static int canary_ok(const panel_buf *b) {
    for (size_t i = 0; i < sizeof b->canary; i++)
        if ((unsigned char)b->canary[i] != 0x5A) return 0;
    return 1;
}

static int terminated_in(const char *s, size_t cap) {
    for (size_t i = 0; i < cap; i++)
        if (!s[i]) return 1;
    return 0;
}

static void panel_bounds(void) {
    panel_buf buf;
    char line[HH_PANEL_CHARS];

    /* A short label ("up", the smallest in the table) with a value that
     * fills the whole source line. */
    memset(line, 'v', sizeof line - 1);
    line[sizeof line - 1] = 0;
    memcpy(line, "up ", 3);
    memset(buf.canary, 0x5A, sizeof buf.canary);
    memset(buf.out, 0, sizeof buf.out);
    int label = panel_text(buf.out, line, 0, 0, 200);
    check("panel: short label still places its value", label == 18);
    check("panel: moved value never crosses the buffer end",
          canary_ok(&buf) && terminated_in(buf.out, sizeof buf.out));
    check("panel: label pad stays in its own columns", buf.out[0] == ' ' && buf.out[1] == ' ' &&
          buf.out[18] == ':');

    /* The widest label in the table leaves the least source room. */
    memset(line, 'w', sizeof line - 1);
    line[sizeof line - 1] = 0;
    memcpy(line, "network storage ", 16);
    memset(buf.canary, 0x5A, sizeof buf.canary);
    memset(buf.out, 0, sizeof buf.out);
    label = panel_text(buf.out, line, 0, 0, 200);
    check("panel: long label keeps its pad and colon", label == 18 && buf.out[18] == ':');
    check("panel: long label's value never crosses the buffer end",
          canary_ok(&buf) && terminated_in(buf.out, sizeof buf.out));

    /* A reading longer than the panel line: the copy and the value move must
     * both stay inside out and leave it terminated. */
    char big[HH_PANEL_CHARS + 200];
    memset(big, 'x', sizeof big - 1);
    big[sizeof big - 1] = 0;
    memcpy(big, "up ", 3);
    memset(buf.canary, 0x5A, sizeof buf.canary);
    memset(buf.out, 0, sizeof buf.out);
    label = panel_text(buf.out, big, 0, 0, 200);
    check("panel: an over-long reading is truncated, never overrun",
          label == 18 && canary_ok(&buf) && terminated_in(buf.out, sizeof buf.out));
}

/* Feed optional fields through the real parser. A missing model list must
 * not pull the heartbeat up, or an alarm push the RAM value sideways. */
static void refresh(void) {
    int w = 170, h = 48;
    cell *grid = calloc(w*h, sizeof *grid);
    hive_snapshot snap = {.host = "dell", .ok = 1, .read_at = time(NULL)};
    const char *jobs = "[{\"repo\":\"my-repo\",\"status\":\"running\",\"description\":\"SECRET\"}]";
    const char *agents[] = {
        "{\"agents\":[{\"host\":\"dell\",\"status\":\"online\",\"last_heartbeat\":42,\"models\":[\"m3\"]}]}",
        "{\"agents\":[{\"host\":\"dell\",\"status\":\"online\",\"last_heartbeat\":59}]}"
    };
    const char *hosts[] = {
        "{\"hosts\":[{\"host\":\"dell\",\"ram_gb\":64,\"ram_used_pct\":50,\"load_1min\":3}]}",
        "{\"hosts\":[{\"host\":\"dell\",\"ram_gb\":64,\"ram_used_pct\":95}]}"
    };
    hive_bus_parse_jobs(&snap, jobs, strlen(jobs));
    hh_fields f;
    panel_order work = {0}, mach = {0};
    int beat = 0, ram = 0;
    for (int i = 0; i < 2; i++) {
        hive_bus_parse_host(&snap, hosts[i], strlen(hosts[i]), agents[i], strlen(agents[i]));
        hive_display_fields(&f, &snap, i, HH_PALETTE_MONO);
        strcpy(f.clock, "2026-02-02 14:15:16");
        pin_rows(&work, f.work, f.work_ink, &f.nwork);
        pin_rows(&mach, f.mach, f.mach_ink, &f.nmach);
        compose(grid, w, h, &f);
        if (!i) {
            beat = FIND("heartbeat");
            ram = FIND("ram");
            check("no description, fake ID or absent CPU metrics",
                  FIND("my-repo") >= 0 && FIND("SECRET") < 0 && FIND("myrepo") < 0 && FIND("-1") < 0);
        } else {
            check("other readings stay in place as fields vanish or trip alarms",
                  beat >= 0 && FIND("heartbeat") == beat && ram >= 0 && FIND("ram") == ram &&
                  FIND("models") < 0 && FIND("! ram") >= 0);
            f.t = 75;
            compose(grid, w, h, &f);
            check("panel labels rotate too", FIND("HEARTBEAT") >= 0 && FIND("! RAM") >= 0);
        }
    }
    free(grid);
}

int main(void) {
    panel_bounds();
    refresh();
    const int sizes[][2] = {{80,25}, {170,48}, {320,90}};
    for (int i = 0; i < 3; i++) {
        int w = sizes[i][0], h = sizes[i][1];
        run(w, h);
        coverage(w, h, 0);
        coverage(w, h, 1);
    }
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
