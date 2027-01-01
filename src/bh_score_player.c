/* SPDX-License-Identifier: Apache-2.0 */
#include "bh_score_player.h"
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Decide this long before a boundary: the next section is decoded in it. */
#define LOOK BHS_RATE
/* A one-shot's file runs this long past its end. */
#define TAIL (BHS_RATE / 2)
/* Section to section, piece to piece: equal power. */
#define FADE (3 * BHS_RATE)
/* Pause, resume, Music off and on. */
#define RUN_FADE BHS_RATE
/* Polls a new scene has to hold before its piece is fetched, so that flipping
 * through scenes does not start a piece for each. */
#define SETTLE 6
/* Sections still fading out. */
#define VOICES 8

typedef struct {
    int section, loop;
    long frames, bar;
    float radio_gain, data_gain;
    int16_t *music, *radio, *data, *chirp, *ambience;
    long music_n, radio_n, data_n, chirp_n, ambience_n;
} Clip;

/* A clip that sounds: rising to full by a sine, falling by a cosine from where
 * it was, so that the two halves of a change add to constant power. */
typedef struct {
    Clip *clip;
    long pos, chirp_pos, t, len; /* t of len frames of the ramp done */
    float gain, from;
} Voice;

struct BhPlayer {
    BhScore score;
    BhpLoad load;
    void *context;
    pthread_mutex_t lock;
    /* Under the lock. */
    Voice now, out[VOICES];
    Clip *next, *spent[VOICES + 2];
    bool stop;           /* at "at": let "now" go and start nothing */
    long at, counted, played, len; /* len: of the running fade */
    int wraps;
    bool music, running;
    float run;           /* 0..1 along the pause ramp */
    float want_music, want_radio, want_data;
    float gain_music, gain_radio, gain_data;
    float ambience;     /* 0 = the music, 1 = its ALMA and data layers only */
    /* The poll thread's own. */
    long decided;       /* the boundary already asked about */
    int decided_wraps, settle, piece;
    bool chirp_due;
};

static void clip_free(Clip *c)
{
    if (!c) return;
    free(c->music);
    free(c->radio);
    free(c->data);
    free(c->chirp);
    free(c->ambience);
    free(c);
}

static Clip *clip_load(BhPlayer *p, int section)
{
    const BhsSection *s = bhs_section(section);
    if (!s) return NULL; /* nothing was playing */
    const BhsTrack *t = bhs_track(s->track);
    char name[96];
    Clip *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->section = section;
    c->loop = s->loop;
    c->frames = s->frames;
    c->bar = s->bar;
    c->radio_gain = t->radio_gain;
    c->data_gain = t->data_gain;
    snprintf(name, sizeof name, "%s--%s.caf", t->id, s->name);
    c->music = p->load(p->context, name, 0, -1, &c->music_n);
    if (!c->music) {
        clip_free(c);
        return NULL;
    }
    long want = s->frames + (s->loop ? 0 : TAIL);
    snprintf(name, sizeof name, "%s--radio-layer.caf", t->id);
    if (t->radio_gain > 0.f) c->radio = p->load(p->context, name, s->start, want, &c->radio_n);
    snprintf(name, sizeof name, "%s--data-layer.caf", t->id);
    if (t->data_gain > 0.f) c->data = p->load(p->context, name, s->start, want, &c->data_n);
    /* Always: "Ambience only" may be chosen while the section plays. */
    snprintf(name, sizeof name, "%s--ambience-layer.caf", t->id);
    c->ambience = p->load(p->context, name, s->start, want, &c->ambience_n);
    if (p->chirp_due && !strcmp(s->name, "flash")) {
        c->chirp = p->load(p->context, "chirp.caf", 0, -1, &c->chirp_n);
        p->chirp_due = false;
    }
    return c;
}

/* An approved mix, whole and alone. */
static Clip *piece_load(BhPlayer *p, int track)
{
    Clip *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->section = -1;
    c->music = p->load(p->context, bhs_track(track)->mix, 0, -1, &c->music_n);
    if (!c->music) {
        clip_free(c);
        return NULL;
    }
    c->frames = c->bar = c->music_n;
    return c;
}

BhPlayer *bhp_new(BhpLoad load, void *context)
{
    BhPlayer *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    bhs_init(&p->score);
    p->load = load;
    p->context = context;
    pthread_mutex_init(&p->lock, NULL);
    p->decided = -1;
    p->want_radio = p->want_data = 1.f;
    p->running = true;
    p->piece = -1;
    return p;
}

