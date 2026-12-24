/* SPDX-License-Identifier: Apache-2.0 */
/* hive_bus.h - the hive data screen's read of the Hive bus.
 *
 * The reader is deliberately boring and read-only:
 *   - GET only, no body, no credentials, no cookies;
 *   - the base URL comes from the environment (NCZ_HIVE_URL). There is no
 *     default host and no default IP in the tree: with the variable unset the
 *     reader resolves nothing and the screen shows "no bus configured";
 *   - two short timeouts, connect and total, so a dead bus cannot stall the
 *     screen: the read runs on a worker thread, the draw thread only ever
 *     reads the last snapshot;
 *   - on any failure the last good snapshot is kept and marked STALE with its
 *     age; the reader never crashes the saver and never blocks drawing;
 *   - the JSON parser is a small extractor: it walks the document, matches the
 *     field names it knows and copies only the bounded strings it shows (id,
 *     repo, branch, model, status, counters). A job description is never
 *     copied and never has a field to land in.
 *
 * Everything except the thread wrapper is pure C over strings, so
 * tests/test_hive_bus.c drives it without a network.
 */
#ifndef HIVE_BUS_H
#define HIVE_BUS_H

#include <stddef.h>
#include <time.h>
#include "hive_hud.h"

#define HIVE_BUS_URL_ENV "NCZ_HIVE_URL"
#define HIVE_BUS_MAX_BODY (4u * 1024u * 1024u)
#define HIVE_BUS_MAX_JOBS HH_JOB_LINES
#define HIVE_BUS_MAX_EVENTS 64

typedef struct {
    int ok;                 /* nonzero when the snapshot came from a good read */
    int failures;           /* failed polls in a row since the last good read */
    time_t read_at;         /* wall time of the last good read (0 = never) */
    /* this host */
    char host[48];
    int worker_active;
    int slots;
    int drain;
    int build_gate;
    /* fleet */
    int hosts_online;
    int queued;
    int claimed;
    int completed;
    /* this host's jobs */
    int jobs_total;
    int njobs;
    hh_job jobs[HIVE_BUS_MAX_JOBS];
    /* running jobs on the other hosts */
    int nothers;
    hh_job others[HIVE_BUS_MAX_JOBS];
    /* recently finished jobs, newest first: "done", "failed" or "canceled" */
    int nevents;
    hh_job events[HIVE_BUS_MAX_EVENTS];
    /* subscription seats: the active jobs that name one, then /v1/agents */
    int nseats;
    hh_seat seats[HH_SEATS];
    /* this host as /v1/hosts and /v1/agents describe it */
    int nwork, nmach;
    char work[HH_PANEL_LINES][HH_PANEL_CHARS];
    char mach[HH_PANEL_LINES][HH_PANEL_CHARS];
    unsigned char work_ink[HH_PANEL_LINES], mach_ink[HH_PANEL_LINES];
    char last_error[128];
} hive_snapshot;

/* Parse GET /v1/jobs and GET /v1/agents responses. Returns the number of
 * recognized objects, or -1 on invalid input (with snapshot->last_error set).
 * Jobs arrays require object entries.
 * The two documents are passed separately because they are two GETs. */
int hive_bus_parse_jobs(hive_snapshot *snap, const char *json, size_t len);
int hive_bus_parse_agents(hive_snapshot *snap, const char *json, size_t len);

/* One synchronous read: GET <base>/v1/jobs and GET <base>/v1/agents, with
 * the timeouts above. Returns 0 on success (both GETs answered 200) and -1
 * on any failure with snap->last_error set; 2 = no base URL configured
 * (NCZ_HIVE_URL unset or empty). */
int hive_bus_fetch(const char *base_url, hive_snapshot *snap);
/* Seats to list even when the bus reports nothing for them, in display
 * order: a comma-separated list of bus names. Set but empty lists only the
 * seats the bus reports. */
#define HIVE_BUS_SEATS_ENV "NCZ_HIVE_SEATS"
#define HIVE_BUS_SEATS_DEFAULT "freebuff,codex,agy,grok,muse-code,hanzo"

/* Complete the seat list from the /v1/agents document, after the jobs
 * documents: a seat is the agent of kind codex or freebuff-worker, or any
 * agent with metadata.seat. Needs no request of its own. A listed seat with
 * no online agent and no active job reads offline. */
void hive_bus_parse_seats(hive_snapshot *snap, const char *agents, size_t len);

/* One failed poll is not an outage. The screen keeps its last good data at
 * full brightness until this many polls in a row have failed. */
#define HIVE_BUS_STALE_POLLS 2
/* Record the result of one hive_bus_fetch on the snapshot it was given. */
void hive_bus_poll_result(hive_snapshot *snap, int rc);

/* Compose the two host panels from the /v1/hosts and /v1/agents documents. */
void hive_bus_parse_host(hive_snapshot *snap, const char *hosts, size_t hosts_len,
                         const char *agents, size_t agents_len);

/* The thread wrapper: a background reader that polls the bus every
 * interval_s and hands snapshots to the draw thread under a mutex. */
struct hive_bus_reader;
struct hive_bus_reader *hive_bus_reader_start(const char *base_url, double interval_s);
/* Optional nonblocking eventfd. Keep it open until the reader stops. */
struct hive_bus_reader *hive_bus_reader_start_notify(const char *base_url,
                                                       double interval_s, int notify_fd);
void hive_bus_reader_stop(struct hive_bus_reader *r);
/* Copy the latest snapshot; 0 when there is none. */
int hive_bus_reader_snapshot(struct hive_bus_reader *r, hive_snapshot *out);

/* Compose the shared fields. */
void hive_display_fields(hh_fields *f,
                         const hive_snapshot *snap, double t, int palette);
void hive_display_init(hive_snapshot *snap);

#endif
