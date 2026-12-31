/* SPDX-License-Identifier: Apache-2.0 */
/* The graphical Hive dashboard uses the Black Hole bitmap font. Composition
 * depends only on frame size, snapshot and scene time. The ANSI renderer
 * uses the same blocks with coordinates in terminal cells. */
#ifndef HIVE_HUD_H
#define HIVE_HUD_H

#include <stddef.h>
#include "blackhole_overlay.h"

/* The most lines one block holds, its heading included. */
#define HH_MAX_LINES 40
#define HH_PANEL_LINES 16
#define HH_PANEL_CHARS 72
#define HH_JOB_LINES 64
#define HH_DONE_ROWS 12
#define HH_SEATS 12
#define HH_MAX_CHARS 196
#define HH_ADVANCE (BHO_CELL_W + 1)

enum {
    HH_Q_TL = 0,   /* this host: name, worker state, slots, drain, build gate */
    HH_Q_TR = 1,   /* fleet: online hosts, queued, claimed, done recently */
    HH_Q_JOBS = 2, /* WORKING NOW: running jobs across the fleet */
    HH_Q_BRAND,
    HH_Q_WORK,
    HH_Q_MACHINE,
    HH_Q_DONE,
    HH_Q_SEATS,    /* subscription seats and what each is running */
    HH_Q_STATUS,
    HH_Q_COUNT,
    HH_Q_NONE = -1
};

/* What a line's ink means. The meaning picks the palette entry; it never
 * depends on colour alone, since every failure also carries a marker
 * character and STALE carries its tag text. */
enum {
    HH_INK_NORMAL, /* data */
    HH_INK_DIM,
    HH_INK_FAIL,
    HH_INK_CURSOR,
    HH_INK_HEAD,
    HH_INK_LABEL,
    HH_INK_RULE,
    HH_INK_JOB,    /* this host and warnings */
    HH_INK_COUNT
};

/* One job as the reader resolved it, running or finished. The description is
 * deliberately absent: the data screen never shows one. */
typedef struct {
    char short_id[16];   /* short job id, e.g. "01a28fad" */
    char host[24];       /* host that runs or ran the job; empty = unknown */
    char repo[32];       /* repository name */
    char branch[64];     /* branch name */
    char model[48];      /* model that owns the slot */
    char status[12];     /* "claimed", "running", "done", "failed", "canceled" */
    long elapsed_s;      /* seconds since the job started; < 0 = unknown */
    long ended_ago_s;    /* seconds since the job finished; < 0 = unknown */
    int local;           /* nonzero for this host's jobs */
    int id_from_repo;    /* short_id is a tracker fallback, not a bus ID */
} hh_job;

/* What a seat is doing. Each state also has its own word and marker. */
enum { HH_SEAT_IDLE, HH_SEAT_IN_USE, HH_SEAT_HELD, HH_SEAT_OFFLINE };

/* One subscription seat: an account with a vendor that some host drives. */
typedef struct {
    char key[16];        /* the bus name, e.g. "freebuff" or "muse-code" */
    char host[24];       /* host of its job, else the host reporting it */
    char job[16];        /* short ID of its job or task; empty when not in use */
    char model[32];      /* model in use, else the models the seat offers */
    char note[12];       /* why a held seat takes no work, e.g. "cooling" */
    int state;           /* HH_SEAT_* */
    int jobs;            /* jobs running on the seat */
} hh_seat;

typedef struct {
    /* top-left: this host */
    char host[48];
    int worker_active;    /* 1 when this host has an active worker */
    int slots;
    int drain;            /* slots being drained */
    int build_gate;       /* 1 when the build gate holds the worker back */
    /* top-right: the fleet */
    int hosts_online;
    int queued;
    int claimed;
    int completed;
    /* this host's running jobs, listed first */
    int njobs;
    hh_job jobs[HH_JOB_LINES];
    /* running jobs on the other hosts */
    int nothers;
    hh_job others[HH_JOB_LINES];
    /* recently finished jobs across the fleet, newest first */
    int ndone;
    hh_job done[HH_DONE_ROWS];
    /* subscription seats, in a fixed order */
    int nseats;
    hh_seat seats[HH_SEATS];
    /* freshness: stale is nonzero when the last read failed, and
     * stale_age_s is how long ago the last good read was (0 = just now). */
    int stale;
    long stale_age_s; /* negative before the first successful read */
    char bus_status[96];
    int jobs_total;
    /* everything the bus reports about this host, already composed */
    int nwork, nmach;
    char work[HH_PANEL_LINES][HH_PANEL_CHARS];
    char mach[HH_PANEL_LINES][HH_PANEL_CHARS];
    unsigned char work_ink[HH_PANEL_LINES], mach_ink[HH_PANEL_LINES];
    /* scene clock, used by the motion */
    double t;
    char clock[20];       /* local YYYY-MM-DD HH:MM:SS */
    int shell_input;      /* lock feed has no keyboard of its own */
    int status_only;      /* worker guard without bus data */
    /* the palette entries in the current palette (r,g,b in 0..1) */
    float palette[HH_INK_COUNT][4];
    /* background colour, near black with a faint palette tint */
    float bg[3];
    /* glow strength (0 = off), scanline strength (0 = off) */
    float glow;
    float scanline;
    /* palette name the fields were filled for; the screen's own state */
    int palette_id;
} hh_fields;

