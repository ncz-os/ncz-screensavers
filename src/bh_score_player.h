/* SPDX-License-Identifier: Apache-2.0 */
/* bh_score_player.h - plays what bh_score.h chooses: gapless loops, the ALMA
 * and data layers on top, and no change without a ramp: a 3 s equal-power
 * crossfade between sections and pieces (on the bar line, or at once for a new
 * scene), 1 s in and out for pause and Music off. No audio device and no file
 * format here: the host gives a loader and pulls samples.
 *
 * Threads: bhp_render on the audio thread; everything else on one other
 * thread (on Apple, one serial queue). */
#ifndef BH_SCORE_PLAYER_H
#define BH_SCORE_PLAYER_H

#include <stdint.h>
#include "bh_score.h"

typedef struct BhPlayer BhPlayer;

/* Stereo int16 frames [start, start + frames) of an asset at BHS_RATE;
 * frames < 0 = to the end. Returns a malloc'd buffer and its length, or NULL. */
typedef int16_t *(*BhpLoad)(void *context, const char *name, long start, long frames, long *got);

BhPlayer *bhp_new(BhpLoad load, void *context);
void bhp_free(BhPlayer *p); /* after the audio has stopped */

void bhp_settings(BhPlayer *p, bool music, float volume, bool radio, bool data);
/* The score's inputs, as bh_score.h names them. A choice of piece crossfades at
 * once; -1 follows the scene again. */
void bhp_choose(BhPlayer *p, int track);
void bhp_scene(BhPlayer *p, const char *scene);
void bhp_phase(BhPlayer *p, const char *phase);
void bhp_moment(BhPlayer *p, BhsMoment moment, bool on);
void bhp_moment_once(BhPlayer *p, BhsMoment moment);
/* The host can or cannot sound just now (app hidden, someone else's audio). */
void bhp_run(BhPlayer *p, bool on);
/* Faded out after bhp_run(false): the output may be closed. */
bool bhp_quiet(BhPlayer *p);
/* The output was closed under us (an interruption): the music goes on from
 * where it was, its level rising from silence. */
void bhp_reset(BhPlayer *p);
/* Plays one approved mix as it is, also with Music off; -1 = back to the score.
 * It goes back by itself before the mix ends. */
void bhp_piece(BhPlayer *p, int track);
/* The mix that plays, or -1. Like bhp_piece(), for the thread that polls only:
 * other threads ask bha_playing_piece(), which reads atomics. */
int bhp_playing_piece(BhPlayer *p);
/* Decides and decodes what comes next. Call about ten times a second. */
void bhp_poll(BhPlayer *p);
/* Interleaved stereo float. */
void bhp_render(BhPlayer *p, float *out, int frames);
/* The section that sounds, or -1. */
int bhp_section(BhPlayer *p);

#endif
