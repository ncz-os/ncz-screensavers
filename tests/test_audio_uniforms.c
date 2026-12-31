/* SPDX-License-Identifier: Apache-2.0 */
#define _POSIX_C_SOURCE 200809L
/* The audio upload's per-program locations (src/ncz_audio_uniforms.c), which
 * come from the shared uniform-location cache (ncz_uniform(), src/ncz_render.c;
 * its own unit test is tests/test_uniform_cache.c).
 *
 * A saver looks up u_ncz_audio / u_ncz_beat / u_ncz_audio_on / u_ncz_wave /
 * u_ncz_audio_phase once per program and reuses the locations. The table is
 * small and bounded, so it
 * must behave once it is full: a lookup for a program that does not fit may
 * evict, but it must never hand back locations that belong to a different
 * program, and it must never grow without bound.
 *
 * The recording GL stubs (tests/audio_gl_rec.c) encode the program in every
 * location, so every upload can be attributed:
 *   - fewer distinct programs than the table: no eviction, uploads go to the
 *     right program's locations;
 *   - more distinct programs than the table: still bounded memory, no crash,
 *     and the most recent programs keep working;
 *   - a program re-used after it was evicted is re-queried (cache hit on the
 *     same program must not re-query, a miss may).
 * The layer is off for the whole test: the values themselves are neutral and
 * irrelevant here, only the targets are checked.
 */
#include <stdio.h>
#include <stdlib.h>

#include "ncz_audio_bus.h"
#include "ncz_audio_layer.h"
#include "ncz_audio_uniforms.h"

void rec_gl_clear(void);
int  rec_gl_count(void);
int  rec_gl_kind_at(int i, char *kind, GLint *loc);
int  rec_gl_count_at(int i);
double rec_gl_val_at(int i, int k);

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* Location layout of the recording stubs: prog * 16 + slot (audio=1, beat=2,
 * on=3, wave=4); a real program never has id 0 in GL. */
#define LOC(prog, slot) ((GLint)((prog) * 16u + (unsigned)(slot)))

/* Every recorded upload must target `prog`. */
static int uploads_target(GLuint prog) {
    if (rec_gl_count() <= 0) return 0;
    for (int i = 0; i < rec_gl_count(); i++) {
        char kind;
        GLint loc;
        if (!rec_gl_kind_at(i, &kind, &loc)) return 0;
        if ((loc & ~0xF) != (GLint)(prog * 16u)) return 0;
    }
    return 1;
}

static int seen_upload_for(GLuint prog) {
    for (int i = 0; i < rec_gl_count(); i++) {
        char kind;
        GLint loc;
        if (!rec_gl_kind_at(i, &kind, &loc)) continue;
        if ((loc & ~0xF) == (GLint)(prog * 16u)) return 1;
    }
    return 0;
}

static void test_small_and_repeat(void) {
    ncz_audio_uniforms_cache_reset();

    rec_gl_clear();
    ncz_audio_uniforms_upload(7);
    CHECK(rec_gl_count() > 0);
    CHECK(uploads_target(7));
    int first = rec_gl_count();

    /* Same program again: a hit, same target, same number of calls. */
    rec_gl_clear();
    ncz_audio_uniforms_upload(7);
    CHECK(rec_gl_count() == first);
    CHECK(uploads_target(7));

    /* A second program must not reuse the first one's locations. */
    rec_gl_clear();
    ncz_audio_uniforms_upload(9);
    CHECK(rec_gl_count() == first);
    CHECK(uploads_target(9));

    /* And the first program is still correct afterwards (no clobbering). */
    rec_gl_clear();
    ncz_audio_uniforms_upload(7);
    CHECK(uploads_target(7));

    /* Program 0 is not a program: no GL work at all. */
    rec_gl_clear();
    ncz_audio_uniforms_upload(0);
    CHECK(rec_gl_count() == 0);
}

/* Push far past the table size and check that the newest programs work and
 * that an old program is still answered correctly if it comes back. */
