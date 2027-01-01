/* SPDX-License-Identifier: Apache-2.0 */
#include "bh_score.h"
#include <string.h>
#include "bh_score_data.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
_Static_assert(COUNT(bhs_moments) == BHS_MOMENTS, "moments changed: update BhsMoment");
_Static_assert(COUNT(bhs_sections) <= 64, "BhScore.heard holds 64 sections");

/* The engine stages that are cue-map events. Only texts the engine really
 * writes (bh_merger_fields, bh_birth_fields, bhb_status, the flight shot).
 * First match wins. */
static const struct { const char *scene, *text, *event; } stages[] = {
    /* "inspiral" again: the scene has started over. */
    {"merger", "inspiral", "start"},
    {"birth-neutron", "inspiral", "start"},
    {"merger", "coalescence", "holes-meet"},
    {"merger", "ringdown", "after-event"},
    {"birth-neutron", "tidal tails", "touch"},
    {"birth-neutron", "collapse", "flash"},
    {"birth-neutron", "kilonova", "after-event"},
    {"birth-collapse", "core collapse", "collapse"},
    {"birth-collapse", "breakout", "flash"},
    {"birth-collapse", "ejecta", "after-event"},
    {"core-collapse", "core falls in", "stage-1"},
    {"core-collapse", "core bounces", "stage-2"},
    {"type-ia", "after detonation", "ignition"},
    {"grb", "gamma rays", "burst"},
    {"grb", "glow", "after-event"},
    {"grb", "kilonova", "after-event"},
    {"wormhole", "in the throat", "throat"},
    /* The piloted flight plans of the ray marcher: "<shot> approach 12s". */
    {NULL, " approach ", "camera-approaching"},
    {NULL, " departure ", "closest-pass"},
};

void bhs_init(BhScore *s)
{
    memset(s, 0, sizeof *s);
    s->scene = s->section = s->moment = s->event_entry = s->choice = -1;
}

static int scene_index(const char *name)
{
    if (name && !strcmp(name, "grb-far")) name = "grb"; /* the same burst, the same piece */
    for (int i = 0; name && i < COUNT(bhs_scenes); i++)
        if (!strcmp(bhs_scenes[i].name, name)) return i;
    return -1;
}

bool bhs_event_exposed(const char *scene, const char *event)
{
    for (int i = 0; i < COUNT(stages); i++)
        if (!strcmp(stages[i].event, event) && (!stages[i].scene || !strcmp(stages[i].scene, scene))) {
            /* A flight plan runs only around one hole. */
            if (stages[i].scene) return true;
            return !strcmp(scene, "single") || !strcmp(scene, "tidal-disruption");
        }
    return false;
}

void bhs_scene(BhScore *s, const char *scene)
{
    int next = scene_index(scene);
    if (next == s->scene) return;
    if (s->scene >= 0 && s->choice < 0) {
        s->moment = -1;
        s->wanted &= ~s->once;
        s->once = 0;
        s->stale |= s->wanted;
        s->passes = 0;
        s->moved = true;
    }
    s->scene = next;
    s->entry = 0;
    s->event_entry = -1;
    s->phase[0] = 0;
    s->approaching = false;
    if (s->choice < 0) s->restart = true;
}

/* What a piece has to offer: the walk of a scene, or all of it when chosen
 * (the short rests excepted: they are shorter than a crossfade). */
static bool offers(int i, int track, bool all)
{
    const BhsSection *x = &bhs_sections[i];
    return x->track == track && (all ? x->frames >= 5L * BHS_RATE : x->walk);
}

/* The next section of the piece after "from" in the order of the mix that has
 * not been heard; once all have, the round starts again. */
static int unheard(BhScore *s, int track, int from, bool all)
{
    if (from >= 0 && bhs_sections[from].track != track) from = -1;
    for (int round = 0; round < 2; round++) {
        for (int k = 1; k <= COUNT(bhs_sections); k++) {
            int i = (from + k) % COUNT(bhs_sections);
            if (i != from && offers(i, track, all) && !(s->heard >> i & 1)) return i;
        }
        for (int i = 0; i < COUNT(bhs_sections); i++)
            if (i != from && offers(i, track, all)) s->heard &= ~((uint64_t)1 << i);
    }
    return from;
}

/* A section the program names, unless it is a loop already heard. */
static int fresh(BhScore *s, int section)
{
    const BhsSection *x = &bhs_sections[section];
    if (!x->loop || !x->walk || !(s->heard >> section & 1)) return section;
    return unheard(s, x->track, s->section >= 0 ? s->section : section - 1, false);
}

