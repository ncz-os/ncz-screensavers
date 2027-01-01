/* SPDX-License-Identifier: Apache-2.0 */
/* bh_score.h - which piece of the soundtrack plays when.
 *
 * Arithmetic and tables only, no audio and no clock: the player calls
 * bhs_boundary() at bar lines and at the end of a pass, and plays what it
 * answers. Rules: cue-map.json of the score; table in docs/SOUNDTRACK.md. */
#ifndef BH_SCORE_H
#define BH_SCORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define BHS_RATE 44100
#define BHS_KEEP (-1)    /* go on as it is */
#define BHS_SILENCE (-2) /* let it ring, then nothing until something happens */

/* What bhs_choose takes besides a piece's index. */
#define BHS_FOLLOW (-1)   /* the music follows the scene */
#define BHS_AMBIENCE (-2) /* it follows the scene, and sounds its atmosphere without the theme */

typedef struct { const char *id, *title, *style, *mix; float radio_gain, data_gain; } BhsTrack;
typedef struct { int track; const char *name; long start, frames, bar; int loop, walk; } BhsSection;
/* after: a section, -1 = none (wait), -2 = not said. */
typedef struct { const char *event; int section, after; } BhsEntry;
typedef struct { const char *name; int first, count; } BhsScene;
typedef struct { const char *name; int enter, hold, min_seconds, leave, rotate_count, rotate[4]; } BhsMomentInfo;

/* Same order as bhs_moments (highest priority first). */
typedef enum {
    BHS_OBJECT_DESTROYED, BHS_TOO_CLOSE, BHS_HUGE_REVEAL, BHS_PILOT, BHS_TOURING,
    BHS_FIRST_LAUNCH, BHS_READING, BHS_DRIFT, BHS_IDLE_NIGHT, BHS_MOMENTS
} BhsMoment;

typedef struct {
    int scene;          /* -1: none */
    int entry;          /* in the scene's program */
    int section;        /* playing, or -1 */
    int moment;         /* playing, or -1 */
    int passes;         /* of the current section */
    long held;          /* frames the current moment has played */
    unsigned wanted;    /* bit per BhsMoment */
    unsigned once;      /* of those, the ones the next start uses up */
    int event_entry;    /* entry an event asked for, or -1 */
    unsigned stale;     /* moments that were up when the scene changed */
    bool moved;         /* the scene changed: do not wait for a bar line */
    bool restart;       /* the scene or a moment changed: choose again */
    int choice;         /* the piece the viewer chose, or -1: follow the scene */
    uint64_t heard;     /* sections played since their piece was last gone through */
    char phase[64];     /* the engine's last stage text */
    bool approaching;
} BhScore;

void bhs_init(BhScore *s);
/* The viewer's choice: a piece, BHS_FOLLOW (the start) or BHS_AMBIENCE. A chosen
 * piece goes through all its sections in the order of the mix, whatever scene,
 * event or moment comes. If it is the one already playing, it carries on from
 * where it is. */
void bhs_choose(BhScore *s, int track);
/* The engine's scene name; NULL or unknown = no scene program. A change from
 * one scene to another ends the running moment and sets moved: the new scene's
 * piece is due at once. A moment still up then stays quiet until its trigger
 * goes false and true again. */
void bhs_scene(BhScore *s, const char *scene);
/* An event of the cue map. False when the scene has no entry for it. */
bool bhs_event(BhScore *s, const char *event);
/* A moment's trigger is true or false now. */
void bhs_moment(BhScore *s, BhsMoment moment, bool on);
/* A one-time moment: it stays requested until a boundary starts it, then
 * plays its minimum. */
void bhs_moment_once(BhScore *s, BhsMoment moment);
/* The engine's stage text (bhd_state.shot). Turns the stages the engine really
 * names into events; returns the event or NULL. */
const char *bhs_phase(BhScore *s, const char *phase);
/* No section plays twice in a row and none comes back before the others of its
 * piece had their turn: each gets one pass, then the next unheard one follows.
 * Only a section tied to what the picture does repeats with its event.
 *
 * Called at a bar line or at the end of a pass of the current section, or at
 * any time while silent. played = frames since the last call. Returns a section
 * to start now, BHS_KEEP or BHS_SILENCE. */
int bhs_boundary(BhScore *s, long played, bool pass_ended);

int bhs_section_count(void);
const BhsSection *bhs_section(int i);
int bhs_track_count(void);
const BhsTrack *bhs_track(int i);
const char *bhs_credit(void);
/* True for an event some engine stage or app action can raise. */
bool bhs_event_exposed(const char *scene, const char *event);

#ifdef __cplusplus
}
#endif
#endif
