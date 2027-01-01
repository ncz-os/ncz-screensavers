/* SPDX-License-Identifier: Apache-2.0 */
/* cc -std=c11 -Isrc tests/bh_score_player_test.c src/bh_score_player.c src/bh_score.c -lpthread -lm -o t && ./t
 * A fake loader: each music file is one constant level per section, so any jump
 * in the output is the player's own doing. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bh_score_player.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("line %d: %s (step %g floor %g)\n", __LINE__, #c, (double)step, (double)floor_level); failed++; } } while (0)
static float previous, step, floor_level;
static int radio_level; /* the layers are silent unless a check asks */

static int level(const char *name)
{
    for (int i = 0; i < bhs_section_count(); i++) {
        char full[96];
        snprintf(full, sizeof full, "%s--%s.caf", bhs_track(bhs_section(i)->track)->id, bhs_section(i)->name);
        if (!strcmp(full, name)) return i;
    }
    return -1;
}

static int16_t *load(void *context, const char *name, long start, long frames, long *got)
{
    (void)context; (void)start;
    int i = level(name);
    for (int t = 0; t < bhs_track_count(); t++)
        if (!strcmp(name, bhs_track(t)->mix)) i = 40 + t, frames = 20 * BHS_RATE;
    if (i >= 40 && i < 40 + bhs_track_count() && strstr(name, ".mp3")) {
        int16_t *mix = malloc((size_t)frames * 4);
        for (long k = 0; k < 2 * frames; k++) mix[k] = 3000;
        *got = frames;
        return mix;
    }
    long n = i >= 0 ? bhs_section(i)->frames + (bhs_section(i)->loop ? 0 : BHS_RATE / 2) : frames;
    if (n < 0) return NULL;
    int16_t *pcm = malloc((size_t)n * 4);
    for (long k = 0; k < 2 * n; k++)
        pcm[k] = i >= 0 ? (int16_t)(100 * (i + 1)) : strstr(name, "--ambience-layer.caf") ? (int16_t)radio_level : 0;
    *got = n;
    return pcm;
}

static long frame;

/* Runs for seconds, scene repeated as the app does; notes the largest jump
 * from one sample to the next and the quietest sample. */
static void run(BhPlayer *p, double seconds, const char *scene)
{
    static float out[2 * 441];
    for (long end = frame + (long)(seconds * BHS_RATE); frame < end; frame += 441) {
        if (frame % 4410 == 0) {
            if (scene) bhp_scene(p, scene);
            bhp_poll(p);
        }
        bhp_render(p, out, 441);
        for (int i = 0; i < 441; i++) {
            float d = out[2 * i] - previous;
            previous = out[2 * i];
            if (d > step) step = d;
            if (-d > step) step = -d;
            if (previous < floor_level) floor_level = previous;
        }
    }
}

static const char *name(int s) { return s < 0 ? "-" : bhs_section(s)->name; }
static const char *track(BhPlayer *p)
{
    int s = bhp_section(p);
    return s < 0 ? "-" : bhs_track(bhs_section(s)->track)->id;
}

/* No jump anywhere: the steepest ramp (a knob, 50 ms) on the loudest fake. */
#define SMOOTH 2e-4f

