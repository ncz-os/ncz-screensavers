/* SPDX-License-Identifier: Apache-2.0 */
/* The galaxy-zoom nucleus stage table (src/blackhole_galaxy_stages.h):
 * monotone coverage of the dive, every stage reachable, plain stage names
 * fit the 16-byte telemetry phase field, facts carrying the measured numbers.
 * No GPU. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "blackhole_galaxy_stages.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main(void)
{
    /* Monotone: a deeper zoom never names an earlier stage. */
    int prev = -1;
    for (int i = 0; i <= 1000; i++) {
        int idx = bhgs_index(i / 1000.0);
        CHECK(idx >= prev && idx >= 0 && idx <= 5);
        prev = idx;
    }
    CHECK(bhgs_index(0.0) == 0 && bhgs_index(1.0) == 5);

    /* Every stage is reachable for each nucleus class, names fit the 16-byte
     * telemetry phase field, unique row-qualified keys fit the 48-byte state
     * field, and facts are non-empty plain text. */
    for (int row = 0; row < 3; row++) {
        int nucleus = row == 0 ? 1 : row == 1 ? 0 : -1;
        int seen[6] = {0};
        for (int i = 0; i <= 1000; i++) {
            int column = bhgs_index(i / 1000.0);
            const BhGalaxyStage *s = bhgs_stage(i / 1000.0, nucleus);
            CHECK(s != NULL);
            CHECK(strlen(s->name) <= 15);
            CHECK(strlen(s->fact) > 20 && strlen(s->fact) < 640);
            seen[column] = 1;
        }
        for (int c = 0; c < 6; c++) CHECK(seen[c]);
    }

    /* Plain stage names resolve directly for the data panel. */
    CHECK(bhgs_by_name("galaxy disk") == &bhgs_stages[0][0]);
    CHECK(bhgs_by_name("cluster core") == &bhgs_stages[1][3]);
    CHECK(bhgs_by_name("no such stage") == NULL);
    CHECK(bhgs_by_name("") == NULL);
    char key[48];
    int col;
    CHECK(bhgs_format_key(key, sizeof key, bhgs_stage(1.0, 1), 1));
    CHECK(!strcmp(key, "sgra:5:Sgr A* ring"));
    CHECK(bhgs_parse_key(key, strlen(key), &col) == &bhgs_stages[0][5]);
    CHECK(col == 5);
    CHECK(bhgs_format_key(key, sizeof key, bhgs_stage(1.0, 0), 0));
    CHECK(!strcmp(key, "galaxy:5:shadow"));
    CHECK(bhgs_parse_key(key, strlen(key), &col) == &bhgs_stages[1][5]);
    CHECK(col == 5);
    CHECK(bhgs_format_key(key, sizeof key, bhgs_stage(1.0, -1), -1));
    CHECK(!strcmp(key, "m87:5:M87* ring"));
    CHECK(bhgs_parse_key(key, strlen(key), &col) == &bhgs_stages[2][5]);
    CHECK(col == 5);
    CHECK(!bhgs_format_key(key, 8, bhgs_stage(1.0, 1), 1));
    CHECK(!bhgs_format_key(key, 0, bhgs_stage(1.0, 1), 1));
    CHECK(!bhgs_format_key(NULL, sizeof key, bhgs_stage(1.0, 1), 1));
    CHECK(!bhgs_format_key(key, sizeof key, NULL, 1));
    CHECK(bhgs_parse_key("sgra:", 5, &col) == NULL);
    CHECK(bhgs_parse_key("sgra", 4, &col) == NULL);
    CHECK(bhgs_parse_key("sgra:5:", 7, &col) == NULL);
    CHECK(bhgs_parse_key("sgra:6:shadow", 13, &col) == NULL);
    CHECK(bhgs_parse_key("", 0, &col) == NULL);
    CHECK(bhgs_parse_key(NULL, 0, &col) == NULL);
    /* Reject keys whose name is not null-terminated within klen. */
    CHECK(bhgs_parse_key("sgra:5:trunc", 9, &col) == NULL);

    /* The closing facts carry the measured numbers. */
    CHECK(strstr(bhgs_stage(1.0, 1)->fact, "4.297 million") != NULL);
    CHECK(strstr(bhgs_stage(1.0, 1)->fact, "52 microarcsec") != NULL);
    CHECK(strstr(bhgs_stage(1.0, -1)->fact, "42 microarcsec") != NULL);
    CHECK(strstr(bhgs_stage(1.0, -1)->fact, "south") != NULL);
    CHECK(strstr(bhgs_stage(0.2, 1)->fact, "200 pc") != NULL);
    CHECK(strstr(bhgs_stage(0.5, 1)->fact, "1.5 to 7 pc") != NULL);

    if (fails) { fprintf(stderr, "%d checks failed\n", fails); return 1; }
    printf("galaxy stages: all checks passed\n");
    return 0;
}