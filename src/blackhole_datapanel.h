/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_datapanel.h - the Black Hole data screen.
 *
 * On a multi-screen desktop one screen renders the scene and every other screen
 * shows this panel: a live data sheet for the object the scene depicts, drawn on
 * the CPU with the compiled-in bitmap font (no ray marching, no shader work).
 * See docs/BLACKHOLE-DATA-SCREEN.md.
 *
 * Two processes cooperate through a small state file, named by a session id:
 *
 *   scene process  (screen-role=scene, session=ID)  writes the file about once a second
 *   data process   (screen-role=data,  session=ID)  reads it and draws the panel
 *
 * The state carries the resolved scene values (object, seed, mass, spin, view
 * angle, shot, rates, fps, render size). Catalog facts (type, host, distance,
 * mass range and method) are looked up from the object id by the reader, so
 * both screens always name the same object from the same catalog.
 *
 * Everything in this file is pure C (no GL), so tests render the panel headless.
 * Rules: a value the engine did not resolve is omitted, never printed as "-";
 * the panel is never black (before the first state it shows a standby sheet);
 * all content drifts so no pixel stays lit (burn-in): up to 5 u pixels in a Lissajous path.
 */
#ifndef BLACKHOLE_DATAPANEL_H
#define BLACKHOLE_DATAPANEL_H

#include <stddef.h>

#define BHD_STATE_VERSION 1
/* A state older than this is shown as "scene link lost" (the content stays). */
#define BHD_STALE_S 8.0
/* Default panel redraw rate. */
#define BHD_DEFAULT_FPS 15

typedef struct {
    int valid;                  /* 0 = no state has ever been read */
    char preset[48];            /* catalog preset id of the object ("" = none) */
    char scene[24];             /* engine scene name */
    unsigned long seed;
    double mass_msun;           /* scene mass; 0 = unknown */
    int mass_illustrative;      /* mass is an artistic draw, not the object's */
    int has_spin; float spin; char spin_basis[8];
    int has_view; float view_deg;   /* camera elevation above the disk plane */
    char accretion[8];          /* "disk", "riaf", "none" or "" */
    int jet;                    /* catalog jet model flag, -1 unknown */
    char rendered_flow[12];     /* resolved flow uniform, empty for old state files */
    int rendered_jet;           /* resolved jet layer, -1 unknown */
    int burst;                  /* short -1, long 1, unspecified 0 */
    char phase_id[24], phase_variant[16];
    double phase_value, phase_period;
    char shot[48];              /* current shot / phase text */
    char encounter[48];         /* flight plan name */
    double traj_e, traj_rp_rs;   /* flight camera Kepler hyperbola: eccentricity and periapsis in R_s; 0 = none */
    char palette[16];
    double sim_s;               /* physical time covered; < 0 = none */
    double time_rate;           /* physical seconds per real second; 0 = none */
    int has_fps; float fps;
    int render_w, render_h; float render_scale;
    char gpu_class[16]; char renderer[64];
    double scene_time_s;        /* scene clock at write time */
    long long wall_ms;          /* unix ms at write time */
    long writer_pid;
} bhd_state;

typedef struct { char label[64]; char value[200]; char detail[176]; int group; } bhd_row;   /* detail: method text, shown when it fits */
#define BHD_MAX_ROWS 32
#define BHD_MAX_BLOCKS 4
typedef struct { char head[32]; char text[640]; } bhd_block;
#define BHD_GROUP_OBJECT 0
#define BHD_GROUP_LIVE 1

/* The panel text, composed from a state. Pure data: tests read it. */
typedef struct {
    char title[64], type[100], host[100], badge[48], link[48];
    bhd_row rows[BHD_MAX_ROWS];
    int nrows;
    const char *marquee;        /* points at static catalog text */
    int has_view; float view_deg;
    int jet;                    /* 1 / 0 / -1 */
    char accretion[8];
    int standby;                /* no state yet */
    bhd_block blocks[BHD_MAX_BLOCKS];   /* what you are looking at, science note, did you know, references */
    int nblocks;
} bhd_view;

