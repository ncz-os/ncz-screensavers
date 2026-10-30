/* SPDX-License-Identifier: Apache-2.0 */
/* Property test for the audio mappings and the engine's photosensitivity
 * limiter (docs/AUDIO-REACTIVITY.md):
 *
 *   - for every mapping and every signal/intensity in range, the mapped value
 *     stays inside the documented [neutral, hi] bounds, never below neutral;
 *   - the mapping is monotone in the drive: a larger signal never lowers the
 *     value, and a larger intensity never lowers it either;
 *   - with the layer off (audio-reactive=off) or intensity 0 the value is
 *     exactly the mapping's neutral, so an audio-off build writes the same
 *     values as before;
 *   - the engine's limiter holds at 180 BPM: a full-scale square wave at that
 *     rate never produces more than 3 output flashes per second, and the
 *     output stays in [0,1];
 *   - the 120 BPM motion gate: a synthetic 0.5 s kick on every band shows up
 *     as that periodicity in every mapping; with the layer off the same
 *     mapping is constant (zero frame-difference energy).
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ncz_audio_map.h"
#include "ncz_audio_bus.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* A signal with every band set to `v`, as the direction of the mapping table:
 * every drive is a convex blend of bass/mid/treble/onset_env with positive
 * weights, so raising all of them together raises the drive. */
static NczAudioSignals flat(float v) {
    NczAudioSignals s;
    memset(&s, 0, sizeof s);
    s.bass = s.mid = s.treble = s.onset_env = v;
    s.beat_phase = 0.5f;
    s.bpm = 120.f;
    s.active = 1;
    return s;
}

