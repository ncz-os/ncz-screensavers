/* SPDX-License-Identifier: Apache-2.0 */
#include <stdio.h>
#include <string.h>
#include "../ports/windows/saver_plan.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void cmd(const char *s, enum saver_mode m, unsigned long long h)
{
    struct saver_cmd r = saver_parse(s);
    if (r.mode != m || r.hwnd != h) {
        fprintf(stderr, "FAIL parse '%s': mode %d hwnd %llu (want %d %llu)\n", s ? s : "(null)", r.mode, r.hwnd, m, h);
        fails++;
    }
}

int main(void)
{
    cmd("", SAVER_CONFIG, 0);
    cmd(NULL, SAVER_CONFIG, 0);
    cmd("/s", SAVER_RUN, 0);
    cmd("/S", SAVER_RUN, 0);
    cmd("-s", SAVER_RUN, 0);
    cmd("/c", SAVER_CONFIG, 0);
    cmd("/c:132456", SAVER_CONFIG, 132456);
    cmd("/p 65538", SAVER_PREVIEW, 65538);
    cmd("/P:65538", SAVER_PREVIEW, 65538);
    cmd("/p", SAVER_IGNORE, 0);
    cmd("/a 123", SAVER_IGNORE, 0);
    cmd("/sx", SAVER_IGNORE, 0);
    cmd("garbage", SAVER_IGNORE, 0);
    cmd("  /s", SAVER_RUN, 0);
    cmd("/p 18446744073709551615", SAVER_PREVIEW, 18446744073709551615ull);

    CHECK(!strcmp(saver_parse("/s --preset=ton-618").extra, "--preset=ton-618"));
    CHECK(!strcmp(saver_parse("/s").extra, ""));
    CHECK(!strcmp(saver_parse("/p 5").extra, ""));

    int out[SAVER_MAX_DISPLAYS];
    CHECK(saver_plan_displays(1, out, SAVER_MAX_DISPLAYS) == 1 && out[0] == 0);
    CHECK(saver_plan_displays(0, out, SAVER_MAX_DISPLAYS) == 1 && out[0] == -1);
    CHECK(saver_plan_displays(-3, out, SAVER_MAX_DISPLAYS) == 1 && out[0] == -1);
    CHECK(saver_plan_displays(3, out, SAVER_MAX_DISPLAYS) == 3 && out[0] == 0 && out[1] == 1 && out[2] == 2);
    CHECK(saver_plan_displays(20, out, SAVER_MAX_DISPLAYS) == SAVER_MAX_DISPLAYS && out[7] == 7);
    CHECK(saver_plan_displays(4, out, 2) == 2);
    CHECK(saver_plan_displays(4, out, 0) == 0);

    CHECK(saver_child_exit_ends_saver(0, 100) == 1);      /* input right away still ends it */
    CHECK(saver_child_exit_ends_saver(0, 600000) == 1);
    CHECK(saver_child_exit_ends_saver(1, 800) == 0);      /* failed to start: ignore that monitor */
    CHECK(saver_child_exit_ends_saver(1, 600000) == 1);   /* crash later: end the saver */

    /* second screen: primary first as the scene, the rest as data */
    {
        int plan[SAVER_MAX_DISPLAYS], roles[SAVER_MAX_DISPLAYS];
        int n = saver_plan_displays(3, plan, SAVER_MAX_DISPLAYS);
        n = saver_plan_roles(n, plan, roles, 1, NCZ_SS_DATA);
        CHECK(n == 3 && plan[0] == 1 && plan[1] == 0 && plan[2] == 2);
        CHECK(roles[0] == NCZ_ROLE_SCENE && roles[1] == NCZ_ROLE_DATA && roles[2] == NCZ_ROLE_DATA);
        n = saver_plan_displays(3, plan, SAVER_MAX_DISPLAYS);
        n = saver_plan_roles(n, plan, roles, 0, NCZ_SS_DATA);
        CHECK(n == 3 && plan[0] == 0 && plan[1] == 1 && plan[2] == 2 && roles[0] == NCZ_ROLE_SCENE);
        n = saver_plan_displays(2, plan, SAVER_MAX_DISPLAYS);
        n = saver_plan_roles(n, plan, roles, 1, NCZ_SS_SCENE);
        CHECK(n == 2 && plan[0] == 1 && plan[1] == 0 && roles[0] == NCZ_ROLE_SCENE && roles[1] == NCZ_ROLE_SCENE);
        n = saver_plan_displays(2, plan, SAVER_MAX_DISPLAYS);
        n = saver_plan_roles(n, plan, roles, 0, NCZ_SS_MIRROR);
        CHECK(n == 2 && roles[1] == NCZ_ROLE_SCENE);
        n = saver_plan_displays(3, plan, SAVER_MAX_DISPLAYS);
        n = saver_plan_roles(n, plan, roles, 2, NCZ_SS_OFF);
        CHECK(n == 1 && plan[0] == 2 && roles[0] == NCZ_ROLE_SCENE);
        /* a primary that is not in the plan (a hot-unplug) falls back to the first entry */
        n = saver_plan_displays(2, plan, SAVER_MAX_DISPLAYS);
        n = saver_plan_roles(n, plan, roles, 7, NCZ_SS_DATA);
        CHECK(n == 2 && plan[0] == 0 && roles[1] == NCZ_ROLE_DATA);
        /* one monitor, or the unknown-count plan: unchanged */
        n = saver_plan_displays(1, plan, SAVER_MAX_DISPLAYS);
        n = saver_plan_roles(n, plan, roles, 0, NCZ_SS_DATA);
        CHECK(n == 1 && plan[0] == 0 && roles[0] == NCZ_ROLE_SCENE);
        n = saver_plan_displays(0, plan, SAVER_MAX_DISPLAYS);
        n = saver_plan_roles(n, plan, roles, 0, NCZ_SS_DATA);
        CHECK(n == 1 && plan[0] == -1);
        CHECK(saver_second_screen_mode(NULL) == NCZ_SS_DATA && saver_second_screen_mode("") == NCZ_SS_DATA);
        CHECK(saver_second_screen_mode("mirror") == NCZ_SS_MIRROR && saver_second_screen_mode("scene") == NCZ_SS_SCENE);
        CHECK(saver_second_screen_mode("off") == NCZ_SS_OFF && saver_second_screen_mode("bogus") == NCZ_SS_DATA);
    }

    if (fails) return 1;
    puts("windows saver plan: ok");
    return 0;
}
