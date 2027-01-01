/* SPDX-License-Identifier: Apache-2.0 */
/* test_hive_bus.c - the hive data screen's parse of the bus documents.
 *
 * No network: the two GET responses are fixture strings, the same shape the
 * bus documents have. Covers the field extraction, the host filter, the
 * recent outcomes, a malformed document (never a crash), and the
 * rule that a job description is never copied anywhere.
 *
 * Run by meson ('hive-bus-parse').
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include "hive_bus.h"

static int failed, checks;
static void check(const char *name, int ok) {
    checks++;
    if (ok) printf("  PASS: %s\n", name);
    else { printf("  FAIL: %s\n", name); failed++; }
}

/* The fixture is a jobs document with two running jobs on this host, one on
 * another host, one done and one failed, plus a description that must never
 * be shown. */
static const char *JOBS =
    "{\"jobs\":["
    "{\"id\":\"01a28fad-1111\",\"repo\":\"ncz-screensavers\",\"branch\":\"wt/la-a\","
    "\"model\":\"deepseek\",\"status\":\"running\",\"host\":\"workshop-a\","
    "\"elapsed_s\":95,\"description\":\"SECRET free text never shown\"},"
    "{\"id\":\"01a28fbc-2222\",\"repo\":\"sample-dispatcher\",\"branch\":\"wt/la-b\","
    "\"model\":\"deepseek\",\"status\":\"running\",\"host\":\"workshop-a\","
    "\"elapsed_s\":600,\"description\":\"another description\"},"
    "{\"id\":\"01a28fc1-3333\",\"repo\":\"hive-bus\",\"branch\":\"main\","
    "\"model\":\"deepseek\",\"status\":\"running\",\"host\":\"other-host\","
    "\"elapsed_s\":10},"
    "{\"id\":\"01a28ab0-4444\",\"repo\":\"ncz-screensavers\",\"branch\":\"wt/la-fix\","
    "\"model\":\"deepseek\",\"status\":\"done\",\"host\":\"workshop-a\"},"
    "{\"id\":\"01a28aa1-5555\",\"repo\":\"hive-bus\",\"branch\":\"main\","
    "\"model\":\"deepseek\",\"status\":\"failed\",\"host\":\"workshop-a\"}"
    "]}";

static const char *AGENTS =
    "{\"agents\":[{\"name\":\"workshop-a\",\"status\":\"active\"},"
    "{\"name\":\"workshop-b\",\"status\":\"online\"},"
    "{\"name\":\"workshop-c\",\"status\":\"idle\"}]}";

/* A one-shot-per-request bus: each status filter has its own rows, and the
 * unfiltered list is deliberately out of date. */
#define ROW(id, st, host) "{\"id\":\"" id "\",\"status\":\"" st "\",\"host\":\"" host "\"}"
static void serve(int fd) {
    for (;;) {
        int c = accept(fd, NULL, NULL);
        if (c < 0) continue;
        char req[1024];
        ssize_t n = read(c, req, sizeof req - 1);
        req[n > 0 ? n : 0] = 0;
        const char *body = "{\"jobs\":[]}";
        if (strstr(req, "status=claimed"))
            body = "{\"jobs\":[" ROW("aaaa0001", "claimed", "mine") "," ROW("aaaa0002", "claimed", "other") "]}";
        else if (strstr(req, "status=running"))
            body = "{\"jobs\":[" ROW("bbbb0001", "running", "mine") "]}";
        else if (strstr(req, "status=queued"))
            body = "{\"jobs\":[" ROW("cccc0001", "queued", "") "," ROW("cccc0002", "queued", "") ","
                   ROW("cccc0003", "queued", "") "]}";
        else if (strstr(req, "/v1/jobs "))
            body = "{\"jobs\":[" ROW("dddd0001", "done", "mine") "," ROW("aaaa0001", "claimed", "mine") "]}";
        else if (strstr(req, "/v1/agents"))
            body = "{\"agents\":[]}";
        dprintf(c, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s",
                strlen(body), body);
        close(c);
    }
}

