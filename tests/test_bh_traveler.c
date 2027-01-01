/* SPDX-License-Identifier: Apache-2.0 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "bh_traveler.h"

int main(void) {
    assert(bht_cue_at(0.) == 0 && bht_dissolve(0.) == 1.);
    for (int i = 1; i < BHT_FILM_CUES; ++i) {
        double at = bht_cue_start(i);
        assert(at > bht_cue_start(i - 1) + BHT_FILM_DISSOLVE);
        assert(bht_cue_at(at - .001) == i - 1 && bht_cue_at(at) == i);
        assert(bht_dissolve(at) == 0. && bht_dissolve(at + BHT_FILM_DISSOLVE) == 1.);
    }
    /* The film ends on the quasar, under the credits. */
    assert(!strcmp(bht_cue(BHT_FILM_CUES - 1)->scene, "quasar"));
    assert(bht_cue_start(BHT_FILM_CUES - 1) < BHT_FILM_ROLL_FROM + 1.);
    /* The cutaway is never on screen. */
    for (int i = 0; i < BHT_FILM_CUES; ++i)
        if (!strcmp(bht_cue(i)->scene, "core-collapse")) assert(bht_cue(i)->whole_star);
    assert(bht_fade(0.) == 0.f && bht_fade(BHT_FILM_LENGTH) == 0.f && bht_fade(60.) == 1.f);
    float x, y;
    bht_shift(BHT_FILM_TITLE_AT + 5., 0, &x, &y);
    assert(x > .2f && y == 0.f);
    bht_shift(100., 1, &x, &y);
    assert(x == 0.f && y < -.2f);
    for (int portrait = 0; portrait < 2; ++portrait)
        for (double t = 0.; t <= BHT_FILM_LENGTH; t += 1. / 30.) {
            BhtShip s;
            if (!bht_ship(t, portrait, &s)) continue;
            assert(s.alpha >= 0.f && s.alpha <= 1.f && s.length > 0.f && s.behind >= 0.f && s.behind <= 1.f);
            assert(isfinite(s.x) && isfinite(s.y));
        }
    puts("ok");
    return 0;
}