static void test_overflow(void) {
    ncz_audio_uniforms_cache_reset();

    /* A saver can use a dozen programs; 4x the cache size is well past any
     * real use and is where the old "reuse slot 0 without relabelling" bug
     * showed up. */
    const GLuint nprog = 4u * 64u;
    for (GLuint p = 1; p <= nprog; p++) {
        rec_gl_clear();
        ncz_audio_uniforms_upload(p);
        CHECK(seen_upload_for(p));
        if (!uploads_target(p)) {
            fprintf(stderr, "FAIL: upload for program %u used another program's "
                            "locations (entry %u of %u)\n", p, p, nprog);
            fails++;
            return;
        }
    }

    /* The most recently used program is a hit and still correct. */
    rec_gl_clear();
    ncz_audio_uniforms_upload(nprog);
    CHECK(uploads_target(nprog));

    /* A program that was evicted comes back correctly (a miss re-queries). */
    rec_gl_clear();
    ncz_audio_uniforms_upload(1);
    CHECK(uploads_target(1));
}

/* Long-run interleaving of a small hot set and a stream of one-shot programs:
 * the hot set must keep uploading to its own locations throughout. */
static void test_hot_set(void) {
    ncz_audio_uniforms_cache_reset();
    const GLuint hot[3] = {11, 12, 13};

    for (GLuint p = 100; p < 1000; p++) {
        rec_gl_clear();
        ncz_audio_uniforms_upload(p);
        if (!uploads_target(p)) {
            fprintf(stderr, "FAIL: one-shot program %u used another program's locations\n", p);
            fails++;
            return;
        }
        for (int h = 0; h < 3; h++) {
            rec_gl_clear();
            ncz_audio_uniforms_upload(hot[h]);
            if (!uploads_target(hot[h])) {
                fprintf(stderr, "FAIL: hot program %u misrouted at one-shot %u\n", hot[h], p);
                fails++;
                return;
            }
        }
    }
}

/* The waveform upload passes the buffer length (NCZ_AUDIO_WAVE_LEN, 64), not
 * four values: the recorder must keep its own bound and the upload must still
 * target the right program and the right array length. */
static void test_wave_upload(void) {
    ncz_audio_uniforms_cache_reset();

    /* A reacting layer is what makes the wave upload happen at all. */
    setenv("NCZ_AUDIO_REACTIVE", "system", 1);
    ncz_audio_layer_configure_optin(NULL, 1);  /* an opted-in saver: this test needs a live bus */
    for (int i = 0; i < 30; i++) ncz_audio_layer_tick();

    NczAudioUniforms u;
    ncz_audio_uniforms_snapshot(&u);
    CHECK(u.on == 1);
    CHECK(u.wave_len == NCZ_AUDIO_WAVE_LEN);

    rec_gl_clear();
    ncz_audio_uniforms_upload(21);
    CHECK(rec_gl_count() > 0);
    CHECK(uploads_target(21));

    /* At least one recorded call is the wave array, with its full length. */
    int saw_wave = 0;
    for (int i = 0; i < rec_gl_count(); i++) {
        char kind;
        GLint loc;
        if (!rec_gl_kind_at(i, &kind, &loc)) continue;
        if (kind == 'v' && loc == LOC(21, 4) &&
            rec_gl_count_at(i) == NCZ_AUDIO_WAVE_LEN) {
            /* The first samples must be the layer's own trace, not zeros:
             * read the snapshot again and compare the payload head. */
            NczAudioUniforms now;
            ncz_audio_uniforms_snapshot(&now);
            int same = 1;
            for (int k = 0; k < 4; k++)
                if ((float)rec_gl_val_at(i, k) != now.wave[k]) same = 0;
            CHECK(same);
            saw_wave = 1;
        }
    }
    CHECK(saw_wave);

    ncz_audio_layer_shutdown();
    unsetenv("NCZ_AUDIO_REACTIVE");
}

int main(void) {
    /* The layer stays off: this test is about the cache, not the values. */
    ncz_audio_layer_shutdown();

    test_small_and_repeat();
    test_overflow();
    test_hot_set();
    test_wave_upload();

    /* An off layer uploads no reaction: every value it writes is neutral. */
    if (fails == 0) printf("audio-uniforms: all checks passed\n");
    else fprintf(stderr, "audio-uniforms: %d failure(s)\n", fails);
    return fails ? 1 : 0;
}
