/* SPDX-License-Identifier: Apache-2.0 */
#include "bh_check.h"
#include <stdio.h>
#include <string.h>

#include "blackhole_facts.h"
#include "blackhole_overlay.h"

int main(void)
{
    BH_CHECK(BH_FACT_COUNT >= 100);
    int shadow = 0, isco = 0;
    for (size_t i = 0; i < BH_FACT_COUNT; i++) {
        const char *t = bh_facts[i].text;
        BH_CHECK(bh_facts[i].id && *bh_facts[i].id);
        if (!strcmp(bh_facts[i].id,"g-shadow-size")) shadow = strstr(t,"5.2 Schwarzschild radii") != NULL;
        if (!strcmp(bh_facts[i].id,"g-isco")) isco = strstr(t,"three Schwarzschild radii") != NULL;
        BH_CHECK(t && strlen(t) >= 20 && strlen(t) <= 170);
        for (const char *c = t; *c; c++) BH_CHECK((unsigned char)*c >= 32 && (unsigned char)*c < 127);
        for (size_t j = i + 1; j < BH_FACT_COUNT; j++) BH_CHECK(strcmp(bh_facts[i].id, bh_facts[j].id));
    }
    BH_CHECK(shadow && isco);
    bho_layout l;
    int fit = 0;
    for (size_t i = 0; i < BH_FACT_COUNT; i++)
        if (bho_fact_layout(&l, bh_facts[i].text, 1920, 1080, 1100.f) == 0) {
            fit++;
            BH_CHECK(l.n >= 1 && l.n <= 2);
            char joined[400] = "";
            for (int k = 0; k < l.n; k++) {
                BH_CHECK(l.b[k].line_count == 1);
                BH_CHECK(l.b[k].x >= 0 && l.b[k].x + l.b[k].w <= 1920 - 100);
                if (k) strcat(joined, " ");
                strcat(joined, l.b[k].lines[0]);
            }
            if (l.n == 2) BH_CHECK(l.b[1].y > l.b[0].y + l.b[0].h);
            BH_CHECK(!strcmp(joined, bh_facts[i].text));
        }
    BH_CHECK(fit >= (int)(BH_FACT_COUNT * 9 / 10));
    BH_CHECK(bho_fact_layout(&l, bh_facts[0].text, 1920, 1080, 100.f) == -1 && l.n == 0);
    BH_CHECK(bho_fact_layout(&l, bh_facts[0].text, 32, 32, 0.f) == -1);
    BH_CHECK(bho_fact_layout(NULL, bh_facts[0].text, 1920, 1080, 0.f) == -1);
    bho_layout p;
    { int rc = bho_promo_build_lift(&p, 1920, 1080, 0.f); BH_CHECK(rc == 0); }
    BH_CHECK(bho_promo_build_lift(&l, 640, 64, bho_fact_lift(640, 64)) == -1 && l.n == 0);
    float y0 = p.b[0].y;
    { int rc = bho_promo_build_lift(&p, 1920, 1080, bho_fact_lift(1920, 1080)); BH_CHECK(rc == 0); }
    BH_CHECK(p.b[0].y < y0);
    printf("blackhole facts: %zu entries, %d fit the 1080p layout\n", (size_t)BH_FACT_COUNT, fit);
    return 0;
}