void bhp_free(BhPlayer *p)
{
    if (!p) return;
    clip_free(p->now.clip);
    clip_free(p->next);
    for (int i = 0; i < VOICES; i++) clip_free(p->out[i].clip);
    for (int i = 0; i < VOICES + 2; i++) clip_free(p->spent[i]);
    pthread_mutex_destroy(&p->lock);
    free(p);
}

void bhp_settings(BhPlayer *p, bool music, float volume, bool radio, bool data)
{
    float v = volume < 0.f ? 0.f : volume > 1.f ? 1.f : volume;
    pthread_mutex_lock(&p->lock);
    p->music = music;
    p->want_music = v;
    p->want_radio = radio ? 1.f : 0.f;
    p->want_data = data ? 1.f : 0.f;
    pthread_mutex_unlock(&p->lock);
}

void bhp_scene(BhPlayer *p, const char *scene)
{
    int before = p->score.scene;
    bhs_scene(&p->score, scene);
    if (before == p->score.scene) return;
    p->decided = -1;
    if (!p->score.moved) return;
    p->settle = SETTLE;
    bhp_piece(p, -1); /* the music follows the picture */
}

void bhp_choose(BhPlayer *p, int track)
{
    int before = p->score.choice;
    pthread_mutex_lock(&p->lock); /* the mixer reads the choice */
    bhs_choose(&p->score, track);
    pthread_mutex_unlock(&p->lock);
    if (before == p->score.choice) return;
    if (before < 0 && p->score.choice < 0) {
        bhp_piece(p, -1);
        return;
    }
    p->decided = -1;
    p->settle = 1; /* asked for: no waiting to see whether the viewer stays */
    bhp_piece(p, -1);
}

void bhp_phase(BhPlayer *p, const char *phase)
{
    const char *event = bhs_phase(&p->score, phase);
    if (!event) return;
    if (!strcmp(event, "holes-meet")) p->chirp_due = true;
    p->decided = -1;
}

void bhp_moment(BhPlayer *p, BhsMoment moment, bool on)
{
    unsigned before = p->score.wanted;
    bhs_moment(&p->score, moment, on);
    if (before != p->score.wanted) p->decided = -1;
}

void bhp_moment_once(BhPlayer *p, BhsMoment moment)
{
    unsigned before = p->score.wanted;
    bhs_moment_once(&p->score, moment);
    if (before != p->score.wanted) p->decided = -1;
}

void bhp_run(BhPlayer *p, bool on)
{
    pthread_mutex_lock(&p->lock);
    p->running = on;
    pthread_mutex_unlock(&p->lock);
}

static bool audible(const BhPlayer *p) { return p->running && (p->music || p->piece >= 0); }

bool bhp_quiet(BhPlayer *p)
{
    pthread_mutex_lock(&p->lock);
    bool quiet = !audible(p) && p->run <= 0.f;
    pthread_mutex_unlock(&p->lock);
    return quiet;
}

void bhp_reset(BhPlayer *p)
{
    pthread_mutex_lock(&p->lock);
    p->run = 0.f;
    pthread_mutex_unlock(&p->lock);
}

/* Takes what the audio thread let go and hands "next" (or a stop) to it. */
static void queue(BhPlayer *p, Clip *next, long boundary)
{
    pthread_mutex_lock(&p->lock);
    Clip *dropped = p->next; /* not started yet, never heard */
    p->next = next;
    p->stop = !next;
    p->at = p->now.clip && boundary > p->now.pos ? boundary : p->now.pos; /* late: now */
    pthread_mutex_unlock(&p->lock);
    clip_free(dropped);
}

static long end_of(const Clip *c)
{
    if (c->loop) return c->frames;
    /* A one-shot hands over while it still has something to fade, on the last
     * bar line that leaves enough: the next phrase starts on the beat. */
    long end = c->frames - (c->frames / 2 < FADE ? c->frames / 2 : FADE);
    long line = end / c->bar * c->bar;
    return line >= c->frames / 2 ? line : end;
}

void bhp_piece(BhPlayer *p, int track)
{
    if (track >= bhs_track_count() || (track < 0 && p->piece < 0)) return;
    Clip *next = track >= 0 ? piece_load(p, track) : NULL;
    if (track >= 0 && !next) return;
    if (track < 0) next = clip_load(p, p->score.section);
    pthread_mutex_lock(&p->lock);
    p->piece = track;
    pthread_mutex_unlock(&p->lock);
    p->decided = -1;
    queue(p, next, 0);
}

int bhp_playing_piece(BhPlayer *p) { return p->piece; }

