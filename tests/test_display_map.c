/* SPDX-License-Identifier: Apache-2.0 */
/* Display -> engine mapping logic (no GPU, no SDL). */
#include <stdio.h>
#include "ncz_display_map.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main(void)
{
    int idx = 99, out[8];
    ncz_disp_rect r;

    CHECK(ncz_disp_parse("all", &idx) == NCZ_DISP_ALL);
    CHECK(ncz_disp_parse("0", &idx) == NCZ_DISP_SINGLE && idx == 0);
    CHECK(ncz_disp_parse("3", &idx) == NCZ_DISP_SINGLE && idx == 3);
    CHECK(ncz_disp_parse("-1", &idx) == NCZ_DISP_INVALID);
    CHECK(ncz_disp_parse("x", &idx) == NCZ_DISP_INVALID);
    CHECK(ncz_disp_parse("1x", &idx) == NCZ_DISP_INVALID);
    CHECK(ncz_disp_parse("", &idx) == NCZ_DISP_INVALID);
    CHECK(ncz_disp_parse(NULL, &idx) == NCZ_DISP_INVALID);

    CHECK(ncz_disp_parse_rect("0,0,3840,2160", &r) && r.w == 3840 && r.h == 2160);
    CHECK(ncz_disp_parse_rect("-1920,-200,1920,1080", &r) && r.x == -1920 && r.y == -200);
    CHECK(!ncz_disp_parse_rect("0,0,0,10", &r));
    CHECK(!ncz_disp_parse_rect("1,2,3", &r));
    CHECK(!ncz_disp_parse_rect("1,2,3,4,5", &r));
    CHECK(!ncz_disp_parse_rect("a,b,c,d", &r));

    /* A desktop layout: two 3840x2160 displays side by side (points, top-left origin). */
    ncz_disp_rect d2[2] = { { 0, 0, 1920, 1080 }, { 1920, 0, 1920, 1080 } };
    ncz_disp_rect w;
    w = (ncz_disp_rect){ 1920, 0, 1920, 1080 };
    CHECK(ncz_disp_match_rect(d2, 2, &w) == 1);
    w = (ncz_disp_rect){ 0, 0, 1920, 1080 };
    CHECK(ncz_disp_match_rect(d2, 2, &w) == 0);
    /* mostly on display 1 with a small spill onto 0 */
    w = (ncz_disp_rect){ 1800, 0, 1920, 1080 };
    CHECK(ncz_disp_match_rect(d2, 2, &w) == 1);
    /* display order differs from the caller's order: match by geometry, not index */
    ncz_disp_rect swapped[2] = { { 1920, 0, 1920, 1080 }, { 0, 0, 1920, 1080 } };
    w = (ncz_disp_rect){ 0, 0, 1920, 1080 };
    CHECK(ncz_disp_match_rect(swapped, 2, &w) == 1);
    /* nothing overlaps */
    w = (ncz_disp_rect){ 9000, 9000, 100, 100 };
    CHECK(ncz_disp_match_rect(d2, 2, &w) == -1);
    CHECK(ncz_disp_match_rect(d2, 0, &w) == -1);

    /* one engine per display */
    CHECK(ncz_disp_plan(NCZ_DISP_ALL, -1, 2, out, 8) == 2 && out[0] == 0 && out[1] == 1);
    CHECK(ncz_disp_plan(NCZ_DISP_ALL, -1, 1, out, 8) == 1 && out[0] == 0);
    CHECK(ncz_disp_plan(NCZ_DISP_ALL, -1, 3, out, 2) == 2);
    CHECK(ncz_disp_plan(NCZ_DISP_ALL, -1, 0, out, 8) == 0);
    CHECK(ncz_disp_plan(NCZ_DISP_SINGLE, 1, 2, out, 8) == 1 && out[0] == 1);
    CHECK(ncz_disp_plan(NCZ_DISP_SINGLE, 5, 2, out, 8) == 1 && out[0] == 0);

    if (fails) return 1;
    puts("test_display_map: ok");
    return 0;
}