int main(void)
{
    BhPlayer *p = bhp_new(load, NULL);
    bhp_settings(p, true, 1.f, true, true);
    /* A mix asked for and stopped before the score has chosen anything. */
    bhp_piece(p, 1);
    bhp_piece(p, -1);
    CHECK(bhp_playing_piece(p) == -1 && bhp_section(p) < 0);
    run(p, 1.5, "quasar");
    CHECK(!strcmp(name(bhp_section(p)), "first-light"));
    /* The start is a fade in, and a one-shot hands over on the last bar line
     * that leaves it 3 s. */
    floor_level = 1.f;
    double frames = bhs_section(bhp_section(p))->frames / (double)BHS_RATE;
    double bar = bhs_section(bhp_section(p))->bar / (double)BHS_RATE;
    double hand = bar * (int)((frames - 3.0) / bar);
    run(p, hand - 1.5 - 0.2, "quasar");
    CHECK(!strcmp(name(bhp_section(p)), "first-light"));
    run(p, 0.4, "quasar");
    CHECK(!strcmp(name(bhp_section(p)), "turning"));
    run(p, 5.0, "quasar");
    CHECK(step < SMOOTH && floor_level > 0.f);

    /* Another scene: its piece starts within 1.5 s, and nothing drops out. */
    run(p, 0.3, "pulsar");
    CHECK(!strcmp(track(p), "a1-ton618"));
    run(p, 1.2, "pulsar");
    CHECK(!strcmp(track(p), "x2-crab"));
    /* Ordinary playback has a title even outside a full-piece preview. */
    const BhsSection *current = bhs_section(bhp_section(p));
    CHECK(bhp_playing_piece(p) == -1 && current && bhs_track(current->track)->title[0]);
    run(p, 6.0, "pulsar");
    CHECK(step < SMOOTH && floor_level > 0.f);

    /* Flipping through scenes: the one the viewer stops on wins. */
    static const char *const flips[] = {"merger", "binary", "tidal-disruption", "quasar", "xray-binary", "single"};
    for (int k = 0; k < 30; k++) run(p, 0.1 + 0.3 * (k % 3), flips[k % 6]);
    run(p, 1.5, "tidal-disruption");
    CHECK(!strcmp(track(p), "s1-asassn"));
    run(p, 8.0, "tidal-disruption");
    CHECK(step < SMOOTH && floor_level > 0.f);

    /* An approved mix comes and goes by crossfade; a new scene ends it. */
    bhp_piece(p, 2);
    run(p, 6.0, "tidal-disruption");
    CHECK(bhp_playing_piece(p) == 2 && bhp_section(p) < 0);
    bhp_piece(p, 5);
    run(p, 1.0, "tidal-disruption");
    bhp_piece(p, -1);
    run(p, 6.0, "tidal-disruption");
    CHECK(bhp_playing_piece(p) == -1 && !strcmp(track(p), "s1-asassn"));
    bhp_piece(p, 1);
    run(p, 2.0, "tidal-disruption");
    run(p, 6.0, "merger");
    CHECK(bhp_playing_piece(p) == -1 && !strcmp(track(p), "d1-s2"));
    bhp_piece(p, 1); /* and it ends by itself */
    run(p, 22.0, "merger");
    CHECK(bhp_playing_piece(p) == -1 && !strcmp(track(p), "d1-s2"));
    CHECK(step < SMOOTH && floor_level > 0.f);

    /* Pause and Music off ramp out, then the output may close. */
    CHECK(!bhp_quiet(p));
    bhp_run(p, false);
    run(p, 0.5, "merger");
    CHECK(previous > 0.f && !bhp_quiet(p));
    run(p, 1.0, "merger");
    CHECK(previous == 0.f && bhp_quiet(p));
    bhp_run(p, true);
    run(p, 2.0, "merger");
    bhp_settings(p, false, 1.f, true, true);
    run(p, 1.5, "merger");
    CHECK(previous == 0.f && bhp_quiet(p));
    bhp_piece(p, 0); /* asked for: it sounds with Music off */
    run(p, 5.0, "merger");
    CHECK(previous > 0.f);
    CHECK(step < SMOOTH);
    bhp_free(p);

    /* A chosen piece crossfades in at once and stays through other scenes. */
    p = bhp_new(load, NULL);
    bhp_settings(p, true, 1.f, true, true);
    frame = 0;
    previous = 0.f;
    step = 0.f;
    run(p, 6.0, "merger");
    floor_level = 1.f;
    bhp_choose(p, 0); /* the Crab */
    run(p, 0.6, "merger");
    CHECK(!strcmp(track(p), "a1-ton618") || !strcmp(track(p), bhs_track(0)->id));
    static const char *const other[] = {"pulsar", "quasar", "single", "merger"};
    for (int k = 0; k < 4; k++) {
        run(p, 9.0, other[k]);
        CHECK(!strcmp(track(p), bhs_track(0)->id));
    }
    CHECK(step < SMOOTH && floor_level > 0.f);
    bhp_piece(p, 3); /* a Soundtrack mix, not ended by a new scene now */
    run(p, 4.0, "binary");
    CHECK(bhp_playing_piece(p) == 3);
    bhp_piece(p, -1);
    bhp_choose(p, -1);
    run(p, 6.0, "binary");
    CHECK(!strcmp(track(p), "t1-andromeda"));
    CHECK(step < SMOOTH && floor_level > 0.f);
    bhp_free(p);

    /* Ambience only: the music fades out, the layer stays and follows the
     * scene, and an approved mix asked for is still heard whole. */
    radio_level = 1000;
    p = bhp_new(load, NULL);
    bhp_settings(p, true, 1.f, false, false); /* the layer switches are off */
    frame = 0;
    previous = 0.f;
    step = 0.f;
    run(p, 6.0, "binary");
    bhp_choose(p, BHS_AMBIENCE);
    run(p, 3.0, "binary");
    float layer = 1000.f / 32768.f;
    CHECK(previous > layer * .99f && previous < layer * 1.01f);
    run(p, 6.0, "quasar");
    CHECK(!strcmp(track(p), "a1-ton618"));
    bhp_piece(p, 2);
    run(p, 6.0, "quasar");
    CHECK(previous > 3000.f / 32768.f * .99f && previous < 3000.f / 32768.f * 1.01f);
    bhp_piece(p, -1);
    bhp_choose(p, BHS_FOLLOW);
    run(p, 6.0, "quasar");
    float back = 100.f * (bhp_section(p) + 1) / 32768.f; /* the music, without the layers */
    CHECK(previous > back * .99f && previous < back * 1.01f);
    CHECK(step < 2.f * SMOOTH);
    bhp_free(p);
    radio_level = 0;

    /* Starting in "Ambience only", not one sample of the music is heard. */
    p = bhp_new(load, NULL);
    bhp_choose(p, BHS_AMBIENCE);
    bhp_settings(p, true, 1.f, true, true);
    frame = 0;
    previous = 0.f;
    radio_level = 0; /* the loader's ambience bed, silent: anything heard is another layer */
    float peak = 0.f;
    for (int k = 0; k < 400; k++) {
        static float out[2 * 441];
        if (k % 10 == 0) bhp_scene(p, "quasar"), bhp_poll(p);
        bhp_render(p, out, 441);
        for (int i = 0; i < 2 * 441; i++) peak = fabsf(out[i]) > peak ? fabsf(out[i]) : peak;
    }
    CHECK(peak == 0.f);
    bhp_free(p);

    /* Left alone, a scene moves on at the end of the first pass. */
    static const char *const scenes[] = {"merger", "magnetar", "binary"};
    for (int k = 0; k < 3; k++) {
        p = bhp_new(load, NULL);
        bhp_settings(p, true, 1.f, true, true);
        frame = 0;
        previous = 0.f;
        run(p, 1.0, scenes[k]);
        int first = bhp_section(p);
        double pass = bhs_section(first)->frames / (double)BHS_RATE;
        run(p, pass - 1.0 - 0.2, scenes[k]);
        CHECK(bhp_section(p) == first);
        run(p, 0.4, scenes[k]);
        CHECK(bhp_section(p) != first);
        bhp_free(p);
    }
    printf("%s\n", failed ? "FAILED" : "ok");
    return failed != 0;
}
