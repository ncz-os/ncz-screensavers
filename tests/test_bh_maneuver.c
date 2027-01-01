/* SPDX-License-Identifier: Apache-2.0 */
/* The word for a camera's motion (src/bh_maneuver.h). */
#include "bh_maneuver.h"

#include <stdio.h>

static int failed;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "failed line %d: %s\n", __LINE__, #x); failed = 1; } } while (0)

/* Flies at steady rates for some seconds; counts the changes of word. */
static BhManeuverKind fly(BhManeuver *m, double *t, double seconds, double *range, double *az, double *el,
                          double *aim, double dr, double daz, double del, double daim, int *changes) {
    BhManeuverKind k = m->kind;
    for (double s = 0; s < seconds; s += .05) {
        BhManeuverKind before = m->kind;
        *t += .05; *range *= 1. + dr * .05; *az += daz * .05; *el += del * .05; *aim += daim * .05;
        k = bh_maneuver_step(m, *t, *range, *az, *el, *aim);
        if (changes && k != before) ++*changes;
    }
    return k;
}

static BhManeuverKind steady(double dr, double daz, double del, double daim, double el0) {
    BhManeuver m = {0};
    double t = 0, range = 20, az = 3.1, el = el0, aim = 1.;
    return fly(&m, &t, 6, &range, &az, &el, &aim, dr, daz, del, daim, 0);
}

int main(void) {
    CHECK(steady(0, 0, 0, 0, .2) == BH_MAN_HOLD);
    CHECK(steady(-.05, 0, 0, 0, .2) == BH_MAN_CLOSE);
    CHECK(steady(.05, 0, 0, 0, .2) == BH_MAN_AWAY);
    CHECK(steady(0, .1, 0, 0, .2) == BH_MAN_ORBIT_RIGHT); /* across the +-pi seam too */
    CHECK(steady(0, -.1, 0, 0, .2) == BH_MAN_ORBIT_LEFT);
    CHECK(steady(0, 0, .06, 0, .2) == BH_MAN_CLIMB);
    CHECK(steady(0, 0, -.06, 0, -.2) == BH_MAN_CLIMB); /* below the disk, going lower */
    CHECK(steady(0, 0, -.06, 0, .8) == BH_MAN_DIVE);
    CHECK(steady(0, 0, 0, -.12, .2) == BH_MAN_TURN);

    /* A rate that wavers about a threshold does not make the word flicker. */
    BhManeuver m = {0};
    double t = 0, range = 20, az = 0, el = .2, aim = 0;
    int changes = 0;
    for (int i = 0; i < 40; ++i)
        fly(&m, &t, .25, &range, &az, &el, &aim, i % 2 ? -.010 : -.016, 0, 0, 0, &changes);
    CHECK(changes <= 1);
    /* The motion stops: the word goes back to holding, once. */
    changes = 0;
    CHECK(fly(&m, &t, 8, &range, &az, &el, &aim, 0, 0, 0, 0, &changes) == BH_MAN_HOLD);
    CHECK(changes <= 1);
    /* Words stay their time even when the motion turns about. */
    changes = 0;
    for (int i = 0; i < 20; ++i)
        fly(&m, &t, .5, &range, &az, &el, &aim, i % 2 ? .1 : -.1, 0, 0, 0, &changes);
    CHECK(changes <= 6);
    /* After a gap the flight starts over. */
    CHECK(bh_maneuver_step(&m, t + 30, 5, 0, 0, 0) == BH_MAN_HOLD);
    return failed;
}