/* Whether what plays is part of the walk of this scene and can go on. */
static bool walking(const BhScore *s)
{
    if (s->scene < 0 || s->section < 0) return false;
    int track = bhs_sections[bhs_entries[bhs_scenes[s->scene].first].section].track;
    return offers(s->section, track, false) && bhs_sections[s->section].loop;
}

void bhs_choose(BhScore *s, int track)
{
    if (track >= COUNT(bhs_tracks) || track < BHS_AMBIENCE) track = BHS_FOLLOW;
    if (track == s->choice) return;
    /* Music and ambience both follow the scene: nothing to start over. */
    bool following = track < 0 && s->choice < 0;
    s->choice = track;
    if (following) return;
    s->moment = s->event_entry = -1;
    s->wanted &= ~s->once;
    s->once = 0;
    s->stale |= s->wanted;
    s->passes = 0;
    s->restart = s->moved = true;
    for (int i = 0; track >= 0 && i < COUNT(bhs_sections); i++)
        if (bhs_sections[i].track == track) s->heard &= ~((uint64_t)1 << i);
}

bool bhs_event(BhScore *s, const char *event)
{
    if (s->scene < 0 || s->choice >= 0) return false;
    const BhsScene *sc = &bhs_scenes[s->scene];
    for (int i = 0; i < sc->count; i++)
        if (!strcmp(bhs_entries[sc->first + i].event, event)) {
            s->event_entry = i;
            return true;
        }
    return false;
}

void bhs_moment(BhScore *s, BhsMoment m, bool on)
{
    if (on) s->wanted |= 1u << m;
    else {
        s->wanted &= ~(1u << m);
        s->stale &= ~(1u << m);
    }
    s->once &= ~(1u << m);
}

void bhs_moment_once(BhScore *s, BhsMoment m)
{
    s->wanted |= 1u << m;
    s->once |= 1u << m;
    s->stale &= ~(1u << m);
}

/* A one-time request is used up by its moment playing. */
static void use_up(BhScore *s, int m)
{
    if (m >= 0 && (s->once & (1u << m))) bhs_moment(s, (BhsMoment)m, false);
}

const char *bhs_phase(BhScore *s, const char *phase)
{
    if (s->scene < 0 || !phase || !strncmp(s->phase, phase, sizeof s->phase - 1)) return NULL;
    const char *scene = bhs_scenes[s->scene].name, *event = NULL;
    for (int i = 0; i < COUNT(stages) && !event; i++)
        if ((!stages[i].scene || !strcmp(stages[i].scene, scene)) && strstr(phase, stages[i].text)) {
            /* The same stage with another number in it is not a new event. */
            if (!strstr(s->phase, stages[i].text)) event = stages[i].event;
            else break;
        }
    bool departed = s->approaching && !strstr(phase, " departure ") && !strstr(phase, " approach ");
    s->approaching = strstr(phase, " departure ") != NULL;
    if (departed) event = "after-event";
    /* The last byte is zero from bhs_init and never written, so a long text stays terminated. */
    strncpy(s->phase, phase, sizeof s->phase - 1);
    return event && bhs_event(s, event) ? event : NULL;
}

static int top_moment(const BhScore *s)
{
    for (int i = 0; i < BHS_MOMENTS; i++)
        if (s->wanted & ~s->stale & (1u << i)) return i;
    return -1;
}

static int play(BhScore *s, int section)
{
    s->section = section;
    s->passes = 0;
    if (section >= 0) s->heard |= (uint64_t)1 << section;
    return section < 0 ? BHS_SILENCE : section;
}

/* The entry's section, unless it is a one-shot lead-in to an event that cannot
 * come (the pulsar's drive): then the loop before it goes on. */
static bool dead_end(const BhsScene *sc, int i)
{
    const BhsEntry *e = &bhs_entries[sc->first + i];
    if (e->after != -1 || bhs_sections[e->section].loop || i + 1 >= sc->count) return false;
    const BhsEntry *next = &bhs_entries[sc->first + i + 1];
    return strcmp(next->event, "then") && !bhs_event_exposed(sc->name, next->event);
}

static int enter_entry(BhScore *s, int i)
{
    const BhsEntry *e = &bhs_entries[bhs_scenes[s->scene].first + i];
    s->entry = i;
    /* A story cue plays with its picture; where the program only goes on, it
     * goes to something not just heard. */
    bool goes_on = !strcmp(e->event, "start") || !strcmp(e->event, "then") || !strcmp(e->event, "after-event");
    return play(s, goes_on ? fresh(s, e->section) : e->section);
}