/* --- text formatting (exposed for tests) --- */
void bhd_fmt_mass(char *out, size_t n, double msun);        /* "4.297 million Suns" */
void bhd_fmt_distance(char *out, size_t n, double pc);      /* "8,277 pc (27,000 ly)" */
void bhd_fmt_duration(char *out, size_t n, double s);       /* "2.4 ms", "3.1 s", "1.2 h" */

/* --- state --- */
const char *bhd_rendered_flow_label(float flow);
void bhd_state_init(bhd_state *st);
/* key=value text; returns bytes written or 0 when n is too small. */
size_t bhd_state_format(const bhd_state *st, char *out, size_t n);
/* Parse text from bhd_state_format; 0 on success, -1 when it is not a state. */
int bhd_state_parse(bhd_state *st, const char *text);
/* Session ids are [A-Za-z0-9_.-], 1..48 characters. */
int bhd_session_ok(const char *id);
/* Full path of the state file for a session; 0 on success. Directory order:
 * NCZ_SESSION_DIR, XDG_RUNTIME_DIR/ncz-saver, TMPDIR/ncz-saver (TEMP on Windows),
 * ~/.cache/ncz-screensavers. */
int bhd_state_path(char *out, size_t n, const char *session);
/* Atomic write (temp file + rename), creating the directory; 0 on success. */
int bhd_state_write(const char *path, const bhd_state *st);
/* Read and parse; 0 on success, -1 when missing or not a state. */
int bhd_state_read(const char *path, bhd_state *st);
void bhd_state_remove(const char *path);
/* Unix time in ms. */
long long bhd_wall_ms(void);

/* Cited figures of the data sheet for this object, or else for this scene
 * (either may be NULL). Figure i as a label, a value and its confidence word.
 * Returns 0 past the last one. */
int bhd_figure(const char *preset, const char *scene, int i, char *label, size_t ln,
               char *value, size_t vn, char *confidence, size_t cn);

/* --- composition and rendering --- */
/* st may be NULL or !valid (standby sheet). age_s = seconds since the state was
 * written (extrapolates the clocks); uptime_s = panel process uptime; t selects
 * the standby fact. */
void bhd_compose(const bhd_state *st, double age_s, double uptime_s, double t, bhd_view *v);
/* The same for a panel of the given aspect (a bhf_aspect: wide, square, portrait), which sets
 * the length budget of every text block. Facts rotate without repeats within one object and
 * launch seed; bhd_reset_facts forgets the schedule. */
void bhd_compose_ex(const bhd_state *st, double age_s, double uptime_s, double t, int aspect, bhd_view *v);
void bhd_reset_facts(void);
/* Draw the panel into rgba (w*h*4 bytes, row 0 = top, opaque). t is the panel
 * clock in seconds: it moves the marquee and the burn-in drift. Returns 0, or -1
 * for a canvas under 160x120. */
int bhd_render(const bhd_view *v, int w, int h, double t, unsigned char *rgba);
/* The integer pixel scale the GL presenter uses: the smallest k >= 1 with
 * w/k and h/k both <= 1920, so a 4K surface draws a 1920x1080 panel, nearest
 * upscaled. */
int bhd_logical_scale(int w, int h);

/* --- GL presenter (blackhole_datapanel_gl.c; no-op stubs without GLES3) --- */
/* Draw the w x h panel over the whole viewport vp_w x vp_h of the currently bound
 * framebuffer (it does not rebind one), nearest filtered. upload nonzero re-sends the pixels. */
void bhdg_present(const unsigned char *rgba, int w, int h, int vp_w, int vp_h, int upload);
/* The w x h image at its own size with its top left at (x, y) of an output out_h
 * rows high; blend: premultiplied alpha over what is there. */
void bhdg_present_at(const unsigned char *rgba, int w, int h, int x, int y, int out_h, int upload, int blend);
void bhdg_release(void);

#endif
