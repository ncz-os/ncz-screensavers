/* SPDX-License-Identifier: Apache-2.0 */
/* The interactive window's view, gestures and controls (src/bh_app.h). */
#include <stdio.h>
#include "bh_app.h"
#include "bh_credits_roll.h"

static int bad;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); bad = 1; } } while (0)

static BhAppView fresh(void) { BhAppView v; bhapp_reset(&v); return v; }

static void credits(void)
{
    static BhCreditsRow rows[BHCR_ROWS];
    int n = bhcr_build(rows, BHCR_ROWS);
    CHECK(n > 40 && n < BHCR_ROWS); /* all of it, with room to spare */
    for (int i = 0; i < n; ++i) CHECK(strlen(rows[i].text) <= BHCR_COLS);
    CHECK(!strcmp(rows[0].text, BHC_TITLE) && rows[0].title == 2);
    CHECK(bhcr_wrap(rows, 0, 2, "abcdefghijklmnopqrstuvwxyz0123456789 and more words here", 0) == 2);
    CHECK(!strcmp(rows[0].text, "abcdefghijklmnopqrstuvwxyz") && !strcmp(rows[1].text, "0123456789 and more words"));
}

int main(void)
{
    credits();
    BhAppView v = fresh();
    CHECK(v.zoom == 1.f && v.yaw == 0.f && v.pan_x == 0.f);

    /* a drag right and down: yaw and pitch go down, as on the iPhone */
    bhapp_rotate(&v, 100, 100);
    CHECK(v.yaw < 0.f && v.pitch < 0.f);
    bhapp_rotate(&v, 0, 100000);
    CHECK(v.pitch == -BHAPP_PITCH_MAX);

    /* pan is in half heights, up is positive, and bounded */
    v = fresh();
    bhapp_pan(&v, 100, 100, 400);
    CHECK(fabsf(v.pan_x - .5f) < 1e-6f && fabsf(v.pan_y + .5f) < 1e-6f);
    bhapp_pan(&v, 100000, 0, 400);
    CHECK(v.pan_x == BHAPP_PAN_MAX);
    bhapp_pan(&v, 1, 1, 0);
    CHECK(v.pan_x == BHAPP_PAN_MAX);

    bhapp_zoom(&v, 100);
    CHECK(v.zoom == BHAPP_ZOOM_MAX);
    bhapp_zoom(&v, 0);
    bhapp_zoom(&v, -1);
    CHECK(v.zoom == BHAPP_ZOOM_MAX);
    bhapp_zoom(&v, 1e-6f);
    CHECK(v.zoom == BHAPP_ZOOM_MIN);

    /* a tap, then a second one soon after at the same place */
    BhAppTouch t = {0};
    v = fresh();
    bhapp_down(&t, 1, 50, 50, 1000);
    bhapp_move(&t, &v, 1, 54, 50, 1, 800);
    CHECK(bhapp_up(&t, 1, 1, 1100) == BHAPP_TAP);
    CHECK(v.yaw == 0.f);
    bhapp_down(&t, 2, 52, 50, 1200);
    CHECK(bhapp_up(&t, 2, 1, 1250) == BHAPP_DOUBLE_TAP);
    /* a long press is no tap */
    bhapp_down(&t, 3, 50, 50, 5000);
    CHECK(bhapp_up(&t, 3, 1, 6000) == BHAPP_NONE);

    /* one finger dragging turns, and is no tap */
    bhapp_down(&t, 4, 100, 100, 7000);
    bhapp_move(&t, &v, 4, 200, 100, 1, 800);
    bhapp_move(&t, &v, 4, 300, 100, 1, 800);
    CHECK(v.yaw < 0.f);
    CHECK(bhapp_up(&t, 4, 1, 7100) == BHAPP_NONE);

    /* two fingers moving together pan and do not turn; apart they zoom */
    v = fresh();
    bhapp_down(&t, 1, 300, 400, 8000);
    bhapp_down(&t, 2, 500, 400, 8010);
    bhapp_move(&t, &v, 1, 300, 440, 1, 800);
    bhapp_move(&t, &v, 2, 500, 440, 1, 800);
    CHECK(v.yaw == 0.f && fabsf(v.pan_y + .1f) < 1e-5f && fabsf(v.zoom - 1.f) < .03f);
    CHECK(fabsf(v.roll) < 1e-6f); /* one finger after the other rolls nothing */
    float zoom = v.zoom;
    bhapp_move(&t, &v, 2, 700, 440, 1, 800);
    CHECK(v.zoom > zoom * 1.5f);
    bhapp_down(&t, 3, 10, 10, 8020); /* a third finger is ignored */
    CHECK(t.count == 2);
    CHECK(bhapp_up(&t, 1, 1, 8100) == BHAPP_NONE);
    /* the finger left behind does not turn the view */
    bhapp_move(&t, &v, 2, 900, 700, 1, 800);
    CHECK(v.yaw == 0.f);
    CHECK(bhapp_up(&t, 2, 1, 8200) == BHAPP_NONE);

    char s[32];
    bhapp_next_scene("single,binary,random,merger", "binary", 1, s, sizeof s);
    CHECK(!strcmp(s, "merger"));
    bhapp_next_scene("single,binary,random,merger", "merger", 1, s, sizeof s);
    CHECK(!strcmp(s, "single"));
    bhapp_next_scene("single,binary,random,merger", "single", -1, s, sizeof s);
    CHECK(!strcmp(s, "merger"));
    bhapp_next_scene("single,binary", "elsewhere", 1, s, sizeof s);
    CHECK(!strcmp(s, "single"));

    if (!bad) puts("bh-app: ok");
    return bad;
}