int bhs_boundary(BhScore *s, long played, bool pass_ended)
{
    s->moved = false;
    if (s->choice >= 0) {
        bool here = s->section >= 0 && bhs_sections[s->section].track == s->choice;
        if (here && (s->restart || !pass_ended)) {
            s->restart = false;
            return BHS_KEEP;
        }
        s->restart = false;
        int next = unheard(s, s->choice, s->section, true);
        return next == s->section ? BHS_KEEP : play(s, next);
    }
    /* A one-shot that runs on the way out of a moment finishes. */
    bool parting = s->section >= 0 && !bhs_sections[s->section].loop && !pass_ended && s->moment < 0 &&
                   s->restart && s->passes < 0;
    use_up(s, s->moment); /* asked for again while it plays */
    int want = top_moment(s);
    if (parting && want < 0) return BHS_KEEP;

    if (s->moment >= 0) {
        const BhsMomentInfo *m = &bhs_moments[s->moment];
        s->held += played;
        bool over = s->held >= (long)m->min_seconds * BHS_RATE;
        if (want >= 0 && want < s->moment) s->moment = -1; /* a higher one takes over */
        else if (!over || want == s->moment) {
            if (!pass_ended) return BHS_KEEP;
            s->passes++;
            if (s->section == m->enter && m->hold != m->enter) return play(s, m->hold);
            if (m->rotate_count) {
                int at = 0;
                while (at < m->rotate_count && m->rotate[at] != s->section) at++;
                return play(s, m->rotate[(at + 1) % m->rotate_count]);
            }
            /* A one-shot never repeats. */
            return bhs_sections[s->section].loop ? BHS_KEEP : play(s, -1);
        } else {
            int out = m->leave;
            s->moment = -1;
            s->restart = true;
            if (out >= 0) {
                play(s, out);
                s->passes = -1;
                return out;
            }
        }
    }
    if (want >= 0) {
        s->moment = want;
        s->held = 0;
        s->restart = true; /* the scene program starts again afterwards */
        use_up(s, want);
        return play(s, bhs_moments[want].enter);
    }
    if (s->scene < 0) return s->section < 0 ? BHS_KEEP : play(s, -1);
    const BhsScene *sc = &bhs_scenes[s->scene];
    if (s->event_entry >= 0) {
        int i = s->event_entry;
        s->event_entry = -1;
        s->restart = false;
        const BhsEntry *to = &bhs_entries[sc->first + i];
        if ((to->section == s->section && bhs_sections[s->section].loop) ||
            (!strcmp(to->event, "start") && walking(s))) {
            s->entry = i;
            return BHS_KEEP;
        }
        return enter_entry(s, i);
    }
    if (s->restart) {
        s->restart = false;
        /* Another scene of the same piece: the walk goes on. */
        if (s->section == bhs_entries[sc->first].section || walking(s)) {
            s->entry = 0;
            return BHS_KEEP;
        }
        return enter_entry(s, 0);
    }
    if (!pass_ended || s->section < 0) return BHS_KEEP;
    s->passes++;
    const BhsEntry *e = &bhs_entries[sc->first + s->entry];
    const BhsSection *now = &bhs_sections[s->section];
    bool then = s->entry + 1 < sc->count && !strcmp(bhs_entries[sc->first + s->entry + 1].event, "then");
    if (then && s->section == e->section && !dead_end(sc, s->entry + 1)) return enter_entry(s, s->entry + 1);
    if (!now->loop && s->section == e->section) {
        if (e->after >= 0) return play(s, fresh(s, e->after));
        if (e->after == -1 && !then) return play(s, -1); /* a written wait */
    }
    int track = bhs_sections[bhs_entries[sc->first].section].track;
    int next = unheard(s, track, s->section, false);
    if (next != s->section) return play(s, next);
    return now->loop ? BHS_KEEP : play(s, -1);
}

int bhs_section_count(void) { return COUNT(bhs_sections); }
const BhsSection *bhs_section(int i) { return i >= 0 && i < COUNT(bhs_sections) ? &bhs_sections[i] : NULL; }
int bhs_track_count(void) { return COUNT(bhs_tracks); }
const BhsTrack *bhs_track(int i) { return i >= 0 && i < COUNT(bhs_tracks) ? &bhs_tracks[i] : NULL; }
const char *bhs_credit(void) { return BHS_CREDIT; }
