/* SPDX-License-Identifier: Apache-2.0 */
/* test_blackhole_jet_direction.c - regression guard for the jet-flow direction
 * (item 8): both lobes must stream OUTWARD from the core.
 *
 * The jet is drawn in the fragment shader, so the direction cannot be asserted
 * as a C value. This test reads the shader source (the path is passed by meson)
 * and pins the advection form:
 *
 *   correct: the knot/shock phase advects in the UNSIGNED axis coordinate h,
 *            e.g.  h*.55-u_time*1.6   and   h-JET_BETA*u_time
 *            with the pole selected by sign(sa) so each lobe paints only its
 *            own side.
 *
 *   the bug: the phase carried a per-lobe SIGN, e.g.  -u_time*1.6*sf  or the
 *            historic  -u_time*1.6*sign(sa), which sends one lobe's knots
 *            inward (both travelling +axis, "south to north"). Any of those
 *            forms makes this test (and the flow evidence) fail.
 *
 * The numeric outward-shift measurement lives in the evidence filmstrips
 * (tools/analyze.py flow), because it needs a rendered frame sequence.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
static const char *g_src = NULL;

static long contains(const char *needle) {
    long n = 0;
    for (const char *p = g_src; (p = strstr(p, needle)) != NULL; p += strlen(needle)) n++;
    return n;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s <blackhole.frag>\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", argv[1]); return 2; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *buf = malloc((size_t)n + 1);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) { fclose(f); return 2; }
    fclose(f);
    buf[n] = 0;
    g_src = buf;

    /* The two-lobe evaluator and its beaming/side machinery are present. */
    if (contains("u_jet_beaming") < 1) { failures++; fprintf(stderr, "FAIL: u_jet_beaming absent\n"); }
    if (contains("float sf=sign(sa)") < 1) { failures++; fprintf(stderr, "FAIL: per-lobe side mask absent\n"); }

    /* Outward advection in the UNSIGNED axis coordinate. */
    if (contains("h*.55-u_time*1.6") < 1) {
        failures++; fprintf(stderr, "FAIL: outward knot phase h*.55-u_time*1.6 absent\n");
    }
    if (contains("h-JET_BETA*u_time") < 1) {
        failures++; fprintf(stderr, "FAIL: outward volume phase h-JET_BETA*u_time absent\n");
    }

    /* None of the inward / one-directional forms may survive anywhere. */
    const char *bad[] = {
        "u_time*1.6*sf", "u_time*1.6*sign", "1.6*sign(sa)",
        "u_time*1.2*sf", "u_time*1.2*sign", "1.2*sign(sa)",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        if (contains(bad[i])) { failures++; fprintf(stderr, "FAIL: inward advection form present: %s\n", bad[i]); }

    free(buf);
    if (failures) { fprintf(stderr, "%d check(s) failed\n", failures); return 1; }
    printf("blackhole jet direction (outward in both lobes): ok\n");
    return 0;
}