static void check_fetch(void) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t len = sizeof a;
    if (fd < 0 || bind(fd, (struct sockaddr *)&a, sizeof a) || listen(fd, 8) ||
        getsockname(fd, (struct sockaddr *)&a, &len)) {
        check("fetch: local server starts", 0);
        return;
    }
    pid_t child = fork();
    if (child == -1) {
        check("fetch: fork succeeded", 0);
        close(fd);
        return;
    }
    if (child == 0) { serve(fd); _exit(0); }
    close(fd);
    char url[64];
    snprintf(url, sizeof url, "http://127.0.0.1:%d", ntohs(a.sin_port));
    hive_snapshot snap;
    memset(&snap, 0, sizeof snap);
    snprintf(snap.host, sizeof snap.host, "%s", "mine");
    int rc = hive_bus_fetch(url, &snap);
    check("fetch: succeeds", rc == 0 && snap.ok);
    check("fetch: counts come from the status filters", snap.claimed == 3 && snap.queued == 3);
    check("fetch: this host's rows, each once", snap.njobs == 2 && snap.jobs_total == 2);
    check("fetch: the other hosts' rows, each once", snap.nothers == 1);
    check("fetch: the unfiltered list feeds the finished table", snap.nevents == 1);
    kill(child, SIGTERM);
    if (waitpid(child, NULL, WNOHANG) == 0) {
        kill(child, SIGKILL);
        waitpid(child, NULL, 0);
    }
}

static const hh_seat *seat(const hive_snapshot *s, const char *key) {
    for (int i = 0; i < s->nseats; i++)
        if (!strcmp(s->seats[i].key, key)) return &s->seats[i];
    return NULL;
}