/* One composed block. x, y, w, h are in frame pixels with y measured DOWN
 * from the top-left corner of the frame. */
typedef struct {
    int q;
    float x, y, w, h;
    int px;                       /* cell height in pixels */
    int line_count;
    float line_y[HH_MAX_LINES];   /* top of each line */
    char lines[HH_MAX_LINES][HH_MAX_CHARS + 1];
    /* Per-line ink (HH_INK_*), one per line; zero = HH_INK_NORMAL. */
    unsigned char line_ink[HH_MAX_LINES];
    /* Nonzero entries override the line ink with (ink + 1). */
    unsigned char cell_ink[HH_MAX_LINES][HH_MAX_CHARS];
    int line_chars[HH_MAX_LINES];
    /* Per-line alpha: 1 = opaque, 0 = off screen. */
    float line_alpha[HH_MAX_LINES];
    int max_chars;                /* truncation width this block was given */
    int pitch;                    /* line pitch in pixels */
} hh_block;

typedef struct {
    int n;
    hh_block b[HH_Q_COUNT];
    int w, h;
    /* The palette this layout was composed for: the inks (r,g,b,a),
     * the background and the glow/scanline strengths; recorded so hh_draw
     * and the CPU capture need no separate fields. */
    float ink[HH_INK_COUNT][4];
    float bg[3];
    float glow;
    float scanline;
} hh_layout;

/* ---- palette ------------------------------------------------------------- */

/* Zero-initialized fields use the same default as the launcher. */
#define HH_PALETTE_COLOR 0
#define HH_PALETTE_PHOSPHOR 1
#define HH_PALETTE_AMBER 2
#define HH_PALETTE_MONO 3

/* Bright ink of each palette, as (r,g,b) in 0..1. The dim ink is
 * HH_DIM_FRAC of the bright one; the background is near black with a faint
 * tint of the bright ink. */
extern const float HH_PHOSPHOR_BRIGHT[3];
extern const float HH_AMBER_BRIGHT[3];
extern const float HH_MONO_BRIGHT[3];
#define HH_DIM_FRAC 0.40f
#define HH_BG_LUM 0.030f
/* Failure ink for the single-hue palettes. */
extern const float HH_FAIL_INK[3];
/* The glow pass: second pass offset by this many pixels, at this alpha. */
#define HH_GLOW_ALPHA 0.16f
#define HH_GLOW_DX 1
#define HH_GLOW_DY 1
/* Scanlines: every HH_SCANLINE_STEP pixel rows, at HH_SCANLINE_ALPHA. */
#define HH_SCANLINE_STEP 2
#define HH_SCANLINE_ALPHA 0.08f

/* A palette index by name: "color" (the default), "phosphor", "amber", "mono". An
 * unknown or empty name is the default, reported as such (returns the
 * default index and, when known != NULL, sets *known = 0). Never fails. */
int hh_palette_parse(const char *name, int *known);

/* Fill the inks and the background colour of palette p into f. An
 * out-of-range index clamps to color. */
void hh_palette_fill(hh_fields *f, int p);

/* The palette's display name ("color", "phosphor", "amber", "mono"); "" out of range. */
const char *hh_palette_name(int p);

/* ---- motion: pure functions of scene time ------------------------------ */

/* The operator line cursor is on for HH_CURSOR_ON_S,
 * off for HH_CURSOR_OFF_S, repeating. */
#define HH_CURSOR_ON_S 0.55
#define HH_CURSOR_OFF_S 0.45
int hh_cursor_blink(double t);

/* The graphical frame keeps its position this long between moves. Lists
 * turn their pages on the same beat, so both changes land together. */
#define HH_HOLD_S 15

/* Frame pacing for active and low-power displays. */
#define HH_DATA_HZ 2.0
#define HH_RENDER_HZ 10.0
#define HH_LOW_HZ 2.0
float hh_frame_hz(int visible, int low_power);

/* Frame pacing: 1 when a frame is due at scene time t, 0 when the last frame
 * must be presented again. The first call (last_out < 0) is always due. */
int hh_frame_due(double t, double last_out, float hz);

/* ---- layout ------------------------------------------------------------ */

/* Truncated copy: at most max_chars bytes, never splitting a UTF-8 sequence
 * (the composer only emits ASCII, so this is a plain clamp in practice).
 * max_chars < 0 is a no-op. */
void hh_trunc(char *out, size_t n, const char *in, int max_chars);

/* "m:ss" of a non-negative number of seconds; negative clamps to 0:00. */
void hh_elapsed(char *out, size_t n, long seconds);

/* Time since something happened: "45s", "12m", "3h05m", "2d4h". */
void hh_age(char *out, size_t n, long seconds);

/* Compose and place every block for a frame of w x h pixels. Returns -1
 * (with l->n = 0) when the frame cannot hold text. */
int hh_layout_build(hh_layout *l, const hh_fields *f, int w, int h);

/* The GL and software renderers use the same ink roles and pixel grid. */
int hh_cell_ink(const hh_block *b, int line, int col);
/* Compose terminal cells and return the arrangement for ANSI redraws. */
int hh_console_layout(hh_layout *l, const hh_fields *f, int cols, int rows);
int hh_line_ink(const hh_block *b, int line);
void hh_draw(const hh_layout *l, int w, int h);
void hh_draw_ex(const hh_layout *l, int w, int h, const hh_fields *f);
void hh_release(void);

#endif
