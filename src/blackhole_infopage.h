/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_infopage.h - the Linux data page: the Info content of the apps in
 * large type, with the scene's picture, turning its own pages.
 *
 * Content comes from blackhole_info_gen.h (made from the files the apps load);
 * the live values come from the data screen state (blackhole_datapanel.h).
 * Text is laid out with Pango and drawn with Cairo, so nothing is measured by
 * counting characters: every block is paged or shrunk until it fits.
 *
 * Pure C, no GL. See docs/BLACKHOLE-DATA-SCREEN.md.
 */
#ifndef BLACKHOLE_INFOPAGE_H
#define BLACKHOLE_INFOPAGE_H

#include "blackhole_datapanel.h"

typedef struct bhi bhi;

typedef struct {
    const unsigned char *rgba;  /* premultiplied, row 0 = top; owned by the bhi */
    int w, h;                   /* buffer size */
    int x, y;                   /* top left on the output, drift included */
    int changed;                /* nonzero: the pixels differ from the last call */
} bhi_image;

/* picture_dir holds the learn-*.jpg files (NULL: NCZ_BLACKHOLE_LEARN_DIR, else
 * the installed directory). shown_file names a file that records that "What RS
 * means" has been shown in this saver session (NULL or "": this process only). */
bhi *bhi_new(const char *picture_dir, const char *shown_file);
void bhi_free(bhi *p);

/* The page for panel time t on an output of W x H. overlay: a translucent panel
 * at the right of the picture instead of the whole screen. Returns 0, or -1
 * when there is no sheet for this state (the caller draws the data screen). */
int bhi_frame(bhi *p, const bhd_state *st, double age_s, double t, int W, int H, int overlay, bhi_image *out);

/* For tests and stills. */
/* The term on a Definitions page, else "". */
const char *bhi_page_term(const bhi *p);
/* US units where a definition has them. */
void bhi_set_imperial(bhi *p, int imperial);
/* The running picture. The scene process saves a frame without readouts beside
 * its session state file; the data page shows that instead of the shipped
 * picture. rgba: bottom row first, as glReadPixels returns it. Returns 0 when
 * written, 1 when the frame is too dark to be worth showing, -1 on error. */
int bhi_snapshot_write(const char *state_path, const char *scene, const char *preset,
                       const unsigned char *rgba, int w, int h);
/* The session state file beside which snapshots are looked for. */
void bhi_set_snapshot(bhi *p, const char *state_path);
int bhi_page_count(const bhi *p);
int bhi_page_index(const bhi *p);
const char *bhi_page_heading(const bhi *p);
/* How many text blocks of the last drawing did not fit their box at the
 * smallest size. Zero unless the layout is wrong. */
int bhi_overflows(const bhi *p);
/* Turn to page n (tests and stills). */
void bhi_goto(bhi *p, int n, double t);

#endif
