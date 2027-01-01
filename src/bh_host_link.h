/* SPDX-License-Identifier: Apache-2.0 */
/* Windows: what the Black Hole app (ports/winui) and its engine process share.
 * The app makes one block and one composition surface for each engine it
 * starts and passes both handles as --host-link=<block>,<surface>. The engine
 * draws into a swap chain on the surface; the app shows it in a
 * SwapChainPanel. C and C++, both 64 bit. */
#ifndef BH_HOST_LINK_H
#define BH_HOST_LINK_H
#include <stdint.h>

#define BH_LINK_MAGIC 0x4C4E4842u /* "BHNL" */
#define BH_LINK_VERSION 5u
/* The last picture of a film scene, for the dissolve into the next one. */
#define BH_LINK_SNAPSHOT_BYTES (4096u * 2560u * 4u)

typedef struct {
    uint32_t magic, version;
    /* The app writes these. */
    uint32_t app_pid;
    int32_t width, height; /* the panel, in pixels */
    float scale;           /* pixels a point */
    float view[6];         /* yaw, pitch, zoom, roll, pan_x, pan_y */
    float rate;            /* scene seconds a second; 0 while paused */
    int32_t hud;
    int32_t tour;          /* 0 the engine's own, -1 automatic, -2 off, n: flight n - 1 */
    int32_t visible;       /* 0 while the window is minimized */
    int32_t photo_seq;     /* raised for each picture asked for */
    int32_t share_seq;     /* raised for each share card asked for */
    int32_t quit;
    char pick[64];         /* "o:<object>" or "f:<view>", for the share card */
    /* "The Traveler" (bh_traveler.h): the film's second, negative when no film
     * runs, the cue this engine draws and the scene's clock at its start. */
    double film_t, film_start;
    int32_t film_cue;
    int32_t keep_seq;      /* raised: put the picture in the snapshot */
    int32_t old_seq, old_width, old_height; /* a snapshot to dissolve from */
    int32_t quiet;         /* the app is playing something: the engine does not */
    double start_time;     /* the scene's clock at the start: a moment carried on */
    char palette[32];      /* new colors for the running picture, or empty */
    int32_t compare;       /* "Birth and Burst": the collapse beside the burst */
    /* Panel pixels the app's controls cover at the left, top, right and bottom;
     * the readouts keep clear of them. */
    float safe[4];
    /* Manual flight, as bh_touch.h has it: the eye's place in r_s and how much
     * of it applies (0..1), then where it looks and 0. */
    float eye[8];
    /* The engine writes these. */
    int32_t ready;         /* a picture is on the surface */
    double moment;         /* the scene's clock in the last frame */
    uint32_t frames;
    int32_t cells, ray_state, ray_hidden, cells_only;
    int32_t ray_estimate;  /* seconds the last ray marcher build took here, 0: none */
    int32_t photo_done, share_done; /* the sequence last written to disk */
    int32_t failed;        /* the sequence that could not be written */
    int32_t kept_seq, kept_width, kept_height;
    char scene[32];
    char renderer[160];
    char error[128];       /* why there is no picture */
    char object[64];       /* the catalog object drawn, or empty */
    /* The tour camera: flying, the view it flies, what the flight is doing
     * (BhManeuverKind) and how far along the view is, 0..1. */
    int32_t touring, maneuver;
    float tour_progress;
    char tour_view[96];
    /* A still for the app's pages, without the readouts: the app raises
     * grab_seq; the engine puts the next frame in the snapshot, top row first,
     * and then raises grabbed_seq. */
    int32_t grab_seq;
    int32_t grabbed_seq, grab_width, grab_height;
    /* Where the scene's own camera stands around a single hole, in r_s; all
     * zero when there is none. Manual flight starts there. */
    float camera[3];
} BhHostLink;

#endif