/* Seats come from the jobs that name one and from the agents document. */
static void check_seats(void) {
#define JOB(id, st, model, runtime, provider, by) \
    "{\"id\":\"" id "\",\"status\":\"" st "\",\"claimed_model\":\"" model "\"," \
    "\"claimed_runtime\":\"" runtime "\",\"claimed_provider\":\"" provider "\"," \
    "\"claimed_by\":\"urn:agent:" by "\",\"description\":\"SECRET\"}"
    const char *jobs = "{\"jobs\":["
        JOB("01a2b001-aaaa", "claimed", "muse-spark", "cli:muse-code", "muse-code", "zeroclaw:lab:1") ","
        JOB("01a2b002-bbbb", "running", "muse-wonder", "cli:muse-code", "muse-code", "zeroclaw:annex:2") ","
        JOB("01a2b003-cccc", "claimed", "DeepSeek Flash Fast", "freebuff-worker", "freebuff",
            "freebuff-worker:annex:3") ","
        JOB("01a2b004-dddd", "claimed", "m3", "zoder:coder", "custom.coder", "zeroclaw:lab:4") ","
        JOB("01a2b005-eeee", "done", "grok-build", "cli:grok", "grok", "zeroclaw:lab:5") ","
        JOB("01a2b006-ffff", "queued", "", "", "", "") "]}";
    const char *agents = "{\"agents\":["
        "{\"kind\":\"codex\",\"host\":\"lab\",\"status\":\"online\",\"model\":\"gpt-b\","
        "\"metadata\":{\"_models\":[\"gpt-b\"],\"current_job\":null}},"
        "{\"kind\":\"codex\",\"host\":\"lab\",\"status\":\"online\","
        "\"metadata\":{\"_models\":[\"gpt-a\"],\"current_job\":null,\"draining\":true}},"
        "{\"kind\":\"grok\",\"host\":\"nas\",\"status\":\"online\",\"model\":\"grok\","
        "\"metadata\":{\"seat\":\"grok\",\"models\":\"grok-9\",\"state\":\"available\"}},"
        "{\"kind\":\"muse-code-quota\",\"host\":\"nas\",\"status\":\"online\","
        "\"metadata\":{\"seat\":\"muse-code-quota\",\"state\":\"cooling\"}},"
        "{\"kind\":\"agy\",\"host\":\"annex\",\"status\":\"online\","
        "\"metadata\":{\"seat\":\"agy\",\"state\":\"idle\",\"current_task\":\"FB1759\"}},"
        "{\"kind\":\"seat\",\"host\":\"nas\",\"status\":\"offline\","
        "\"metadata\":{\"seat\":\"hanzo\",\"state\":\"idle\"}},"
        "{\"kind\":\"seat\",\"host\":\"nas\",\"status\":\"online\",\"model\":\"auto\","
        "\"metadata\":{\"seat\":\"Neon\",\"state\":\"idle\",\"last_model\":\"neon-1\"}},"
        "{\"kind\":\"seat\",\"host\":\"nas\",\"status\":\"online\","
        "\"metadata\":{\"seat\":\"alpha\",\"allowance_state\":\"exhausted\"}},"
        "{\"kind\":\"zeroclaw\",\"host\":\"lab\",\"status\":\"online\","
        "\"metadata\":{\"current_job\":\"01a2b004-dddd\"}}]}";
    hive_snapshot s;
    memset(&s, 0, sizeof s);
    snprintf(s.host, sizeof s.host, "lab");
    unsetenv(HIVE_BUS_SEATS_ENV);
    check("seats: jobs parse", hive_bus_parse_jobs(&s, jobs, strlen(jobs)) == 6);
    hive_bus_parse_seats(&s, agents, strlen(agents));
    static const char *const order[] = {"freebuff", "codex", "agy", "grok", "muse-code",
                                        "hanzo", "alpha", "neon"};
    int ordered = s.nseats == 8;
    for (int i = 0; ordered && i < 8; i++) ordered = !strcmp(s.seats[i].key, order[i]);
    check("seats: the expected ones first, the rest by name, workers left out", ordered);
    const hh_seat *x = seat(&s, "freebuff");
    check("seats: a job alone puts Freebuff in use, with host, job and model",
          x && x->state == HH_SEAT_IN_USE && x->jobs == 1 && !strcmp(x->job, "01a2b003") &&
          !strcmp(x->host, "annex") && !strcmp(x->model, "DeepSeek Flash Fast"));
    x = seat(&s, "muse-code");
    check("seats: two jobs counted, the newest shown, over the sampler's own state",
          x && x->state == HH_SEAT_IN_USE && x->jobs == 2 && !strcmp(x->job, "01a2b002") &&
          !strcmp(x->host, "annex") && !strcmp(x->model, "muse-wonder") && !x->note[0]);
    x = seat(&s, "codex");
    check("seats: two idle sessions make one seat with both models in name order",
          x && x->state == HH_SEAT_IDLE && !x->jobs && !x->job[0] && !strcmp(x->host, "lab") &&
          !strcmp(x->model, "gpt-a, gpt-b"));
    x = seat(&s, "agy");
    check("seats: a task in the heartbeat is use", x && x->state == HH_SEAT_IN_USE &&
          x->jobs == 1 && !strcmp(x->job, "FB1759") && !strcmp(x->host, "annex"));
    x = seat(&s, "grok");
    check("seats: a finished job leaves the seat idle with its model",
          x && x->state == HH_SEAT_IDLE && !x->jobs && !strcmp(x->model, "grok-9") &&
          !strcmp(x->host, "nas"));
    x = seat(&s, "hanzo");
    check("seats: an agent that is not online is offline",
          x && x->state == HH_SEAT_OFFLINE && !x->host[0] && !x->model[0]);
    x = seat(&s, "neon");
    check("seats: an unlisted seat is shown under its own name",
          x && x->state == HH_SEAT_IDLE && !strcmp(x->model, "neon-1"));
    x = seat(&s, "alpha");
    check("seats: a spent allowance holds the seat",
          x && x->state == HH_SEAT_HELD && !strcmp(x->note, "spent"));
    hh_fields f;
    hive_display_fields(&f, &s, 0, HH_PALETTE_MONO);
    check("seats: carried to the screen", f.nseats == 8 && !strcmp(f.seats[0].key, "freebuff") &&
          f.seats[0].state == HH_SEAT_IN_USE);

    /* The worker as its own heartbeat describes it, with no job row. */
    const char *worker[] = {
        "{\"agents\":[{\"kind\":\"freebuff-worker\",\"host\":\"annex\",\"status\":\"online\","
        "\"model\":\"freebuff-worker\",\"metadata\":{\"session_state\":\"idle\",\"current_job\":null}}]}",
        "{\"agents\":[{\"kind\":\"freebuff-worker\",\"host\":\"annex\",\"status\":\"online\","
        "\"metadata\":{\"session_state\":\"idle\","
        "\"current_job\":\"01a2c001-7206-b375-4ee2636921c8\"}}]}",
        "{\"agents\":[{\"kind\":\"freebuff-worker\",\"host\":\"annex\",\"status\":\"online\","
        "\"metadata\":{\"session_state\":\"busy\",\"current_job\":{\"job_id\":\"01a2c002-1\"}}},"
        "{\"kind\":\"codex\",\"host\":\"lab\",\"status\":\"online\",\"model\":\"gpt-a\","
        "\"metadata\":{\"current_job\":\"01a2c003-1\",\"_models\":[\"gpt-a\"]}},"
        "{\"kind\":\"codex\",\"host\":\"den\",\"status\":\"online\",\"model\":\"gpt-b\","
        "\"metadata\":{\"current_job\":\"01a2c004-1\",\"_models\":[\"gpt-b\"]}}]}",
        "{\"agents\":[{\"kind\":\"freebuff-worker\",\"host\":\"annex\",\"status\":\"stale\","
        "\"metadata\":{\"session_state\":\"idle\"}}]}",
        "{\"agents\":[]}",
    };
    int idle = 0, job = 0, object = 0, stopped = 1;
    for (int i = 0; i < 5; i++) {
        memset(&s, 0, sizeof s);
        hive_bus_parse_seats(&s, worker[i], strlen(worker[i]));
        x = seat(&s, "freebuff");
        if (!x || s.nseats != 6 || strcmp(s.seats[0].key, "freebuff")) { stopped = 0; continue; }
        if (i == 0) idle = x->state == HH_SEAT_IDLE && !strcmp(x->host, "annex") && !x->model[0];
        if (i == 1) job = x->state == HH_SEAT_IN_USE && x->jobs == 1 && !strcmp(x->job, "01a2c001");
        if (i == 2) {
            const hh_seat *c = seat(&s, "codex");
            object = x->state == HH_SEAT_IN_USE && !strcmp(x->job, "01a2c002") &&
                     c->state == HH_SEAT_IN_USE && c->jobs == 2 && !strcmp(c->job, "01a2c003") &&
                     !strcmp(c->host, "lab") && !strcmp(c->model, "gpt-a");
        }
        if (i >= 3) stopped &= x->state == HH_SEAT_OFFLINE && !x->job[0] && !x->host[0];
    }
    check("seats: Freebuff idle, from its own heartbeat", idle);
    check("seats: Freebuff working, with the job in its heartbeat", job);
    check("seats: a job object and two busy sessions of one seat", object);
    check("seats: Freebuff stays listed as offline when stale or gone", stopped);

    memset(&s, 0, sizeof s);
    hive_bus_parse_seats(&s, "not json", 8);
    check("seats: a malformed document lists the expected seats as offline",
          s.nseats == 6 && s.seats[5].state == HH_SEAT_OFFLINE);
    setenv(HIVE_BUS_SEATS_ENV, "", 1);
    memset(&s, 0, sizeof s);
    hive_bus_parse_seats(&s, worker[0], strlen(worker[0]));
    check("seats: an empty list shows only what the bus reports",
          s.nseats == 1 && !strcmp(s.seats[0].key, "freebuff"));
    setenv(HIVE_BUS_SEATS_ENV, "grok,,Bad Name,grok,a-seat-name-too-long,freebuff", 1);
    memset(&s, 0, sizeof s);
    hive_bus_parse_seats(&s, worker[0], strlen(worker[0]));
    check("seats: a site list sets the order and drops bad or repeated names",
          s.nseats == 2 && !strcmp(s.seats[0].key, "grok") &&
          s.seats[0].state == HH_SEAT_OFFLINE && s.seats[1].state == HH_SEAT_IDLE);
    unsetenv(HIVE_BUS_SEATS_ENV);
    char many[4096];
    int o = snprintf(many, sizeof many, "{\"agents\":[");
    for (int i = 0; i < 2 * HH_SEATS; i++)
        o += snprintf(many + o, sizeof many - (size_t)o,
                      "%s{\"kind\":\"seat\",\"status\":\"online\",\"metadata\":{\"seat\":\"s%02d\"}}",
                      i ? "," : "", i);
    snprintf(many + o, sizeof many - (size_t)o, "]}");
    memset(&s, 0, sizeof s);
    hive_bus_parse_seats(&s, many, strlen(many));
    check("seats: the list is bounded", s.nseats == HH_SEATS);
#undef JOB
}