void bhp_poll(BhPlayer *p)
{
    pthread_mutex_lock(&p->lock);
    Clip *spent[VOICES + 2];
    memcpy(spent, p->spent, sizeof spent);
    memset(p->spent, 0, sizeof p->spent);
    const Clip *now = p->now.clip; /* freed only by this thread */
    bool waiting = p->next != NULL || p->stop;
    long pos = p->now.pos, played = p->played;
    int wraps = p->wraps;
    pthread_mutex_unlock(&p->lock);
    for (int i = 0; i < VOICES + 2; i++) clip_free(spent[i]);

    if (p->piece >= 0) {
        if (!waiting && now && now->section < 0 && pos >= now->frames - FADE) bhp_piece(p, -1);
        return;
    }
    bool turn = p->score.moved;
    if (turn) {
        /* A new scene does not wait for a bar line, only for the viewer to stay. */
        if (p->settle > 0 && --p->settle > 0) return;
    } else if (waiting) {
        return;
    }

    long boundary = -1;
    bool ended = false;
    if (turn) {
        boundary = pos;
    } else if (now) {
        long end = end_of(now);
        if (now->loop || pos < end) {
            boundary = (pos / now->bar + 1) * now->bar;
            /* A section may be a few frames off a whole number of bars, and a
             * one-shot ends early: the last bar line is the end. */
            if (boundary > end - now->bar / 2) boundary = end;
            ended = boundary == end;
            if (boundary - pos > LOOK) return;
            if (boundary == p->decided && wraps == p->decided_wraps) return;
        } else if (p->decided != end) {
            boundary = end; /* we looked late */
            ended = true;
        }
    }
    p->decided = boundary;
    p->decided_wraps = wraps;

    long delta = played - p->counted;
    p->counted = played;
    int answer = bhs_boundary(&p->score, delta, ended);
    if (answer == BHS_KEEP) return;
    if (answer >= 0 && now && now->section == answer && now->loop) {
        /* It is what sounds: only what was about to follow it has to go. */
        pthread_mutex_lock(&p->lock);
        Clip *dropped = p->next;
        p->next = NULL;
        p->stop = false;
        pthread_mutex_unlock(&p->lock);
        clip_free(dropped);
        return;
    }
    Clip *next = answer >= 0 ? clip_load(p, answer) : NULL;
    if (answer >= 0 && !next) return;
    if (!next && !now) return;
    if (turn) p->decided = -1;
    queue(p, next, boundary);
}

static void retire(BhPlayer *p, Clip *c)
{
    for (int i = 0; c && i < VOICES + 2; i++)
        if (!p->spent[i]) {
            p->spent[i] = c;
            return;
        }
}

static int free_slot(const BhPlayer *p)
{
    for (int i = 0; i < VOICES; i++)
        if (!p->out[i].clip) return i;
    return -1;
}

/* Starts the ramps of a change: whatever sounds leaves from the level it has
 * reached, all of them on one clock with the new one, so the powers still add
 * up when changes overlap. */
static void let_go(BhPlayer *p)
{
    int busy = 0;
    for (int i = 0; i < VOICES; i++) busy += p->out[i].clip != NULL;
    /* Changes piling up: shorter fades, so that the places free in time. */
    long len = busy < VOICES / 2 ? FADE : RUN_FADE;
    int slot = free_slot(p);
    if (p->now.clip && slot >= 0) {
        const Clip *c = p->now.clip;
        /* A short one-shot has less left than a whole fade. */
        long left = c->music_n - p->now.pos;
        if (!c->loop && left < len) len = left > RUN_FADE / 2 ? left : RUN_FADE / 2;
        p->out[slot] = p->now;
        p->now = (Voice){0};
    }
    for (int i = 0; i < VOICES; i++) {
        p->out[i].from = p->out[i].gain;
        p->out[i].t = 0;
        p->out[i].len = len;
    }
    p->len = len;
}

static void change(BhPlayer *p)
{
    /* Nobody hears a fade while paused: swap at once. */
    if (p->run <= 0.f) {
        retire(p, p->now.clip);
        p->now = (Voice){0};
        for (int i = 0; i < VOICES; i++) {
            retire(p, p->out[i].clip);
            p->out[i] = (Voice){0};
        }
    }
    /* Never cut one off to make room: the change waits for a place. */
    if (p->now.clip && free_slot(p) < 0) return;
    let_go(p);
    if (p->next) p->now = (Voice){.clip = p->next, .len = p->len};
    p->next = NULL;
    p->stop = false;
    p->wraps = 0;
}

static void add(float *out, const int16_t *pcm, long n, long at, float gain)
{
    if (!pcm || at >= n || gain <= 0.f) return;
    out[0] += pcm[2 * at] * (gain / 32768.f);
    out[1] += pcm[2 * at + 1] * (gain / 32768.f);
}