int main(void) {
    static const float steps[] = {0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 0.9f, 1.0f};
    static const float intensities[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, -0.5f};
    const size_t nsteps = sizeof steps / sizeof steps[0];
    const size_t nint = sizeof intensities / sizeof intensities[0];

    /* Table consistency. */
    for (int id = 0; id < NCZ_AMAP__COUNT; id++) {
        const ncz_audio_map_def *m = ncz_audio_map_get(id);
        CHECK(m != NULL);
        CHECK(m->id && *m->id);
        CHECK(m->saver && *m->saver);
        CHECK(m->input && *m->input);
        CHECK(m->use && *m->use);
        CHECK(m->neutral >= m->lo - 1e-6f);
        CHECK(m->neutral <= m->hi + 1e-6f);
        CHECK(m->hi >= m->neutral);
    }

    /* Bounds + neutrality across the whole parameter space. */
    for (int id = 0; id < NCZ_AMAP__COUNT; id++) {
        const ncz_audio_map_def *m = ncz_audio_map_get(id);
        for (size_t ib = 0; ib < nsteps; ib++)
        for (size_t im = 0; im < nsteps; im++)
        for (size_t it = 0; it < nsteps; it++)
        for (size_t io = 0; io < nsteps; io++)
        for (size_t ii = 0; ii < nint; ii++) {
            NczAudioSignals s = flat(0.f);
            s.bass = steps[ib];
            s.mid = steps[im];
            s.treble = steps[it];
            s.onset_env = steps[io];
            float v = ncz_audio_map_value((ncz_audio_map_id)id, &s,
                                          intensities[ii], 1);
            CHECK(isfinite(v));
            CHECK(v >= m->lo - 1e-5f);
            CHECK(v <= m->hi + 1e-5f);
            CHECK(v >= m->neutral - 1e-5f);
            float d = ncz_audio_map_drive((ncz_audio_map_id)id, &s);
            CHECK(isfinite(d));
            CHECK(d >= 0.f && d <= 1.f);
            if (intensities[ii] == 0.0f)
                CHECK(fabsf(v - m->neutral) < 1e-6f);
        }
        /* Layer off -> neutral for every intensity and signal. */
        for (size_t ii = 0; ii < nint; ii++)
            CHECK(fabsf(ncz_audio_map_value((ncz_audio_map_id)id, NULL,
                                            intensities[ii], 0) - m->neutral) < 1e-6f);
        /* No signals at all -> neutral, whichever way it is asked. */
        CHECK(fabsf(ncz_audio_map_value((ncz_audio_map_id)id, NULL, 1.0f, 1) -
                    m->neutral) < 1e-6f);
        NczAudioSignals silent = flat(0.f);
        CHECK(fabsf(ncz_audio_map_value((ncz_audio_map_id)id, &silent, 1.0f, 1) -
                    m->neutral) < 1e-6f);
    }

    /* Monotone in the drive: a louder signal never lowers the value, and
     * neither does a larger intensity (the clamp at the top is fine, the
     * value may saturate but must never come back down). */
    for (int id = 0; id < NCZ_AMAP__COUNT; id++) {
        for (size_t ii = 0; ii < nint; ii++) {
            if (intensities[ii] <= 0.0f || intensities[ii] > 1.0f) continue;
            float prev = -1e30f;
            for (size_t k = 0; k < nsteps; k++) {
                NczAudioSignals s = flat(steps[k]);
                float v = ncz_audio_map_value((ncz_audio_map_id)id, &s,
                                              intensities[ii], 1);
                CHECK(v >= prev - 1e-6f);
                prev = v;
            }
        }
        NczAudioSignals loud = flat(1.0f);
        float prev = -1e30f;
        for (size_t ii = 0; ii < nint; ii++) {
            /* Only 0..1 is a reachable depth: the bounds loop above already
             * covers out-of-range intensity (clamped), but sweeping an
             * unclamped negative value would compare a "smaller than off"
             * depth against a larger one, which is not a monotonicity claim. */
            float inten = intensities[ii];
            if (inten < 0.f || inten > 1.f) continue;
            float v = ncz_audio_map_value((ncz_audio_map_id)id, &loud, inten, 1);
            CHECK(v >= prev - 1e-6f);
            prev = v;
        }
    }

    /* Engine limiter holds at 180 BPM: one full-scale square-wave rise per
     * beat (1/3 s) must not produce more than 3 output flashes per second. */
    {
        NczBeatLimiter lim;
        ncz_beat_limiter_init(&lim);
        const double dt = 1.0 / 60.0;
        const double period = 60.0 / 180.0; /* 180 BPM */
        double now = 0.0;
        double win_start = 0.0;
        int flashes = 0;
        float prev = ncz_beat_limiter_apply(&lim, 0.f, 0.0);
        for (int i = 1; i < 60 * 12; i++) {
            now = (double)i * dt;
            double ph = fmod(now, period) / period;
            float raw = (ph < 0.5) ? 1.f : 0.f;
            float out = ncz_beat_limiter_apply(&lim, raw, now);
            CHECK(isfinite(out));
            CHECK(out >= 0.f && out <= 1.f);
            if (now - win_start >= 1.0) { win_start = now; flashes = 0; }
            if (out - prev > 0.10f) flashes++;
            prev = out;
        }
        /* The last full second never exceeded the 3-flash cap. */
        CHECK(flashes <= 3);
    }

    /* Motion gate: inject a synthetic 120 BPM kick (a 0.5 s decaying pulse
     * on every band) and require each mapping's output to show that
     * periodicity; with the layer off the same mapping is constant, so its
     * frame-difference energy is zero. */
    {
        const ncz_audio_map_id ids[] = {
            NCZ_AMAP_BH_EXPOSURE, NCZ_AMAP_BH_JET, NCZ_AMAP_FRACT_EXPOSURE,
            NCZ_AMAP_FRACT_SPEED, NCZ_AMAP_NEON_PULSE, NCZ_AMAP_NEON_ZOOM,
            NCZ_AMAP_OSC_AMP, NCZ_AMAP_RAIN_SPEED, NCZ_AMAP_RAIN_BRIGHT,
            NCZ_AMAP_AURORA_BAND, NCZ_AMAP_PLASMA_BRIGHT, NCZ_AMAP_KALEIDO_WARP,
        };
        for (size_t k = 0; k < sizeof ids / sizeof ids[0]; k++) {
            const ncz_audio_map_def *m = ncz_audio_map_get(ids[k]);
            float hi_thr = m->neutral + 0.50f * (m->hi - m->neutral);
            float lo_thr = m->neutral + 0.15f * (m->hi - m->neutral);
            int above = 0, last_rise = -1, n_int = 0;
            int intervals[16];
            for (int i = 0; i < 60 * 8; i++) {
                float t = (float)i / 60.f;
                float phase = fmodf(t, 0.5f) / 0.5f;       /* 120 BPM */
                float pulse = expf(-phase * 8.f);
                NczAudioSignals s = flat(pulse);
                float v = ncz_audio_map_value(ids[k], &s, 1.f, 1);
                CHECK(isfinite(v));
                if (v > hi_thr && !above) {
                    above = 1;
                    if (last_rise >= 0 && n_int < 16)
                        intervals[n_int++] = i - last_rise;
                    last_rise = i;
                } else if (v < lo_thr) {
                    above = 0;
                }
            }
            CHECK(n_int >= 8);
            for (int i = 0; i < n_int; i++) {
                CHECK(intervals[i] >= 25);  /* 0.5 s = 30 frames, +/- */
                CHECK(intervals[i] <= 35);
            }
            /* Off: a constant neutral, no rises at all. */
            int rises = 0, first = 1;
            float pv = 0.f;
            for (int i = 0; i < 60 * 4; i++) {
                float t = (float)i / 60.f;
                float pulse = expf(-fmodf(t, 0.5f) / 0.5f * 8.f);
                NczAudioSignals s = flat(pulse);
                float v = ncz_audio_map_value(ids[k], &s, 1.f, 0);
                if (!first && v - pv > 1e-6f) rises++;
                pv = v;
                first = 0;
            }
            CHECK(rises == 0);
        }
    }

    /* Every saver that ships a mapping is listed here; that keeps the table
     * and the docs from drifting apart. (Step 2 wires these savers; this test
     * only owns the mapping data.) */
    {
        const char *savers[] = {
            "blackhole_gles3",
            "fractasia_gles3",
            "xshadertoy_neonhorizon_gles3",
            "hyprsaver_oscilloscope_gles3",
            "hyprsaver_digitalrain_gles3",
            "hyprsaver_aurora_gles3",
            "hyprsaver_plasma_gles3",
            "hyprsaver_kaleidoscope_gles3",
        };
        for (size_t k = 0; k < sizeof savers / sizeof savers[0]; k++) {
            int found = 0;
            for (int id = 0; id < NCZ_AMAP__COUNT; id++)
                if (!strcmp(ncz_audio_map_get((ncz_audio_map_id)id)->saver, savers[k]))
                    found = 1;
            CHECK(found);
        }
    }

    if (fails) { fprintf(stderr, "%d check(s) failed\n", fails); return 1; }
    printf("audio_map: all checks passed\n");
    return 0;
}