int main(void) {
    hive_snapshot s;
    memset(&s, 0, sizeof s);
    snprintf(s.host, sizeof s.host, "%s", "workshop-a");

    int n = hive_bus_parse_jobs(&s, JOBS, strlen(JOBS));
    check("jobs parse count", n == 5);
    check("two running jobs on this host", s.njobs == 2);
    check("job 1 fields", !strcmp(s.jobs[0].short_id, "01a28fad") &&
                          !strcmp(s.jobs[0].repo, "ncz-screensavers") &&
                          !strcmp(s.jobs[0].branch, "wt/la-a") &&
                          !strcmp(s.jobs[0].model, "deepseek") &&
                          s.jobs[0].elapsed_s == 95);
    check("job 2 fields", !strcmp(s.jobs[1].short_id, "01a28fbc") &&
                          s.jobs[1].elapsed_s == 600);
    int other_host = 0;
    for (int i = 0; i < s.njobs; i++)
        if (!strcmp(s.jobs[i].short_id, "01a28fc1")) other_host = 1;
    check("other host job not listed", !other_host);
    check("other host's job is listed apart, with its host", s.nothers == 1 &&
          !strcmp(s.others[0].short_id, "01a28fc1") && !strcmp(s.others[0].host, "other-host") &&
          !s.others[0].local && s.jobs[0].local);
    check("completions counted", s.completed == 2);
    check("events: one done one failed", s.nevents == 2);
    int has_done = 0, has_fail = 0;
    for (int i = 0; i < s.nevents; i++) {
        if (!strcmp(s.events[i].status, "done")) has_done = 1;
        if (!strcmp(s.events[i].status, "failed")) has_fail = 1;
    }
    check("event statuses", has_done && has_fail);
    check("events carry host and model", !strcmp(s.events[0].host, "workshop-a") &&
          !strcmp(s.events[0].model, "deepseek") && s.events[0].local);

    /* A description must not appear in any string the screen can show. */
    int shown = 0;
    for (int i = 0; i < s.njobs; i++) {
        if (strstr(s.jobs[i].repo, "SECRET") || strstr(s.jobs[i].branch, "SECRET") ||
            strstr(s.jobs[i].model, "SECRET") || strstr(s.jobs[i].status, "SECRET"))
            shown = 1;
    }
    for (int i = 0; i < s.nevents; i++)
        if (strstr(s.events[i].repo, "SECRET") || strstr(s.events[i].branch, "SECRET"))
            shown = 1;
    check("no description reaches the screen", !shown);

    hh_fields fields;
    s.read_at = time(NULL);
    hive_display_fields(&fields, &s, 0, HH_PALETTE_MONO);
    check("finished rows carry both short IDs", fields.ndone == 2 &&
          !strcmp(fields.done[0].short_id, "01a28ab0") &&
          !strcmp(fields.done[1].short_id, "01a28aa1"));

    hh_layout layout;
    int complete = 0, failure = 0;
    hh_layout_build(&layout, &fields, 1920, 1080);
    for (int i = 0; i < layout.n; i++) {
        const hh_block *b = &layout.b[i];
        for (int k = 0; k < b->line_count; k++) {
            const char *row = b->lines[k];
            shown |= strstr(row, "SECRET") != NULL;
            if (b->q != HH_Q_DONE) continue;
            complete |= strstr(row, "+ done") && strstr(row, "01a28ab0") &&
                        strstr(row, "ncz-screensavers") && strstr(row, "wt/la-fix");
            failure |= strstr(row, "! FAILED") && strstr(row, "01a28aa1") &&
                       strstr(row, "hive-bus") && strstr(row, "main");
        }
    }
    check("finished table covers former ticker fields without descriptions", complete && failure && !shown);

    int a = hive_bus_parse_agents(&s, AGENTS, strlen(AGENTS));
    check("agents parse count", a == 3);
    check("three online hosts", s.hosts_online == 3);

    /* Malformed documents fail cleanly, no crash, and leave the error set. */
    hive_snapshot bad;
    memset(&bad, 0, sizeof bad);
    const char truncated[] = "{\"jobs\":[{\"id\":";
    int r = hive_bus_parse_jobs(&bad, truncated, sizeof truncated - 1);
    check("truncated jobs document reports an error", r < 0);
    check("error text set", bad.last_error[0] != 0);
    memset(&bad, 0, sizeof bad);
    r = hive_bus_parse_agents(&bad, "not json at all", 15);
    check("garbage agents document reports an error", r < 0);

    /* No URL configured is a clean "no bus configured", not a dial. */
    memset(&bad, 0, sizeof bad);
    int rc = hive_bus_fetch(NULL, &bad);
    check("no URL: fetch reports not-configured", rc == 2);
    check("no URL: message", strstr(bad.last_error, "no bus configured") != NULL);

    /* A refused port fails on the read, not on the stack. */
    memset(&bad, 0, sizeof bad);
    rc = hive_bus_fetch("http://127.0.0.1:1", &bad);
    check("dead bus: fetch fails cleanly", rc < 0);
    check("dead bus: error set", bad.last_error[0] != 0);
    check("dead bus: still no jobs", bad.njobs == 0);

    const char *malformed[] = {
        "{\"jobs\":[}]}",
        "{\"jobs\":null}",
        "{\"jobs\":[{\"id\":5,}]}",
        "{\"jobs\":[]} trailing",
    };
    for (size_t i = 0; i < sizeof malformed / sizeof malformed[0]; i++)
        check("invalid jobs JSON rejected",
              hive_bus_parse_jobs(&bad, malformed[i], strlen(malformed[i])) < 0);
    const char *scalars = "{\"jobs\":[1,2,3]}";
    check("non-object jobs are rejected",
          hive_bus_parse_jobs(&bad, scalars, strlen(scalars)) < 0 &&
          strstr(bad.last_error, "expected object") != NULL);
    const char *escaped =
        "[{\"ignored\":{\"\\u0041\":[\"\\u0030\",\"\\n\",\"\\\"\"]},"
        "\"status\":\"running\",\"host\":\"workshop-a\",\"repo\":\"\\u0041\"}]";
    hive_snapshot skipped = {0};
    snprintf(skipped.host, sizeof skipped.host, "workshop-a");
    check("skipping escaped keys and values decodes the subsequent fields",
          hive_bus_parse_jobs(&skipped, escaped, strlen(escaped)) == 1 &&
          skipped.njobs == 1 && !strcmp(skipped.jobs[0].repo, "A"));
    const char *bad_escape = "[{\"ignored\":\"\\u00xx\"}]";
    check("zero-capacity skip validates unicode escapes",
          hive_bus_parse_jobs(&skipped, bad_escape, strlen(bad_escape)) < 0);

    const char *queued = "[{\"id\":\"q\",\"status\":\"queued\"},"
                         "{\"id\":\"r\",\"status\":\"running\"}]";
    memset(&bad, 0, sizeof bad);
    check("queue and unassigned jobs stay out of local rows",
          hive_bus_parse_jobs(&bad, queued, strlen(queued)) == 2 &&
          bad.queued == 1 && bad.claimed == 1 && bad.jobs_total == 0 && bad.njobs == 0);
    s.read_at = time(NULL);
    s.ok = 1;
    snprintf(s.last_error, sizeof s.last_error, "jobs unreachable");
    hive_bus_poll_result(&s, -1);
    hive_display_fields(&fields, &s, 1.0, HH_PALETTE_MONO);
    check("one failed poll keeps the screen as it was",
          !s.ok && s.failures == 1 && !fields.stale && !fields.bus_status[0] &&
          fields.stale_age_s >= 0 && fields.njobs == 2);
    hive_bus_poll_result(&s, -1);
    hive_display_fields(&fields, &s, 1.0, HH_PALETTE_MONO);
    check("outage retains jobs and marks snapshot stale",
          s.failures == HIVE_BUS_STALE_POLLS && fields.stale && fields.stale_age_s >= 0 &&
          fields.njobs == 2 && !strcmp(fields.bus_status, "jobs unreachable"));
    hive_bus_poll_result(&s, 0);
    hive_display_fields(&fields, &s, 1.0, HH_PALETTE_MONO);
    check("a good poll clears the count", s.ok && !s.failures && !fields.stale);
    hive_bus_poll_result(&s, -1);
    hive_display_fields(&fields, &s, 1.0, HH_PALETTE_MONO);
    check("the next single failure is again not an outage", s.failures == 1 && !fields.stale);
    hive_bus_poll_result(&s, -1);
    hive_display_fields(&fields, &bad, 2.0, HH_PALETTE_MONO);
    check("first failed read has no freshness age", fields.stale && fields.stale_age_s == -1);

    /* The shape the live bus actually sends: the host is inside claimed_by,
     * the branch is head_branch, the model is claimed_model, and the agent
     * list holds many records per host. */
    const char *live =
        "{\"jobs\":[{\"id\":\"01a29e37-fe1d\",\"repo\":\"ncz-screensavers\","
        "\"head_branch\":\"wt/la-c\",\"base_branch\":\"main\",\"claimed_model\":\"m3\","
        "\"status\":\"claimed\","
        "\"claimed_by\":\"urn:agent:zeroclaw:workshop-a:2e53a26f-d060-4dce-ae99-7e38e8c59abc\"}]}";
    hive_snapshot lv;
    memset(&lv, 0, sizeof lv);
    snprintf(lv.host, sizeof lv.host, "%s", "workshop-a");
    check("live shape parses", hive_bus_parse_jobs(&lv, live, strlen(live)) == 1);
    check("live job is attributed to this host", lv.njobs == 1 && lv.jobs_total == 1);
    check("live branch and model",
          lv.njobs == 1 && !strcmp(lv.jobs[0].branch, "wt/la-c") &&
          !strcmp(lv.jobs[0].model, "m3"));
    const char *epoch =
        "[{\"id\":\"e\",\"status\":\"claimed\",\"claimed_at\":1000000000.52,"
        "\"claimed_by\":\"urn:agent:zeroclaw:workshop-a:x\"}]";
    hive_snapshot ep;
    memset(&ep, 0, sizeof ep);
    snprintf(ep.host, sizeof ep.host, "%s", "workshop-a");
    check("epoch timestamps give an elapsed time",
          hive_bus_parse_jobs(&ep, epoch, strlen(epoch)) == 1 && ep.njobs == 1 &&
          ep.jobs[0].elapsed_s > 100000000);
    /* Finished rows: newest first, a slightly fast bus clock still counts as
     * now, and canceled is its own outcome. */
    char fin[512];
    long wall = (long)time(NULL);
    snprintf(fin, sizeof fin,
             "[{\"id\":\"old\",\"status\":\"done\",\"ended_at\":%ld.5},"
             "{\"id\":\"far\",\"status\":\"done\",\"ended_at\":%ld},"
             "{\"id\":\"new\",\"status\":\"cancelled\",\"ended_at\":%ld.25,"
             "\"claimed_by\":\"urn:agent:zeroclaw:lab:x\"}]", wall - 300, wall + 86400, wall + 5);
    memset(&ep, 0, sizeof ep);
    check("finished rows parse", hive_bus_parse_jobs(&ep, fin, strlen(fin)) == 3);
    check("finished rows are newest first",
          !strcmp(ep.events[0].short_id, "new") && ep.events[0].ended_ago_s == 0 &&
          !strcmp(ep.events[1].short_id, "old") && ep.events[2].ended_ago_s == -1);
    check("canceled is not failed", !strcmp(ep.events[0].status, "canceled") &&
          !strcmp(ep.events[0].host, "lab"));
    ep.read_at = wall - 60;
    ep.ok = 1;
    hive_display_fields(&fields, &ep, 1.0, HH_PALETTE_MONO);
    check("finished ages keep counting between reads",
          fields.ndone == 3 && fields.done[1].ended_ago_s >= 360 && fields.done[2].ended_ago_s == -1);
    const char *hosts =
        "{\"hosts\":[{\"host\":\"workshop-a\",\"kernel\":\"7.4.0\",\"arch\":\"x86_64\","
        "\"ram_gb\":40,\"ram_used_pct\":25,\"load_1min\":1.5,\"load_5min\":1,\"cpu_used_pct\":3,"
        "\"gpus_runtime\":[{\"name\":\"NVIDIA GeForce RTX 2060\",\"util_pct\":7,"
        "\"mem_used_mib\":2,\"mem_total_mib\":6144,\"temp_c\":39}],"
        "\"volumes\":[{\"mount\":\"/\",\"free_gb\":10,\"used_pct\":91,\"total_gb\":100},"
        "{\"mount\":\"/srv/ncz-work\",\"free_gb\":500,\"used_pct\":40,\"total_gb\":900},"
        "{\"mount\":\"/mnt/tank/git\",\"free_gb\":3400,\"used_pct\":3}],"
        "\"metadata\":{\"plugins\":{\"onboard\":{\"data\":{\"network\":{\"active\":{"
        "\"name\":\"eth0\",\"ipv4\":[\"192.0.2.9\"],\"speed_mbps\":2500,\"state\":\"up\","
        "\"duplex\":\"full\",\"class\":\"wired\"}}}}}},"
        "\"uptime_sec\":90061}]}";
    const char *workers =
        "{\"agents\":[{\"host\":\"workshop-a\",\"kind\":\"zeroclaw\",\"status\":\"online\","
        "\"models\":[\"m3\"],\"last_heartbeat\":1000,\"metadata\":{\"gate_reason\":\"idle\","
        "\"current_job\":null,\"draining\":true,"
        "\"slots\":{\"model\":{\"used\":1,\"target\":16},\"verify\":{\"used\":0,\"target\":4}}}}]}";
    /* the screen knows network storage by filesystem type, never by name */
    FILE *mounts = fopen("test-mounts", "w");
    fputs("/dev/sda1 / ext4 rw 0 0\n"
          "/dev/sdb1 /srv/ncz-work ext4 rw 0 0\n"
          "filer:/export/git /mnt/tank/git nfs4 rw 0 0\n", mounts);
    fclose(mounts);
    setenv("NCZ_HIVE_MOUNTS", "test-mounts", 1);
    hive_snapshot hs;
    memset(&hs, 0, sizeof hs);
    snprintf(hs.host, sizeof hs.host, "%s", "workshop-a");
    hive_bus_parse_host(&hs, hosts, strlen(hosts), workers, strlen(workers));
    char all[2048] = "";
    for (int i = 0; i < hs.nwork; i++) { strcat(all, hs.work[i]); strcat(all, "\n"); }
    for (int i = 0; i < hs.nmach; i++) { strcat(all, hs.mach[i]); strcat(all, "\n"); }
    check("panel: workers and slots", strstr(all, "workers 1 online, 0 on a job") &&
          strstr(all, "model slots 1 of 16  verify 0 of 4") && strstr(all, "! draining"));
    check("panel: machine", strstr(all, "ram 10 of 40 GB") && strstr(all, "gpu RTX 2060 7%") &&
          strstr(all, "! / 10 of 100 GB free 91%") &&
          strstr(all, "/srv/ncz-work 500 of 900 GB free 40%") && strstr(all, "network storage filer 3400 GB free") &&
          !strstr(all, "/mnt/tank") && strstr(all, "up 1d 1h 1m") && strstr(all, "net eth0 192.0.2.9") &&
          strstr(all, "link 2500 Mb/s full wired"));
    const char *hot =
        "{\"hosts\":[{\"host\":\"workshop-a\",\"cpu_threads\":4,\"ram_gb\":16,"
        "\"ram_used_pct\":97,\"load_1min\":9.5,\"load_5min\":8,\"cpu_used_pct\":100,"
        "\"gpus_runtime\":[{\"name\":\"g\",\"util_pct\":99,\"mem_used_mib\":6100,"
        "\"mem_total_mib\":6144,\"temp_c\":91}],"
        "\"metadata\":{\"plugins\":{\"thermal\":{\"data\":{\"cpu_c\":96,\"nvme_c\":40,"
        "\"level\":\"ok\",\"throttle\":{\"events_since_last\":12}}}}}}]}";
    hive_bus_parse_host(&hs, hot, strlen(hot), "{\"agents\":[]}", 13);
    int red = 0;
    for (int i = 0; i < hs.nmach; i++) red += hs.mach_ink[i] == HH_INK_FAIL;
    check("panel: pegged cpu, memory and heat are critical", red == 5);
    const char *compiling =
        "{\"hosts\":[{\"host\":\"workshop-a\",\"cpu_threads\":4,\"load_1min\":6,"
        "\"load_5min\":5,\"cpu_used_pct\":100}]}";
    hive_bus_parse_host(&hs, compiling, strlen(compiling), "{\"agents\":[]}", 13);
    red = 0;
    for (int i = 0; i < hs.nmach; i++) red += hs.mach_ink[i] == HH_INK_FAIL;
    check("panel: a compile is not critical", red == 0);
    hive_bus_parse_host(&hs, hosts, strlen(hosts), workers, strlen(workers));
    red = 0;
    for (int i = 0; i < hs.nwork; i++) red += hs.work_ink[i] == HH_INK_FAIL && strstr(hs.work[i], "GB free");
    for (int i = 0; i < hs.nmach; i++) red += hs.mach_ink[i] == HH_INK_FAIL;
    check("panel: a healthy host marks only its full disk", red == 1);
    hive_bus_parse_host(&hs, NULL, 0, "{\"agents\":[]}", 13);
    check("panel: nothing is invented for an unknown host", hs.nwork == 0 && hs.nmach == 0);

    const char *fleet =
        "{\"agents\":[{\"host\":\"workshop-a\",\"status\":\"online\"},"
        "{\"host\":\"workshop-a\",\"status\":\"online\"},"
        "{\"host\":\"workshop-b\",\"status\":\"online\"},"
        "{\"host\":\"workshop-b\",\"status\":\"offline\"}]}";
    check("live agents parse", hive_bus_parse_agents(&lv, fleet, strlen(fleet)) == 4);
    check("hosts are counted once each", lv.hosts_online == 2);

    /* More finished jobs than the list holds, oldest first and then newest
     * first: it keeps the newest, in order, and stays inside its array. */
    for (int newest_first = 0; newest_first < 2; newest_first++) {
        static char many[32768];
        static hive_snapshot full;
        int o = snprintf(many, sizeof many, "{\"jobs\":["), n = HIVE_BUS_MAX_EVENTS + 6;
        for (int i = 0; i < n; i++)
            o += snprintf(many + o, sizeof many - (size_t)o,
                          "%s{\"id\":\"e%03d\",\"status\":\"done\",\"ended_at\":%d}",
                          i ? "," : "", newest_first ? n - 1 - i : i,
                          1700000000 + 60 * (newest_first ? n - 1 - i : i));
        snprintf(many + o, sizeof many - (size_t)o, "]}");
        memset(&full, 0, sizeof full);
        hive_bus_parse_jobs(&full, many, strlen(many));
        char first[16], last[16];
        snprintf(first, sizeof first, "e%03d", n - 1);
        snprintf(last, sizeof last, "e%03d", n - HIVE_BUS_MAX_EVENTS);
        check("a full event list keeps the newest, in order",
              full.nevents == HIVE_BUS_MAX_EVENTS && !strcmp(full.events[0].short_id, first) &&
              !strcmp(full.events[HIVE_BUS_MAX_EVENTS - 1].short_id, last));
    }

    check_seats();
    check_fetch();
    printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