/* Adds one frame of the voice and moves it on. */
static void sound(BhPlayer *p, Voice *v, float *out, float master, bool rising)
{
    const Clip *c = v->clip;
    if (rising) {
        v->gain = v->t < v->len ? sinf(1.5707963f * (float)v->t / (float)v->len) : 1.f;
        if (v->t < v->len) v->t++;
    } else {
        v->gain = v->from * cosf(1.5707963f * (float)v->t / (float)v->len);
        v->t++;
    }
    float g = master * v->gain;
    /* A piece asked for from the Soundtrack page is always its whole mix. */
    float amb = c->section < 0 ? 0.f : p->ambience;
    float tonal = g * (1.f - amb);
    add(out, c->music, c->music_n, v->pos, tonal);
    add(out, c->radio, c->radio_n, v->pos, tonal * p->gain_radio * c->radio_gain);
    add(out, c->data, c->data_n, v->pos, tonal * p->gain_data * c->data_gain);
    add(out, c->ambience, c->ambience_n, v->pos, g * amb);
    /* The chirp is its own attack: it does not fade in. It is a sound of the
     * sky, so it sounds in both mixes (Auto always had it) and is not scaled
     * by the ambience factor. */
    add(out, c->chirp, c->chirp_n, v->chirp_pos++, master * p->gain_data * (rising ? 1.f : v->gain));
    v->pos++;
}

void bhp_render(BhPlayer *p, float *out, int frames)
{
    memset(out, 0, (size_t)frames * 2 * sizeof *out);
    /* Held elsewhere only to swap pointers; giving up instead would leave a
     * whole buffer of silence. */
    pthread_mutex_lock(&p->lock);
    const float step = 1.f / (BHS_RATE / 20); /* a full turn of a knob: 50 ms */
    for (int i = 0; i < frames; i++, out += 2) {
        /* Starting from silence, nothing of the other mix is faded out first. */
        if (p->run <= 0.f) p->ambience = p->score.choice == BHS_AMBIENCE ? 1.f : 0.f;
        if (audible(p))
            p->run = p->run + 1.f / RUN_FADE < 1.f ? p->run + 1.f / RUN_FADE : 1.f;
        else
            p->run = p->run - 1.f / RUN_FADE > 0.f ? p->run - 1.f / RUN_FADE : 0.f;
        if ((p->next || p->stop) && (!p->now.clip || p->now.pos >= p->at)) change(p);
        if (p->run <= 0.f) continue; /* paused: everything waits */
#define TOWARD(g, w) ((g) += (w) - (g) > step ? step : (w) - (g) < -step ? -step : (w) - (g))
        TOWARD(p->gain_music, p->want_music);
        TOWARD(p->gain_radio, p->want_radio);
        TOWARD(p->gain_data, p->want_data);
        float amb = p->score.choice == BHS_AMBIENCE ? 1.f : 0.f;
        p->ambience += amb - p->ambience > 1.f / RUN_FADE     ? 1.f / RUN_FADE
                       : amb - p->ambience < -1.f / RUN_FADE ? -1.f / RUN_FADE
                                                             : amb - p->ambience;
        float master = p->gain_music * sinf(1.5707963f * p->run);
        if (p->now.clip) {
            const Clip *c = p->now.clip;
            sound(p, &p->now, out, master, true);
            p->played++;
            /* A change due at the loop's end comes before the wrap. */
            if (c->loop && p->now.pos >= c->frames && !((p->next || p->stop) && p->at >= c->frames && free_slot(p) >= 0)) {
                p->now.pos = 0;
                p->wraps++;
            }
        }
        for (int v = 0; v < VOICES; v++) {
            Voice *o = &p->out[v];
            if (!o->clip) continue;
            if (o->clip->loop && o->pos >= o->clip->frames) o->pos = 0;
            sound(p, o, out, master, false);
            if (o->t >= o->len || o->gain < .001f || (!o->clip->loop && o->pos >= o->clip->music_n)) {
                retire(p, o->clip);
                *o = (Voice){0};
            }
        }
        for (int k = 0; k < 2; k++) out[k] = out[k] > 1.f ? 1.f : out[k] < -1.f ? -1.f : out[k];
    }
    pthread_mutex_unlock(&p->lock);
}

int bhp_section(BhPlayer *p)
{
    pthread_mutex_lock(&p->lock);
    const Clip *c = p->now.clip;
    int s = c && (c->loop || p->now.pos < c->frames) ? c->section : -1;
    pthread_mutex_unlock(&p->lock);
    return s;
}
