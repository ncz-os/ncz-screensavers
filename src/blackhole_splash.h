/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_SPLASH_H
#define BLACKHOLE_SPLASH_H

typedef struct {
    const char *renderer, *version;
    int shader_lines, cpu_threads;
    double est_seconds;
    const char *state;
} bhs_info;

void bhs_draw(const bhs_info *info, double elapsed, int w, int h);

#endif
