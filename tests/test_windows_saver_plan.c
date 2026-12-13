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

    if (fails) return 1;
    puts("windows saver plan: ok");
    return 0;
}
