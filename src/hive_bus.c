/* SPDX-License-Identifier: Apache-2.0 */
/* hive_bus.c - the hive data screen's read of the Hive bus.
 *
 * Read-only: two GETs, /v1/jobs and /v1/agents, to the base URL in
 * NCZ_HIVE_URL. No default host, no default IP, no credentials, no cookies.
 * Short timeouts; the caller runs this on a background thread and the draw
 * thread only reads the last snapshot, so a slow or dead bus cannot stall a
 * frame. On any failure the previous snapshot is kept and the screen marks it
 * STALE with its age (see hive_hud.c).
 *
 * The parser is a small extractor, not a general JSON reader: it walks the
 * document, skips values it does not care about (including every free-text
 * field), and copies only the bounded strings the screen shows. A job
 * description has no destination here.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <spawn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "hive_bus.h"

/* ---- a small JSON walker ------------------------------------------------ */

typedef struct {
    const char *s;
    size_t n, i;
    int err;
    unsigned depth;
} hp;

static void hp_ws(hp *p) {
    while (p->i < p->n) {
        char c = p->s[p->i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') p->i++;
        else break;
    }
}

static int hp_peek(hp *p) {
    hp_ws(p);
    if (p->i >= p->n) return -1;
    return (unsigned char)p->s[p->i];
}

static void hp_fail(hp *p) { if (!p->err) p->err = 1; }

/* Copy a JSON string body (after the opening quote) into out; escapes are
 * decoded for the printable range, anything else becomes a space. */
static void hp_string(hp *p, char *out, size_t cap) {
    size_t o = 0;
    if (hp_peek(p) != '"') { hp_fail(p); if (cap) out[0] = 0; return; }
    p->i++;
    int closed = 0;
    while (p->i < p->n) {
        unsigned char c = (unsigned char)p->s[p->i++];
        if (c == '"') { closed = 1; break; }
        if (c < 32) hp_fail(p);
        if (c == '\\') {
            if (p->i >= p->n) break;
            char e = p->s[p->i++];
            switch (e) {
            case 'n': case 'r': case 't': c = ' '; break;
            case 'u':
                /* \uXXXX: keep it simple, a space for anything non-ASCII. */
                if (p->i + 4 <= p->n) {
                    int is_ascii = 1;
                    for (int k = 0; k < 4; k++)
                        if (!isxdigit((unsigned char)p->s[p->i + k])) is_ascii = -1;
                    if (is_ascii > 0 && p->s[p->i] == '0' && p->s[p->i + 1] == '0') {
                        int v = 0;
                        for (int k = 2; k < 4; k++) {
                            char h = p->s[p->i + k];
                            v = v * 16 + (isdigit((unsigned char)h) ? h - '0'
                                                                     : (tolower((unsigned char)h) - 'a' + 10));
                        }
                        c = (unsigned char)(v >= 32 && v < 127 ? v : ' ');
                    } else { if (is_ascii < 0) hp_fail(p); c = ' '; }
                    p->i += 4;
                } else hp_fail(p);
                break;
            case 'b': case 'f': c = ' '; break;
            case '"': case '\\': case '/': c = (unsigned char)e; break;
            default: hp_fail(p); break;
            }
        }
        if (c < 32 || c > 126) c = ' ';
        if (o + 1 < cap) out[o++] = (char)c;
    }
    if (!closed) hp_fail(p);
    if (cap) out[o] = 0;
}

/* Skip one JSON value of any type. */
static void hp_skip(hp *p);

static void hp_skip_compound(hp *p, char close) {
    if (++p->depth > 64) { hp_fail(p); return; }
    p->i++;
    if (hp_peek(p) != close) {
        for (;;) {
            if (close == '}') {
                hp_string(p, NULL, 0);
                if (hp_peek(p) != ':') { hp_fail(p); return; }
                p->i++;
            }
            hp_skip(p);
            if (p->err) return;
            if (hp_peek(p) != ',') break;
            p->i++;
        }
    }
    if (hp_peek(p) == close) p->i++;
    else hp_fail(p);
    p->depth--;
}

static void hp_digits(hp *p) {
    size_t start = p->i;
    while (p->i < p->n && isdigit((unsigned char)p->s[p->i])) p->i++;
    if (start == p->i) hp_fail(p);
}

static void hp_skip(hp *p) {
    int c = hp_peek(p);
    if (c == '"') { hp_string(p, NULL, 0); return; }
    if (c == '{') { hp_skip_compound(p, '}'); return; }
    if (c == '[') { hp_skip_compound(p, ']'); return; }
    const char *literal = c == 'n' ? "null" : c == 't' ? "true" : c == 'f' ? "false" : NULL;
    if (literal) {
        size_t len = strlen(literal);
        if (p->n - p->i >= len && !memcmp(p->s + p->i, literal, len)) p->i += len;
        else hp_fail(p);
        return;
    }
    if (c == '-') p->i++;
    if (p->i < p->n && p->s[p->i] == '0') p->i++;
    else hp_digits(p);
    if (p->i < p->n && p->s[p->i] == '.') {
        p->i++;
        hp_digits(p);
    }
    if (p->i < p->n && (p->s[p->i] == 'e' || p->s[p->i] == 'E')) {
        p->i++;
        if (p->i < p->n && (p->s[p->i] == '+' || p->s[p->i] == '-')) p->i++;
        hp_digits(p);
    }
}

/* Read a number-or-string field into out (bounded). */
static void hp_text(hp *p, char *out, size_t cap) {
    int c = hp_peek(p);
    if (c == '"') { hp_string(p, out, cap); return; }
    size_t start = p->i;
    hp_skip(p);
    if (cap == 0) return;
    size_t n = p->i - start;
    if (c != '-' && !isdigit(c)) n = 0;
    if (n >= cap) n = cap - 1;
    memcpy(out, p->s + start, n);
    out[n] = 0;
}

static void hp_long(hp *p, long *out) {
    int c = hp_peek(p);
    if (c == 't' || c == 'f') {
        hp_skip(p);
        *out = c == 't';
        return;
    }
    char buf[32], *end;
    hp_text(p, buf, sizeof buf);
    errno = 0;
    long n = strtol(buf, &end, 10);
    if (buf != end && !*end && errno == 0) *out = n;
}

static long hp_timestamp(hp *p) {
    char text[40], *end;
    hp_text(p, text, sizeof text);
    errno = 0;
    long value = strtol(text, &end, 10);
    if (text != end && errno == 0 && value > 0) {
        /* The bus sends epoch seconds with a fraction. */
        if (*end == '.' && isdigit((unsigned char)end[1])) {
            end++;
            while (isdigit((unsigned char)*end)) end++;
        }
        if (!*end) return value;
    }
    struct tm tm = {0};
    end = strptime(text, "%Y-%m-%dT%H:%M:%S", &tm);
    if (!end) return -1;
    if (*end == '.') {
        end++;
        while (isdigit((unsigned char)*end)) end++;
    }
    if (strcmp(end, "Z") && strcmp(end, "+00:00")) return -1;
    return (long)timegm(&tm);
}

/* The bus clock may run slightly ahead of this host's. */
#define CLOCK_SKEW_S 60

static long since(long timestamp) {
    time_t now = time(NULL);
    if (timestamp > now && timestamp - now <= CLOCK_SKEW_S) return 0;
    return timestamp > 0 && timestamp <= now ? (long)(now - timestamp) : -1;
}

/* ---- field vocabulary -------------------------------------------------- */

/* One job object from /v1/jobs: collect what this host is running. */
static void cap_copy(char *dst, size_t cap, const char *src) {
    if (cap == 0) return;
    size_t l = strlen(src);
    if (l >= cap) l = cap - 1;
    memcpy(dst, src, l);
    dst[l] = 0;
}

/* A job's short id: the first 8 hex/dash-alnum chars of its id. */
static void short_id(const char *id, char *out, size_t cap) {
    if (cap == 0) return;
    size_t k = 0;
    for (const char *c = id; *c && k + 1 < cap && k < 8; c++)
        if (*c != '-' ) out[k++] = (char)tolower((unsigned char)*c);
    out[k] = 0;
}

static void event_push(hive_snapshot *snap, const hh_job *j) {
    int i = snap->nevents;
    if (j->ended_ago_s >= 0)
        for (i = 0; i < snap->nevents; i++) {
            long previous = snap->events[i].ended_ago_s;
            if (previous < 0 || previous > j->ended_ago_s) break;
        }
    if (i == HIVE_BUS_MAX_EVENTS) return;
    if (snap->nevents < HIVE_BUS_MAX_EVENTS) snap->nevents++;
    memmove(&snap->events[i + 1], &snap->events[i],
            (size_t)(snap->nevents - i - 1) * sizeof snap->events[0]);
    snap->events[i] = *j;
}

/* The bus names a job's owner as urn:agent:<runtime>:<host>:<id>. */
static void urn_host(const char *urn, char *out, size_t cap) {
    if (strncmp(urn, "urn:agent:", 10)) return;
    const char *host = strchr(urn + 10, ':');
    if (!host) return;
    host++;
    const char *end = strchr(host, ':');
    size_t n = end ? (size_t)(end - host) : strlen(host);
    if (n >= cap) n = cap - 1;
    memcpy(out, host, n);
    out[n] = 0;
}

/* The bus name of a subscription seat, from an agent kind, a job's runtime
 * ("cli:<seat>") or its provider. NULL for anything else. */
static const char *seat_key(const char *s) {
    static const char *const known[][2] = {
        {"freebuff", "freebuff"}, {"codex", "codex"}, {"agy", "agy"},
        {"antigravity", "agy"}, {"grok", "grok"}, {"muse-code", "muse-code"},
        {"musecode", "muse-code"}, {"hanzo", "hanzo"},
    };
    if (!strncmp(s, "cli:", 4)) s += 4;
    for (size_t i = 0; i < sizeof known / sizeof *known; i++)
        if (!strncmp(s, known[i][0], strlen(known[i][0]))) return known[i][1];
    return NULL;
}

/* The row for a seat, added as offline when it is new. NULL when full. */
static hh_seat *seat_row(hive_snapshot *snap, const char *key) {
    for (int i = 0; i < snap->nseats; i++)
        if (!strcmp(snap->seats[i].key, key)) return &snap->seats[i];
    if (snap->nseats == HH_SEATS) return NULL;
    hh_seat *s = &snap->seats[snap->nseats++];
    memset(s, 0, sizeof *s);
    cap_copy(s->key, sizeof s->key, key);
    s->state = HH_SEAT_OFFLINE;
    return s;
}

/* Count active jobs across the fleet, and list this host's jobs apart from
 * the jobs on other hosts. */
static void parse_job(hp *p, hive_snapshot *snap, const char *host) {
    hh_job j;
    memset(&j, 0, sizeof j);
    j.elapsed_s = -1;
    char status[16] = {0};
    char job_host[48] = {0};
    char claimed_by[160] = {0};
    char head_branch[sizeof j.branch] = {0};
    char claimed_model[sizeof j.model] = {0};
    char runtime[32] = {0}, provider[32] = {0};
    char id[32] = {0};
    long elapsed = -1, started = -1, claimed = -1, ended = -1;

    p->i++; /* { */
    for (;;) {
        int c = hp_peek(p);
        if (c < 0) return;
        if (c == ',') { p->i++; continue; }
        if (c == '}') { p->i++; break; }
        char key[32];
        hp_string(p, key, sizeof key);
        hp_ws(p);
        if (p->i < p->n && p->s[p->i] == ':') p->i++;
        if (!strcmp(key, "id") || !strcmp(key, "short_id")) hp_text(p, id, sizeof id);
        else if (!strcmp(key, "repo") || !strcmp(key, "repository")) hp_text(p, j.repo, sizeof j.repo);
        else if (!strcmp(key, "branch")) hp_text(p, j.branch, sizeof j.branch);
        else if (!strcmp(key, "head_branch")) hp_text(p, head_branch, sizeof head_branch);
        else if (!strcmp(key, "claimed_model")) hp_text(p, claimed_model, sizeof claimed_model);
        else if (!strcmp(key, "claimed_by")) hp_text(p, claimed_by, sizeof claimed_by);
        else if (!strcmp(key, "claimed_runtime")) hp_text(p, runtime, sizeof runtime);
        else if (!strcmp(key, "claimed_provider")) hp_text(p, provider, sizeof provider);
        else if (!strcmp(key, "model")) hp_text(p, j.model, sizeof j.model);
        else if (!strcmp(key, "status") || !strcmp(key, "state")) hp_text(p, status, sizeof status);
        else if (!strcmp(key, "host") || !strcmp(key, "agent") || !strcmp(key, "node")) {
            hp_text(p, job_host, sizeof job_host);

        }
        else if (!strcmp(key, "elapsed_s") || !strcmp(key, "elapsed")) { hp_long(p, &elapsed); }
        else if (!strcmp(key, "claimed_at")) claimed = hp_timestamp(p);
        else if (!strcmp(key, "started_at")) started = hp_timestamp(p);
        else if (!strcmp(key, "ended_at") || !strcmp(key, "completed_at")) ended = hp_timestamp(p);
        else hp_skip(p);
    }
    if (!j.branch[0]) cap_copy(j.branch, sizeof j.branch, head_branch);
    if (!j.model[0]) cap_copy(j.model, sizeof j.model, claimed_model);
    if (!job_host[0]) urn_host(claimed_by, job_host, sizeof job_host);
    j.id_from_repo = !id[0];
    short_id(id[0] ? id : j.repo, j.short_id, sizeof j.short_id);
    j.elapsed_s = elapsed >= 0 ? elapsed : since(started >= 0 ? started : claimed);
    j.ended_ago_s = since(ended);
    cap_copy(j.host, sizeof j.host, job_host);
    j.local = job_host[0] && !strcmp(job_host, host);
    if (!status[0]) return;
    cap_copy(j.status, sizeof j.status, status);
    int is_done = !strcmp(status, "done") || !strcmp(status, "completed") ||
                  !strcmp(status, "success") || !strcmp(status, "ok");
    int is_fail = !strcmp(status, "failed") || !strcmp(status, "error");
    int is_canceled = !strcmp(status, "cancelled") || !strcmp(status, "canceled");
    if (is_done || is_fail || is_canceled) {
        cap_copy(j.status, sizeof j.status, is_done ? "done" : is_fail ? "failed" : "canceled");
        event_push(snap, &j);
        snap->completed++;
        return;
    }
    if (!strcmp(status, "queued") || !strcmp(status, "pending")) {
        snap->queued++;
        return;
    }
    if (strcmp(status, "running") && strcmp(status, "claimed")) return;
    snap->claimed++;
    /* A job names its seat by runtime, by provider or by the agent that
     * claimed it. The newest job speaks for a seat that runs several. */
    const char *seat = seat_key(runtime);
    if (!seat) seat = seat_key(provider);
    if (!seat && !strncmp(claimed_by, "urn:agent:", 10)) seat = seat_key(claimed_by + 10);
    hh_seat *s = seat ? seat_row(snap, seat) : NULL;
    if (s) {
        const char *shown = j.id_from_repo ? "" : j.short_id;
        s->state = HH_SEAT_IN_USE;
        if (!s->jobs++ || strcmp(shown, s->job) > 0) {
            cap_copy(s->job, sizeof s->job, shown);
            cap_copy(s->host, sizeof s->host, j.host);
            cap_copy(s->model, sizeof s->model, j.model);
        }
    }
    if (!j.local) {
        if (snap->nothers < HIVE_BUS_MAX_JOBS) snap->others[snap->nothers++] = j;
        return;
    }
    snap->jobs_total++;
    if (snap->njobs < HIVE_BUS_MAX_JOBS) snap->jobs[snap->njobs++] = j;
}

#define HIVE_BUS_MAX_HOSTS 128

typedef struct {
    int n;
    char name[HIVE_BUS_MAX_HOSTS][48];
} host_set;

/* True the first time a name is seen. */
static int host_first(host_set *seen, const char *name) {
    if (!name[0]) return 0;
    for (int i = 0; i < seen->n; i++)
        if (!strcmp(seen->name[i], name)) return 0;
    if (seen->n == HIVE_BUS_MAX_HOSTS) return 0;
    cap_copy(seen->name[seen->n++], sizeof seen->name[0], name);
    return 1;
}

static void parse_agent(hp *p, hive_snapshot *snap, host_set *seen) {
    char state[24] = {0};
    char name[48] = {0};
    long slots = -1, drain = -1, build_gate = -1;
    p->i++; /* { */
    for (;;) {
        int c = hp_peek(p);
        if (c < 0) return;
        if (c == ',') { p->i++; continue; }
        if (c == '}') { p->i++; break; }
        char key[32];
        hp_string(p, key, sizeof key);
        hp_ws(p);
        if (p->i < p->n && p->s[p->i] == ':') p->i++;
        if (!strcmp(key, "name") || !strcmp(key, "host")) hp_text(p, name, sizeof name);
        else if (!strcmp(key, "status") || !strcmp(key, "state")) hp_text(p, state, sizeof state);
        else if (!strcmp(key, "slots")) hp_long(p, &slots);
        else if (!strcmp(key, "drain")) hp_long(p, &drain);
        else if (!strcmp(key, "build_gate")) hp_long(p, &build_gate);
        else hp_skip(p);
    }
    int online = !state[0] || !strcmp(state, "online") || !strcmp(state, "active") ||
        !strcmp(state, "idle") || !strcmp(state, "busy");
    if (online && host_first(seen, name)) snap->hosts_online++;
    if (name[0] && !strcmp(name, snap->host)) {
        snap->worker_active = online;
        snap->slots = slots >= 0 && slots <= INT_MAX ? (int)slots : -1;
        snap->drain = drain >= 0 && drain <= INT_MAX ? (int)drain : -1;
        snap->build_gate = build_gate >= 0 ? build_gate != 0 : -1;
    }
}

/* ---- the two documents -------------------------------------------------- */

/* Find the array a document holds: /v1/jobs is {"jobs":[...]} or [...], and
 * the agents response is {"agents":[...]} or [...]. The field ("jobs" or
 * "agents") is what the bus calls the array; a bare array is accepted too. */
static hp hp_array_start(const char *json, size_t len, const char *field) {
    hp p = {.s = json, .n = len};
    hp_skip(&p);
    if (p.err || hp_peek(&p) != -1) { hp_fail(&p); return p; }
    p.i = 0;
    int c = hp_peek(&p);
    if (c == '[') return p;
    if (c != '{') { hp_fail(&p); return p; }
    p.i++;
    for (;;) {
        c = hp_peek(&p);
        if (c < 0) return p;
        if (c == '}') { hp_fail(&p); return p; }
        if (c == ',') { p.i++; continue; }
        char key[32];
        hp_string(&p, key, sizeof key);
        hp_ws(&p);
        if (p.i < p.n && p.s[p.i] == ':') p.i++;
        if (!strcmp(key, field)) return p;   /* p.i at the array */
        hp_skip(&p);
    }
}

int hive_bus_parse_jobs(hive_snapshot *snap, const char *json, size_t len) {
    if (!snap || !json) return -1;
    int fields = 0;
    hp p = hp_array_start(json, len, "jobs");
    if (p.err) { snprintf(snap->last_error, sizeof snap->last_error, "jobs: not JSON"); return -1; }
    if (hp_peek(&p) != '[') {
        snprintf(snap->last_error, sizeof snap->last_error, "missing expected array");
        return -1;
    }
    p.i++;
    for (;;) {
        int c = hp_peek(&p);
        if (c < 0) { snap->last_error[0] = 0; snprintf(snap->last_error, sizeof snap->last_error, "jobs: truncated"); return -1; }
        if (c == ']') { p.i++; break; }
        if (c == ',') { p.i++; continue; }
        if (c != '{') {
            snprintf(snap->last_error, sizeof snap->last_error, "jobs: expected object");
            return -1;
        }
        parse_job(&p, snap, snap->host);
        fields++;
    }
    if (p.err) { snprintf(snap->last_error, sizeof snap->last_error, "jobs: syntax"); return -1; }
    return fields;
}

int hive_bus_parse_agents(hive_snapshot *snap, const char *json, size_t len) {
    if (!snap || !json) return -1;
    host_set seen = {0};
    int fields = 0;
    hp p = hp_array_start(json, len, "agents");
    if (p.err) { snprintf(snap->last_error, sizeof snap->last_error, "agents: not JSON"); return -1; }
    if (hp_peek(&p) != '[') {
        snprintf(snap->last_error, sizeof snap->last_error, "missing expected array");
        return -1;
    }
    p.i++;
    for (;;) {
        int c = hp_peek(&p);
        if (c < 0) { snprintf(snap->last_error, sizeof snap->last_error, "agents: truncated"); return -1; }
        if (c == ']') { p.i++; break; }
        if (c == ',') { p.i++; continue; }
        if (c == '{') { parse_agent(&p, snap, &seen); fields++; continue; }
        hp_skip(&p);
    }
    if (p.err) { snprintf(snap->last_error, sizeof snap->last_error, "agents: syntax"); return -1; }
    return fields;
}

/* ---- this host's panels ------------------------------------------------- */

typedef struct { const char *s; size_t n; } span;

/* The value of `key` in the object `obj`; empty when absent. */
static span span_get(span obj, const char *key) {
    span none = {0};
    hp p = {.s = obj.s, .n = obj.n};
    if (!obj.s || hp_peek(&p) != '{') return none;
    p.i++;
    while (!p.err) {
        int c = hp_peek(&p);
        if (c < 0 || c == '}') break;
        if (c == ',') { p.i++; continue; }
        char k[40];
        hp_string(&p, k, sizeof k);
        if (hp_peek(&p) != ':') break;
        p.i++;
        hp_ws(&p);
        size_t start = p.i;
        hp_skip(&p);
        if (!p.err && !strcmp(k, key)) return (span){p.s + start, p.i - start};
    }
    return none;
}

/* Walk an array: returns 0 at the end. `at` starts as zero. */
static int span_next(span arr, size_t *at, span *elem) {
    hp p = {.s = arr.s, .n = arr.n, .i = *at};
    if (!arr.s) return 0;
    if (!*at) {
        if (hp_peek(&p) != '[') return 0;
        p.i++;
    }
    int c = hp_peek(&p);
    if (c == ',') { p.i++; hp_ws(&p); c = hp_peek(&p); }
    if (c < 0 || c == ']') return 0;
    hp_ws(&p);
    size_t start = p.i;
    hp_skip(&p);
    if (p.err) return 0;
    *elem = (span){p.s + start, p.i - start};
    *at = p.i;
    return 1;
}

static const char *span_text(span v, char *out, size_t cap) {
    out[0] = 0;
    hp p = {.s = v.s, .n = v.n};
    if (v.s && hp_peek(&p) == '"') hp_string(&p, out, cap);
    return out;
}

static double span_num(span v) {
    char text[40];
    if (!v.s || !v.n || v.n >= sizeof text || !(v.s[0] == '-' || isdigit((unsigned char)v.s[0])))
        return -1;
    memcpy(text, v.s, v.n);
    text[v.n] = 0;
    return strtod(text, NULL);
}

static int span_true(span v) { return v.n == 4 && !memcmp(v.s, "true", 4); }

__attribute__((format(printf, 5, 6)))
static void panel_add(char lines[][HH_PANEL_CHARS], unsigned char *inks, int *n, int ink,
                      const char *fmt, ...) {
    if (*n >= HH_PANEL_LINES) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(lines[*n], HH_PANEL_CHARS, fmt, ap);
    va_end(ap);
    inks[(*n)++] = (unsigned char)ink;
}
#define WORK(ink, ...) panel_add(snap->work, snap->work_ink, &snap->nwork, ink, __VA_ARGS__)
#define MACH(ink, ...) panel_add(snap->mach, snap->mach_ink, &snap->nmach, ink, __VA_ARGS__)

static void join_strings(span arr, char *out, size_t cap) {
    size_t at = 0, o = 0;
    span e;
    out[0] = 0;
    while (span_next(arr, &at, &e)) {
        char one[40];
        span_text(e, one, sizeof one);
        int w = snprintf(out + o, cap - o, "%s%s", o ? ", " : "", one);
        if (w < 0 || (size_t)w >= cap - o) break;
        o += (size_t)w;
    }
}

/* At or past these a line is critical. */
#define CRIT_LOAD_PER_THREAD 2
#define CRIT_MEM_PCT 90
#define CRIT_DISK_PCT 85
#define CRIT_CPU_C 90
#define CRIT_GPU_C 85
#define CRIT_NVME_C 70

static void host_machine(hive_snapshot *snap, span h) {
    char a[96], b[64];
    span_text(span_get(h, "distro"), a, sizeof a);
    char *comma = strchr(a, ',');
    if (comma) *comma = 0;
    if (a[0]) MACH(HH_INK_NORMAL, "%s", a);
    if (span_text(span_get(h, "kernel"), a, sizeof a)[0])
        MACH(HH_INK_NORMAL, "kernel %s %s", a, span_text(span_get(h, "arch"), b, sizeof b));
    if (span_text(span_get(h, "cpu_model"), a, sizeof a)[0])
    {
        /* The vendor's trademark marks and nominal clock only cost width. */
        static const char *const noise[] = {"(R)", "(TM)", "Intel ", "AMD ", " CPU", " Processor"};
        char *clock = strstr(a, " @ ");
        if (clock) *clock = 0;
        for (size_t i = 0; i < sizeof noise / sizeof *noise; i++) {
            char *at = strstr(a, noise[i]);
            if (at) memmove(at, at + strlen(noise[i]), strlen(at + strlen(noise[i])) + 1);
        }
        MACH(HH_INK_NORMAL, "%.34s x%.0f", a, span_num(span_get(h, "cpu_threads")));
    }
    double l1 = span_num(span_get(h, "load_1min")), ram = span_num(span_get(h, "ram_gb"));
    double used = span_num(span_get(h, "ram_used_pct"));
    double busy = span_num(span_get(h, "cpu_used_pct")), threads = span_num(span_get(h, "cpu_threads"));
    if (l1 >= 0) {
        /* A compile fills every thread; only real oversubscription is critical. */
        int pegged = threads > 0 && l1 >= CRIT_LOAD_PER_THREAD * threads;
        MACH(pegged ? HH_INK_FAIL : HH_INK_NORMAL, "%sload %.2f %.2f  cpu %.0f%%",
             pegged ? "! " : "", l1, span_num(span_get(h, "load_5min")), busy);
    }
    if (ram >= 0 && used >= 0) {
        int pegged = used >= CRIT_MEM_PCT;
        MACH(pegged ? HH_INK_FAIL : HH_INK_NORMAL, "%sram %.0f of %.0f GB  %.0f%%",
             pegged ? "! " : "", ram * used / 100, ram, used);
    }
    size_t at = 0;
    span e;
    int gpus = 0;
    while (gpus < 2 && span_next(span_get(h, "gpus_runtime"), &at, &e)) {
        span_text(span_get(e, "name"), a, sizeof a);
        const char *name = !strncmp(a, "NVIDIA GeForce ", 15) ? a + 15 : a;
        double mem = span_num(span_get(e, "mem_used_mib")),
               total = span_num(span_get(e, "mem_total_mib"));
        if (mem >= 0 && total > 0) {
            double hot = span_num(span_get(e, "temp_c"));
            /* A loaded model keeps GPU memory full; only heat is critical. */
            int crit = hot >= CRIT_GPU_C;
            MACH(crit ? HH_INK_FAIL : HH_INK_NORMAL, "%sgpu %.24s %.0f%% %.0f/%.0f MB %.0fC",
                 crit ? "! " : "", name, span_num(span_get(e, "util_pct")), mem, total, hot);
        }
        else
            MACH(HH_INK_NORMAL, "gpu %.40s", name);
        gpus++;
    }
    span thermal = span_get(span_get(span_get(span_get(h, "metadata"), "plugins"), "thermal"), "data");
    double cpu = span_num(span_get(thermal, "cpu_c"));
    if (cpu >= 0) {
        span_text(span_get(thermal, "level"), a, sizeof a);
        double nvme = span_num(span_get(thermal, "nvme_c"));
        int hot = strcmp(a, "ok") || cpu >= CRIT_CPU_C || nvme >= CRIT_NVME_C;
        MACH(hot ? HH_INK_FAIL : HH_INK_NORMAL, "%stemp cpu %.0fC nvme %.0fC  %s",
             hot ? "! " : "", cpu, nvme, hot && !strcmp(a, "ok") ? "HOT" : a);
        double slowed = span_num(span_get(span_get(thermal, "throttle"), "events_since_last"));
        if (slowed > 0) MACH(HH_INK_FAIL, "! heat throttling, %.0f new events", slowed);
        size_t f = 0, o = 0;
        b[0] = 0;
        while (span_next(span_get(thermal, "fans"), &f, &e)) {
            int w = snprintf(b + o, sizeof b - o, " %.0f", span_num(span_get(e, "rpm")));
            if (w < 0 || (size_t)w >= sizeof b - o) break;
            o += (size_t)w;
        }
        if (b[0]) MACH(HH_INK_NORMAL, "fans%s rpm", b);
    }
    span net = span_get(span_get(span_get(span_get(span_get(h, "metadata"), "plugins"),
                                          "onboard"), "data"), "network");
    span link = span_get(net, "active");
    if (span_text(span_get(link, "name"), a, sizeof a)[0]) {
        size_t f = 0;
        char ip[48] = "";
        if (span_next(span_get(link, "ipv4"), &f, &e)) span_text(e, ip, sizeof ip);
        span_text(span_get(link, "state"), b, sizeof b);
        int down = b[0] && strcmp(b, "up");
        MACH(down ? HH_INK_FAIL : HH_INK_NORMAL, "%snet %.16s %s%s", down ? "! " : "", a,
             ip, down ? " down" : "");
        double speed = span_num(span_get(link, "speed_mbps"));
        char duplex[12], class[16];
        span_text(span_get(link, "duplex"), duplex, sizeof duplex);
        span_text(span_get(link, "class"), class, sizeof class);
        if (speed > 0) MACH(HH_INK_NORMAL, "link %.0f Mb/s %s %s", speed, duplex, class);
        if (span_text(span_get(link, "mac"), b, sizeof b)[0]) MACH(HH_INK_NORMAL, "mac %s", b);
    }
    double up = span_num(span_get(h, "uptime_sec"));
    if (up >= 0) MACH(HH_INK_NORMAL, "up %ldd %ldh %ldm", (long)up / 86400,
                      (long)up / 3600 % 24, (long)up / 60 % 60);
}

/* The server behind a network mount point, from this host's own mount table,
 * or 0 when the mount is local. No site's storage is known by name. */
static int network_server(const char *mount, char *server, size_t size) {
    static const char *const types[] = {"nfs", "nfs4", "cifs", "smb3", "smbfs",
        "fuse.sshfs", "ceph", "glusterfs", "fuse.glusterfs", "lustre", "9p"};
    const char *table = getenv("NCZ_HIVE_MOUNTS");
    FILE *f = fopen(table && *table ? table : "/proc/self/mounts", "r");
    if (!f) return 0;
    char line[512], source[256], point[256], type[32];
    int found = 0;
    while (fgets(line, sizeof line, f)) {
        /* %255s caps every field, so no field can overflow its buffer. */
        if (sscanf(line, "%255s %255s %31s", source, point, type) != 3 || strcmp(point, mount))
            continue;
        found = 0; /* a later entry on the same point hides an earlier one */
        for (size_t i = 0; i < sizeof types / sizeof types[0]; i++)
            if (!strcmp(type, types[i])) found = 1;
        if (found && size) {
            const char *start = source;
            while (*start == '/') start++;
            const char *at = strchr(start, '@');
            if (at) start = at + 1;
            size_t n = strcspn(start, ":/");
            if (n >= size) n = size - 1;
            memcpy(server, start, n);
            server[n] = 0;
        }
    }
    fclose(f);
    return found;
}

/* Local and work drives with their space, then the network mounts on one list. */
static void host_storage(hive_snapshot *snap, span h) {
    span e;
    size_t at = 0;
    char mount[96], nas[2][HH_PANEL_CHARS] = {"", ""}, server[64], nas_server[64] = "";
    double nas_free = -1;
    int headed = 0, local = 0, row = 0;
    while (span_next(span_get(h, "volumes"), &at, &e)) {
        if (!span_text(span_get(e, "mount"), mount, sizeof mount)[0]) continue;
        double pct = span_num(span_get(e, "used_pct")), left = span_num(span_get(e, "free_gb"));
        if (!headed++) WORK(HH_INK_HEAD, "STORAGE");
        if (network_server(mount, server, sizeof server)) {
            if (nas_free < 0) {
                nas_free = left;
                snprintf(nas_server, sizeof nas_server, "%s", server);
            }
            const char *leaf = strrchr(mount, '/');
            leaf = leaf ? leaf + 1 : mount;
            if (row < 2 && strlen(nas[row]) + strlen(leaf) + 2 > 40) row++;
            if (row < 2) {
                size_t used = strlen(nas[row]);
                snprintf(nas[row] + used, sizeof nas[row] - used, " %s", leaf);
            }
            continue;
        }
        if (local++ >= 4) continue;
        int full = pct >= CRIT_DISK_PCT;
        WORK(full ? HH_INK_FAIL : HH_INK_NORMAL, "%s%.22s %.0f of %.0f GB free %.0f%%",
             full ? "! " : "", mount, left, span_num(span_get(e, "total_gb")), pct);
    }
    if (nas_free >= 0) {
        WORK(HH_INK_NORMAL, "network storage %.20s %.0f GB free", nas_server, nas_free);
        for (int i = 0; i < 2; i++)
            if (nas[i][0]) WORK(HH_INK_DIM, "%.44s", nas[i]);
    }
}

/* ---- seats --------------------------------------------------------------- */

#define SEAT_MODELS 4
typedef struct { int n; char name[SEAT_MODELS][32]; } model_set;

/* Keep the names in order, each once, so the list reads the same whatever
 * order the bus sends the agents in. */
static void model_add(model_set *set, const char *name) {
    int at = 0;
    while (at < set->n && strcmp(set->name[at], name) < 0) at++;
    if (!name[0] || (at < set->n && !strcmp(set->name[at], name)) || set->n == SEAT_MODELS)
        return;
    memmove(set->name[at + 1], set->name[at], (size_t)(set->n - at) * sizeof set->name[0]);
    cap_copy(set->name[at], sizeof set->name[0], name);
    set->n++;
}

/* A model field is one name or a list of names. */
static int model_take(model_set *set, span v) {
    char name[32];
    span e;
    size_t at = 0;
    int before = set->n;
    if (span_text(v, name, sizeof name)[0]) model_add(set, name);
    while (span_next(v, &at, &e)) model_add(set, span_text(e, name, sizeof name));
    return set->n > before;
}

static void model_join(const model_set *set, char *out, size_t cap) {
    size_t o = 0;
    if (!cap) return;
    out[0] = 0;
    for (int i = 0; i < set->n; i++) {
        size_t room = cap - o;
        int w = snprintf(out + o, room, "%s%s", i ? ", " : "", set->name[i]);
        if (w < 0 || (size_t)w >= room) break;
        o += (size_t)w;
    }
}

static int one_of(const char *word, const char *const *set) {
    for (; *set; set++)
        if (!strcmp(word, *set)) return 1;
    return 0;
}

void hive_bus_parse_seats(hive_snapshot *snap, const char *agents, size_t len) {
    if (!snap) return;
    static const char *const working[] = {"busy", "working", "running", "in_use", "in-use", NULL};
    static const char *const resting[] = {"", "idle", "available", "usable", "ready",
                                          "online", "ok", NULL};
    /* in use, then idle, then held, then offline */
    static const int rank[] = {[HH_SEAT_IN_USE] = 3, [HH_SEAT_IDLE] = 2, [HH_SEAT_HELD] = 1,
                               [HH_SEAT_OFFLINE] = 0};
    model_set offered[HH_SEATS] = {{0}};
    int busy[HH_SEATS] = {0};
    span e, list = span_get((span){agents, agents ? len : 0}, "agents");
    size_t at = 0;
    while (span_next(list, &at, &e)) {
        char kind[24], name[sizeof snap->seats[0].key], word[24], host[24], job[40];
        if (strcmp(span_text(span_get(e, "status"), word, sizeof word), "online")) continue;
        span m = span_get(e, "metadata");
        span_text(span_get(e, "kind"), kind, sizeof kind);
        span_text(span_get(m, "seat"), name, sizeof name);
        for (char *c = name; *c; c++) *c = (char)tolower((unsigned char)*c);
        /* A quota sampler reports for the seat it measures. */
        size_t n = strlen(name);
        if (n > 6 && !strcmp(name + n - 6, "-quota")) name[n - 6] = 0;
        const char *key = name[0] ? seat_key(name) ? seat_key(name) : name : seat_key(kind);
        hh_seat *s = key ? seat_row(snap, key) : NULL;
        /* Its active jobs already say what the seat is doing. */
        if (!s || (s->jobs && !busy[s - snap->seats])) continue;
        int i = (int)(s - snap->seats);

        span current = span_get(m, "current_job");
        if (current.n && current.s[0] == '{') {
            if (!span_text(span_get(current, "id"), job, sizeof job)[0])
                span_text(span_get(current, "job_id"), job, sizeof job);
        } else {
            span_text(current, job, sizeof job);
        }
        int task = !job[0];
        if (task) span_text(span_get(m, "current_task"), job, sizeof job);
        if (!span_text(span_get(m, "state"), word, sizeof word)[0] &&
            !span_text(span_get(m, "session_state"), word, sizeof word)[0])
            span_text(span_get(m, "screen_state"), word, sizeof word);
        int state = job[0] || one_of(word, working) ? HH_SEAT_IN_USE
                  : one_of(word, resting) ? HH_SEAT_IDLE : HH_SEAT_HELD;
        if (state == HH_SEAT_IDLE) {
            char allowance[16];
            span_text(span_get(m, "allowance_state"), allowance, sizeof allowance);
            if (span_true(span_get(m, "draining"))) strcpy(word, "draining");
            else if (!strcmp(allowance, "exhausted")) strcpy(word, "spent");
            else word[0] = 0;
            if (word[0]) state = HH_SEAT_HELD;
        }

        model_set mine = {0};
        if (!model_take(&mine, span_get(m, "models")) && !model_take(&mine, span_get(m, "_models")) &&
            !model_take(&mine, span_get(m, "last_model")) && !model_take(&mine, span_get(e, "models"))) {
            /* A daemon without a model reports its own name there. */
            char model[32];
            span_text(span_get(e, "model"), model, sizeof model);
            if (strcmp(model, kind) && strcmp(model, key)) model_add(&mine, model);
        }
        span_text(span_get(e, "host"), host, sizeof host);
        if (state == HH_SEAT_IN_USE) {
            if (!busy[i]++) {
                s->state = state;
                s->note[0] = 0;
                if (task) cap_copy(s->job, sizeof s->job, job);
                else short_id(job, s->job, sizeof s->job);
                cap_copy(s->host, sizeof s->host, host);
                model_join(&mine, s->model, sizeof s->model);
            }
            continue;
        }
        if (busy[i]) continue;
        if (rank[state] > rank[s->state]) {
            s->state = state;
            cap_copy(s->note, sizeof s->note, state == HH_SEAT_HELD ? word : "");
            cap_copy(s->host, sizeof s->host, host);
        }
        for (int k = 0; k < mine.n; k++) model_add(&offered[i], mine.name[k]);
    }
    for (int i = 0; i < snap->nseats; i++) {
        hh_seat *s = &snap->seats[i];
        if (busy[i]) s->jobs = busy[i];
        if (s->state != HH_SEAT_IN_USE) model_join(&offered[i], s->model, sizeof s->model);
    }

    /* The seats to expect come first, in their own order and listed even
     * when silent. Any other seat the bus reports follows in name order. */
    const char *want = getenv(HIVE_BUS_SEATS_ENV);
    if (!want) want = HIVE_BUS_SEATS_DEFAULT;
    hh_seat ordered[HH_SEATS];
    int taken[HH_SEATS] = {0}, count = 0;
    while (*want && count < HH_SEATS) {
        size_t n = strcspn(want, ",");
        char key[sizeof ordered[0].key] = {0};
        if (n && n < sizeof key && strspn(want, "abcdefghijklmnopqrstuvwxyz0123456789-_.") >= n)
            memcpy(key, want, n);
        want += n + (want[n] == ',');
        int listed = !key[0], found = -1;
        for (int i = 0; i < count; i++) listed |= !strcmp(ordered[i].key, key);
        if (listed) continue;
        for (int i = 0; i < snap->nseats; i++)
            if (!strcmp(snap->seats[i].key, key)) found = i;
        if (found >= 0) {
            ordered[count++] = snap->seats[found];
            taken[found] = 1;
        } else {
            hh_seat *s = &ordered[count++];
            memset(s, 0, sizeof *s);
            strcpy(s->key, key);
            s->state = HH_SEAT_OFFLINE;
        }
    }
    while (count < HH_SEATS) {
        int next = -1;
        for (int i = 0; i < snap->nseats; i++)
            if (!taken[i] && (next < 0 || strcmp(snap->seats[i].key, snap->seats[next].key) < 0))
                next = i;
        if (next < 0) break;
        ordered[count++] = snap->seats[next];
        taken[next] = 1;
    }
    memcpy(snap->seats, ordered, (size_t)count * sizeof ordered[0]);
    snap->nseats = count;
}

void hive_bus_parse_host(hive_snapshot *snap, const char *hosts, size_t hosts_len,
                         const char *agents, size_t agents_len) {
    if (!snap) return;
    snap->nwork = snap->nmach = 0;
    span e, mine = {0};
    size_t at = 0;
    char name[48];
    span list = span_get((span){hosts, hosts_len}, "hosts");
    while (span_next(list, &at, &e))
        if (!strcmp(span_text(span_get(e, "host"), name, sizeof name), snap->host)) mine = e;
    if (mine.s) host_machine(snap, mine);

    /* The newest heartbeat among this host's workers speaks for the worker. */
    span best = {0};
    double newest = -1;
    int workers = 0, busy = 0;
    at = 0;
    list = span_get((span){agents, agents_len}, "agents");
    while (span_next(list, &at, &e)) {
        char kind[24], state[24];
        if (strcmp(span_text(span_get(e, "host"), name, sizeof name), snap->host)) continue;
        if (!strcmp(span_text(span_get(e, "kind"), kind, sizeof kind), "system")) continue;
        if (strcmp(span_text(span_get(e, "status"), state, sizeof state), "online")) continue;
        workers++;
        span job = span_get(span_get(e, "metadata"), "current_job");
        busy += job.s && job.n > 4;
        double beat = span_num(span_get(e, "last_heartbeat"));
        if (beat > newest) { newest = beat; best = e; }
    }
    if (!best.s) {
        if (mine.s) host_storage(snap, mine);
        return;
    }
    span m = span_get(best, "metadata"), slots = span_get(m, "slots");
    char text[96];
    WORK(HH_INK_NORMAL, "workers %d online, %d on a job", workers, busy);
    span model = span_get(slots, "model"), verify = span_get(slots, "verify");
    if (model.s)
        WORK(HH_INK_NORMAL, "model slots %.0f of %.0f  verify %.0f of %.0f",
             span_num(span_get(model, "used")), span_num(span_get(model, "target")),
             span_num(span_get(verify, "used")), span_num(span_get(verify, "target")));
    join_strings(span_get(best, "models"), text, sizeof text);
    if (text[0]) WORK(HH_INK_NORMAL, "models %.60s", text);
    if (span_text(span_get(m, "gate_reason"), text, sizeof text)[0]) {
        char *detail = strstr(text, " (");
        if (detail) *detail = 0;
        WORK(HH_INK_NORMAL, "gate %.40s", text);
    }
    if (span_true(span_get(m, "draining"))) WORK(HH_INK_FAIL, "! draining");
    if (span_text(span_get(m, "build_busy"), text, sizeof text)[0])
    {
        /* "marker NAME (pid N)" reads as just NAME. */
        const char *who = strncmp(text, "marker ", 7) ? text : text + 7;
        WORK(HH_INK_NORMAL, "build busy %.*s", (int)strcspn(who, "(") < 30 ? (int)strcspn(who, "(") : 30, who);
    }
    if (span_text(span_get(m, "disk_full"), text, sizeof text)[0])
        WORK(HH_INK_FAIL, "! disk full %.32s", text);
    if (!span_text(span_get(m, "storage_auth"), text, sizeof text)[0])
        span_text(span_get(m, "argonas_auth"), text, sizeof text); /* older workers */
    if (text[0])
        WORK(strcmp(text, "ok") ? HH_INK_FAIL : HH_INK_NORMAL, "%sshared storage %s",
             strcmp(text, "ok") ? "! " : "", text);
    size_t c = 0;
    char power[24] = "", perf[24] = "";
    while (span_next(span_get(best, "capabilities"), &c, &e)) {
        span_text(e, text, sizeof text);
        if (!strncmp(text, "power-class:", 12)) snprintf(power, sizeof power, "%.20s", text + 12);
        if (!strncmp(text, "perf-score:", 11)) snprintf(perf, sizeof perf, "%.20s", text + 11);
    }
    if (power[0] || perf[0]) WORK(HH_INK_NORMAL, "power %s  perf score %s", power, perf);
    if (newest > 0) {
        long ago = (long)difftime(time(NULL), (time_t)newest);
        WORK(HH_INK_NORMAL, "heartbeat %lds ago  %s", ago > 0 ? ago : 0,
             span_text(span_get(best, "version"), text, sizeof text));
    }
    if (mine.s) host_storage(snap, mine);
}

/* ---- the GET ----------------------------------------------------------- */

/* Curl supplies HTTP framing, DNS, and a total deadline even when a peer
 * keeps sending a few bytes at a time. Ignore user config, proxies and URL
 * globbing. The renderer only issues plain HTTP GETs to its configured bus. */
static int http_get(const char *base, const char *path, char **body, size_t *len) {
    if (strncmp(base, "http://", 7) || strpbrk(base, "?#@\r\n\t "))
        return -1;
    char url[640];
    size_t base_len = strlen(base);
    while (base_len > 7 && base[base_len - 1] == '/') base_len--;
    if (base_len == 7 || base[7] == '/' || base_len >= sizeof url - 32)
        return -1;
    snprintf(url, sizeof url, "%.*s%s", (int)base_len, base, path);
    char limit[24];
    snprintf(limit, sizeof limit, "%u", HIVE_BUS_MAX_BODY);
    char *argv[] = {
        "/usr/bin/curl", "-q", "--silent", "--fail", "--globoff", "--noproxy", "*",
        "--proto", "=http", "--connect-timeout", "0.8", "--max-time", "1.5",
        "--max-filesize", limit, "--write-out", "\n%{http_code}", "--", url, NULL,
    };
    int fds[2];
    char *buf = malloc(HIVE_BUS_MAX_BODY + 5);
    if (!buf) return -1;
    if (pipe2(fds, O_CLOEXEC) != 0) { free(buf); return -1; }
    posix_spawn_file_actions_t actions;
    int err = posix_spawn_file_actions_init(&actions);
    pid_t pid;
    if (!err) {
        extern char **environ;
        err = posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
        if (!err) err = posix_spawn(&pid, argv[0], &actions, NULL, argv, environ);
        posix_spawn_file_actions_destroy(&actions);
    }
    close(fds[1]);
    if (err) { close(fds[0]); free(buf); return -1; }

    size_t used = 0;
    while (used < HIVE_BUS_MAX_BODY + 5) {
        ssize_t n = read(fds[0], buf + used, HIVE_BUS_MAX_BODY + 5 - used);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        used += (size_t)n;
    }
    close(fds[0]);
    int status;
    pid_t waited;
    do { waited = waitpid(pid, &status, 0); } while (waited < 0 && errno == EINTR);
    if (waited != pid || !WIFEXITED(status) || WEXITSTATUS(status) != 0 ||
        used < 4 || used > HIVE_BUS_MAX_BODY + 4 || memcmp(buf + used - 4, "\n200", 4)) {
        free(buf);
        return -1;
    }
    *len = used - 4;
    buf[*len] = 0;
    *body = buf;
    return 0;
}

int hive_bus_fetch(const char *base_url, hive_snapshot *snap) {
    if (!snap) return -1;
    if (!base_url || !*base_url) {
        snprintf(snap->last_error, sizeof snap->last_error, "no bus configured");
        return 2;
    }
    char *jb = NULL, *ab = NULL;
    size_t jl = 0, al = 0;
    if (http_get(base_url, "/v1/jobs", &jb, &jl) != 0) {
        snprintf(snap->last_error, sizeof snap->last_error, "jobs unreachable");
        return -1;
    }
    hive_snapshot fresh;
    memset(&fresh, 0, sizeof fresh);
    cap_copy(fresh.host, sizeof fresh.host, snap->host);
    fresh.slots = fresh.drain = fresh.build_gate = fresh.worker_active = -1;
    if (hive_bus_parse_jobs(&fresh, jb, jl) < 0) {
        free(jb);
        snprintf(snap->last_error, sizeof snap->last_error, "%s", fresh.last_error);
        return -1;
    }
    free(jb);
    /* Keep the newest outcomes from the unfiltered list. Active and queued
     * counts and the running job rows are reset and rebuilt from the status filters. */
    static const char *const live[] = {
        "/v1/jobs?status=claimed&limit=500",
        "/v1/jobs?status=running&limit=500",
        "/v1/jobs?status=queued&limit=500",
    };
    fresh.claimed = fresh.queued = fresh.jobs_total = fresh.njobs = fresh.nothers = 0;
    fresh.nseats = 0;
    for (size_t i = 0; i < sizeof live / sizeof live[0]; i++) {
        if (http_get(base_url, live[i], &jb, &jl) != 0) {
            snprintf(snap->last_error, sizeof snap->last_error, "jobs unreachable");
            return -1;
        }
        int rc = hive_bus_parse_jobs(&fresh, jb, jl);
        free(jb);
        if (rc < 0) {
            snprintf(snap->last_error, sizeof snap->last_error, "%s", fresh.last_error);
            return -1;
        }
    }
    if (http_get(base_url, "/v1/agents", &ab, &al) != 0) {
        snprintf(snap->last_error, sizeof snap->last_error, "agents unreachable");
        return -1;
    }
    int agents = hive_bus_parse_agents(&fresh, ab, al);
    /* The host panels are extra: a bus without /v1/hosts still shows jobs. */
    char *hb = NULL;
    size_t hl = 0;
    if (agents >= 0 && http_get(base_url, "/v1/hosts", &hb, &hl) != 0) hb = NULL, hl = 0;
    if (agents >= 0) hive_bus_parse_host(&fresh, hb, hl, ab, al);
    if (agents >= 0) hive_bus_parse_seats(&fresh, ab, al);
    free(hb);
    free(ab);
    if (agents < 0) {
        snprintf(snap->last_error, sizeof snap->last_error, "%s", fresh.last_error);
        return -1;
    }
    if (fresh.njobs > 0) fresh.worker_active = 1;
    fresh.ok = 1;
    fresh.read_at = time(NULL);
    *snap = fresh;
    return 0;
}

void hive_bus_poll_result(hive_snapshot *snap, int rc) {
    snap->ok = rc == 0;
    if (rc == 0) snap->failures = 0;
    else if (snap->failures < INT_MAX) snap->failures++;
}

/* ---- the reader thread -------------------------------------------------- */

struct hive_bus_reader {
    pthread_t th;
    pthread_mutex_t mu;
    pthread_cond_t wake;
    int running;
    char base[512];
    double interval;
    hive_snapshot snap;
    int have;
    int notify_fd;
};

static void *reader_main(void *arg) {
    struct hive_bus_reader *r = arg;
    for (;;) {
        pthread_mutex_lock(&r->mu);
        int run = r->running;
        pthread_mutex_unlock(&r->mu);
        if (!run) break;
        hive_snapshot tmp;
        pthread_mutex_lock(&r->mu);
        tmp = r->snap;
        pthread_mutex_unlock(&r->mu);
        int rc = hive_bus_fetch(r->base, &tmp);
        pthread_mutex_lock(&r->mu);
        hive_bus_poll_result(&tmp, rc);
        r->snap = tmp;
        r->have = 1;
        if (r->notify_fd >= 0) {
            uint64_t one = 1;
            (void)write(r->notify_fd, &one, sizeof one);
        }
        struct timespec deadline;
        clock_gettime(CLOCK_MONOTONIC, &deadline);
        time_t sec = (time_t)r->interval;
        deadline.tv_sec += sec;
        deadline.tv_nsec += (long)((r->interval - sec) * 1e9);
        if (deadline.tv_nsec >= 1000000000L) {
            deadline.tv_nsec -= 1000000000L;
            deadline.tv_sec++;
        }
        while (r->running &&
               pthread_cond_timedwait(&r->wake, &r->mu, &deadline) == 0) {}
        pthread_mutex_unlock(&r->mu);
    }
    return NULL;
}

struct hive_bus_reader *hive_bus_reader_start_notify(const char *base_url,
                                                       double interval_s, int notify_fd) {
    struct hive_bus_reader *r = calloc(1, sizeof *r);
    if (!r) return NULL;
    if (!base_url || strlen(base_url) >= sizeof r->base) { free(r); return NULL; }
    if (pthread_mutex_init(&r->mu, NULL) != 0) { free(r); return NULL; }
    pthread_condattr_t attr;
    int err = pthread_condattr_init(&attr);
    if (!err) {
        err = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
        if (!err) err = pthread_cond_init(&r->wake, &attr);
        pthread_condattr_destroy(&attr);
    }
    if (err) {
        pthread_mutex_destroy(&r->mu);
        free(r);
        return NULL;
    }
    hive_display_init(&r->snap);
    snprintf(r->base, sizeof r->base, "%s", base_url ? base_url : "");
    r->interval = interval_s > 0.25 ? interval_s : 0.25;
    r->running = 1;
    r->notify_fd = notify_fd;
    if (pthread_create(&r->th, NULL, reader_main, r) != 0) {
        pthread_cond_destroy(&r->wake);
        pthread_mutex_destroy(&r->mu);
        free(r);
        return NULL;
    }
    return r;
}

struct hive_bus_reader *hive_bus_reader_start(const char *base_url, double interval_s) {
    return hive_bus_reader_start_notify(base_url, interval_s, -1);
}

void hive_bus_reader_stop(struct hive_bus_reader *r) {
    if (!r) return;
    pthread_mutex_lock(&r->mu);
    r->running = 0;
    pthread_cond_signal(&r->wake);
    pthread_mutex_unlock(&r->mu);
    pthread_join(r->th, NULL);
    pthread_cond_destroy(&r->wake);
    pthread_mutex_destroy(&r->mu);
    free(r);
}

int hive_bus_reader_snapshot(struct hive_bus_reader *r, hive_snapshot *out) {
    if (!r || !out) return 0;
    pthread_mutex_lock(&r->mu);
    int have = r->have;
    if (have) *out = r->snap;
    pthread_mutex_unlock(&r->mu);
    return have;
}


void hive_display_init(hive_snapshot *snap) {
    const char *host = getenv("NCZ_HIVE_HOST");
    if (host && *host) snprintf(snap->host, sizeof snap->host, "%s", host);
    else gethostname(snap->host, sizeof snap->host - 1);
    for (char *p = snap->host; *p; p++)
        if ((unsigned char)*p < 32 || (unsigned char)*p > 126) *p = '?';
    snap->slots = snap->drain = snap->build_gate = snap->worker_active = -1;
    snprintf(snap->last_error, sizeof snap->last_error, "%s",
             getenv(HIVE_BUS_URL_ENV) && *getenv(HIVE_BUS_URL_ENV)
                 ? "waiting for Hive bus" : "no bus configured");
}

/* A job as it stands age seconds after it was read. */
static hh_job aged(const hh_job *job, long age) {
    hh_job j = *job;
    if (age <= 0) return j;
    if (j.elapsed_s >= 0 && j.elapsed_s <= LONG_MAX - age) j.elapsed_s += age;
    if (j.ended_ago_s >= 0 && j.ended_ago_s <= LONG_MAX - age) j.ended_ago_s += age;
    return j;
}

void hive_display_fields(hh_fields *f,
                         const hive_snapshot *snap, double t, int palette) {
    memset(f, 0, sizeof *f);
    snprintf(f->host, sizeof f->host, "%s", snap->host[0] ? snap->host : "this host");
    f->worker_active = snap->worker_active;
    f->slots = snap->slots;
    f->drain = snap->drain;
    f->build_gate = snap->build_gate;
    f->hosts_online = snap->hosts_online;
    f->queued = snap->queued;
    f->claimed = snap->claimed;
    f->completed = snap->completed;
    f->njobs = snap->njobs;
    f->jobs_total = snap->jobs_total;
    f->nwork = snap->nwork;
    f->nmach = snap->nmach;
    memcpy(f->work, snap->work, sizeof f->work);
    memcpy(f->mach, snap->mach, sizeof f->mach);
    memcpy(f->work_ink, snap->work_ink, sizeof f->work_ink);
    memcpy(f->mach_ink, snap->mach_ink, sizeof f->mach_ink);
    time_t wall = time(NULL);
    struct tm local;
    if (localtime_r(&wall, &local))
        strftime(f->clock, sizeof f->clock, "%Y-%m-%d %H:%M:%S", &local);
    long age = snap->read_at ? (long)difftime(wall, snap->read_at) : -1;
    if (snap->read_at && age < 0) age = 0;
    for (int i = 0; i < snap->njobs; i++) f->jobs[i] = aged(&snap->jobs[i], age);
    f->nothers = snap->nothers;
    for (int i = 0; i < snap->nothers; i++) f->others[i] = aged(&snap->others[i], age);
    f->nseats = snap->nseats;
    memcpy(f->seats, snap->seats, sizeof f->seats);
    f->ndone = snap->nevents < HH_DONE_ROWS ? snap->nevents : HH_DONE_ROWS;
    for (int i = 0; i < f->ndone; i++) f->done[i] = aged(&snap->events[i], age);
    /* A single missed poll keeps the screen as it is. Before the first good
     * read there is nothing to keep, so the reason shows at once. */
    f->stale = !snap->ok && (!snap->read_at || snap->failures >= HIVE_BUS_STALE_POLLS);
    f->stale_age_s = age;
    if (f->stale)
        snprintf(f->bus_status, sizeof f->bus_status, "%.95s", snap->last_error);
    f->t = t;
    hh_palette_fill(f, palette);
}
