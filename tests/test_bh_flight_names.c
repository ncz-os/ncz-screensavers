/* SPDX-License-Identifier: Apache-2.0 */
/* Flight plans carry their own names; the ids of earlier releases still work. */
#include "blackhole_flight_plans.h"
#include "ncz_options.h"
#include "blackhole_opts.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    static const char *const old[] = {"voyager2-jupiter","voyager2-saturn","voyager2-uranus","voyager2-neptune","voyager1-jupiter","voyager1-saturn","new-horizons-pluto","cassini-soi","juno-perijove","parker-perihelion"};
    static const char *const now[] = {"long-swing","ring-crossing","over-the-pole","deep-dive","grand-arrival","high-pass","fast-and-far","slow-capture","polar-skim","sun-diver"};
    const ncz_opt_def d = {"flightplan", NCZ_OPT_ENUM, "auto", 0, 0, BH_FLIGHT_PLAN_CHOICES,
                           BH_FLIGHT_PLAN_ALIASES, NULL, "Flight plan", "", "Camera"};
    char out[64], err[128];
    /* The option table spells the generated strings out (tools read it as text). */
    int seen = 0;
    for (int i = 0; i < (int)(sizeof BH_OPTS / sizeof BH_OPTS[0]); i++) {
        const ncz_opt_def *o = &BH_OPTS[i];
        if (!o->name || strcmp(o->name, "flightplan")) continue;
        assert(!strcmp(o->choices, BH_FLIGHT_PLAN_CHOICES) && !strcmp(o->aliases, BH_FLIGHT_PLAN_ALIASES));
        assert(strstr(o->desc, BH_FLIGHT_PLAN_HELP));
        seen++;
    }
    assert(seen == 1);
    assert(BH_FLIGHT_PLAN_COUNT == 10);
    for (int i = 0; i < 10; i++) {
        assert(!ncz_opt_validate(&d, old[i], out, sizeof out, err, sizeof err) && !strcmp(out, now[i]));
        assert(!ncz_opt_validate(&d, now[i], out, sizeof out, err, sizeof err) && !strcmp(out, now[i]));
        const BhFlightPlan *p = &bhf_plans[i];
        assert(!strcmp(p->id, now[i]) && bhf_plan_named(p->name) == p && p->desc[0]);
        assert(!strstr(p->name, "Voyager") && !strstr(p->desc, "Voyager"));
    }
    puts("ok");
    return 0;
}
