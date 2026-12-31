/* SPDX-License-Identifier: Apache-2.0 */
#undef NDEBUG
#include <assert.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include "blackhole_axis.h"

static float draw(uint32_t *state) {
    *state ^= *state << 13; *state ^= *state >> 17; *state ^= *state << 5;
    return (float)(*state & 0xffffffu) / 16777215.f;
}

int main(void) {
    int within_eight = 0;
    for (uint32_t seed = 1; seed <= 100000; ++seed) {
        uint32_t a = seed, b = seed;
        float sign = draw(&a), magnitude = draw(&a);
        float sign2 = draw(&b), magnitude2 = draw(&b);
        float tilt = bh_auto_disk_tilt(sign, magnitude);
        assert(tilt == bh_auto_disk_tilt(sign2, magnitude2));
        float degrees = bh_disk_tilt_degrees(-1.f, tilt);
        assert(degrees <= 15.f);
        within_eight += degrees <= 8.f;
        assert(bh_disk_tilt_degrees(90.f, tilt) == 90.f);
        float v[47] = {0};
        v[38] = tilt;
        bh_flyby_axis(v, 1, 0);
        assert(v[38] == 0.f);
    }
    assert(within_eight >= 80000);
    printf("100000 seeded tilts: max <= 15 degrees; %d <= 8 degrees\n", within_eight);
    const float original[47] = {
        1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
        17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32,
        33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47
    };
    const float expected[47] = {
        1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
        17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32,
        33, 34, 35, 0, 0, 1, 0, 40, 41, 42, 0, 44, 45, 46, 47
    };
    const int flybys[] = {0, 1, 9, 10};
    for (size_t i = 0; i < sizeof flybys / sizeof flybys[0]; ++i) {
        for (int override = 0; override <= 1; ++override) {
            float actual[47];
            memcpy(actual, original, sizeof actual);
            bh_flyby_axis(actual, flybys[i], override);
            const float *want = flybys[i] && !override ? expected : original;
            assert(memcmp(actual, want, sizeof actual) == 0);
        }
    }
    return 0;
}
