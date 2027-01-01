/* SPDX-License-Identifier: Apache-2.0 */
/* test_blackhole_eht_look.c - the `eht-look` option (Black Hole telescope
 * blur toggle): its table row, the effective-beam precedence and the two
 * presets that ship the blur off.
 *
 * The telescope blur is OFF by default for the named holes (maintainer
 * decision, 2026-12-03) and is a user-facing on/off toggle:
 *
 *   effective FWHM = eht-beam            when eht-beam > 0 (explicit value or
 *                                        advanced override; captures keep
 *                                        passing --eht-beam=20)
 *                  = 20  (BH_BEAM_LOOK)  when eht-look is true
 *                  = 0                    otherwise (sharp ray-traced image)
 *
 * Pure C, no GL: it drives the REAL option table (src/blackhole_opts.h)
 * through the shared parser (src/ncz_options.c) and the pure header
 * (src/bh_beam.h), so the toggle cannot drift from the engine.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ncz_options.h"
#include "blackhole_opts.h"
#include "bh_beam.h"

static int fails;

static void ok(int cond, const char *what) {
    if (!cond) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

static void check(int cond, const char *what, const char *got) {
    if (!cond) {
        printf("FAIL %s (got \"%s\")\n", what, got ? got : "(null)");
        fails++;
    }
}

/* One table row by name (the parser's own lookup, so it cannot drift). */
static const ncz_opt_def *row(const char *name) {
    for (size_t i = 0; i < BH_NOPTS; i++)
        if (!strcmp(BH_OPTS[i].name, name)) return &BH_OPTS[i];
    return NULL;
}

/* Resolve the table against a key file and command line, in the engine's own
 * precedence order (file < environment < command line). */
static void resolve(ncz_opts *o, const char *kf, const char **argv, int argc) {
    ok(ncz_opts_init(o, BH_OPTS, BH_NOPTS) == 0, "opts init");
    o->quiet = 1;
    if (kf) ncz_opts_apply_keyfile(o, kf, "blackhole", "test.conf");
    ncz_opts_apply_env(o, "NCZ_BLACKHOLE_", NULL);
    char *av[8];
    int ac = 1;
    av[0] = (char *)"blackhole_gles3";
    for (int i = 0; i < argc && ac < 8; i++) av[ac++] = (char *)argv[i];
    ncz_opts_apply_argv(o, ac, av, "blackhole_gles3");
}

/* Effective FWHM the engine derives from the resolved option set. */
static double effective(const ncz_opts *o) {
    return bh_beam_effective(ncz_opts_get_float(o, "eht-beam"),
                             ncz_opts_get_bool(o, "eht-look"));
}

static void test_table_row(void) {
    const ncz_opt_def *d = row("eht-look");
    ok(d != NULL, "eht-look is in the option table");
    if (!d) return;
    ok(d->type == NCZ_OPT_BOOL, "eht-look is a boolean");
    ok(!strcmp(d->def, "false"), "eht-look defaults to false (off)");
    ok(!strcmp(d->group, "Style"), "eht-look is in the Style group");
    ok(d->label[0] != 0 && d->desc[0] != 0, "eht-look has a label and a description");
    ok(strstr(d->label, "Telescope blur") != NULL, "eht-look label names the toggle");
    ok(strstr(d->desc, "Sgr A*") != NULL && strstr(d->desc, "M87*") != NULL,
       "eht-look description names the holes it applies to");

    /* The advanced override stays a float so captures keep passing it. */
    const ncz_opt_def *b = row("eht-beam");
    ok(b != NULL && b->type == NCZ_OPT_FLOAT, "eht-beam is still an advanced float");
    ok(b != NULL && !strcmp(b->def, "0"), "eht-beam still defaults to 0");
}

static void test_pure_precedence_table(void) {
    /* The precedence table (no parsing involved). */
    ok(bh_beam_effective(0, 0) == 0, "beam 0, look off -> 0 (sharp)");
    ok(bh_beam_effective(0, 1) == BH_BEAM_LOOK_FWHM, "beam 0, look on -> 20 uas");
    ok(bh_beam_effective(20, 0) == 20, "beam 20, look off -> 20 (explicit wins)");
    ok(bh_beam_effective(20, 1) == 20, "beam 20, look on -> 20 (not doubled)");
    ok(bh_beam_effective(35, 1) == 35, "beam 35, look on -> 35 (explicit value wins)");
    ok(bh_beam_effective(35, 0) == 35, "beam 35, look off -> 35");
    ok(BH_BEAM_LOOK_FWHM == 20.0, "the EHT look beam is 20 uas");
}

static void test_defaults(void) {
    ncz_opts o;
    resolve(&o, NULL, NULL, 0);
    ok(!ncz_opts_get_bool(&o, "eht-look"), "eht-look is off by default");
    check(ncz_opts_get_float(&o, "eht-beam") == 0, "eht-beam defaults to 0",
          ncz_opts_get(&o, "eht-beam"));
    ok(effective(&o) == 0, "the default launch draws the sharp image");
}

static void test_four_case_parsing(void) {
    /* Fleet /tmp can be out of inodes; honor TMPDIR (meson sets it to the
     * private test dir, which the offload runner keeps on a real disk). */
    const char *tmpd = getenv("TMPDIR");
    char kf[256];
    int n = snprintf(kf, sizeof kf, "%s/bh-eht-look-XXXXXX",
             tmpd && tmpd[0] ? tmpd : "/tmp");
    if (n < 0 || (size_t)n >= sizeof kf) return;  /* truncated template */
    int fd = mkstemp(kf);
    ok(fd >= 0, "temp key file");
    if (fd < 0) return;
    FILE *f = fdopen(fd, "w");
    ok(f != NULL, "fdopen succeeded");
    if (!f) {
        close(fd);
        unlink(kf);
        return;
    }
    fputs("[blackhole]\neht-look=true\n", f);
    fclose(f);

    ncz_opts o;

    /* Case 1: nothing set, off, sharp. */
    resolve(&o, NULL, NULL, 0);
    ok(effective(&o) == 0, "case 1: default -> 0");

    /* Case 2: the toggle on (key file) gives the 20 uas look. */
    resolve(&o, kf, NULL, 0);
    ok(ncz_opts_get_bool(&o, "eht-look"), "case 2: key file sets eht-look");
    ok(effective(&o) == 20, "case 2: eht-look=true -> 20 uas");

    /* Case 3: toggle on, an explicit beam wins. */
    const char *beam20[] = {"--eht-beam=20"};
    resolve(&o, kf, beam20, 1);
    ok(effective(&o) == 20, "case 3: --eht-beam=20 with look on -> 20");

    /* Case 4: toggle on, a different explicit beam is used verbatim. */
    const char *beam35[] = {"--eht-beam=35"};
    resolve(&o, kf, beam35, 1);
    ok(effective(&o) == 35, "case 4: --eht-beam=35 with look on -> 35");

    /* The negated flag form turns the toggle back off. */
    const char *nolk[] = {"--no-eht-look"};
    resolve(&o, NULL, nolk, 1);
    ok(!ncz_opts_get_bool(&o, "eht-look"), "--no-eht-look turns the toggle off");

    /* Environment channel: NCZ_BLACKHOLE_EHT_LOOK. */
    setenv("NCZ_BLACKHOLE_EHT_LOOK", "true", 1);
    resolve(&o, NULL, NULL, 0);
    ok(effective(&o) == 20, "environment channel: NCZ_BLACKHOLE_EHT_LOOK=true -> 20");
    setenv("NCZ_BLACKHOLE_EHT_LOOK", "false", 1);
    resolve(&o, NULL, NULL, 0);
    ok(effective(&o) == 0, "environment channel: NCZ_BLACKHOLE_EHT_LOOK=false -> 0");
    unsetenv("NCZ_BLACKHOLE_EHT_LOOK");

    unlink(kf);
}

/* The two presets ship eht-beam=0 and leave the toggle at its default. */
static void preset_value(const char *root, const char *preset, const char *group,
                         const char *key, char *out, size_t cap) {
    char path[512];
    snprintf(path, sizeof path, "%s/assets/screensaver-chooser/options/presets/blackhole/%s.conf",
             root, preset);
    ncz_opts o;
    ncz_opts_init(&o, BH_OPTS, BH_NOPTS);
    o.quiet = 1;
    ncz_opts_apply_keyfile(&o, path, group, preset);
    snprintf(out, cap, "%s", ncz_opts_get(&o, key));
}

static void test_presets_are_off_by_default(const char *root) {
    const char *holes[] = {"sagittarius-a-star", "m87-star"};
    for (unsigned i = 0; i < 2; i++) {
        char v[64] = "", what[160];
        preset_value(root, holes[i], "blackhole", "eht-beam", v, sizeof v);
        snprintf(what, sizeof what, "%s: eht-beam is 0 (blur off)", holes[i]);
        check(!strcmp(v, "0"), what, v);
        preset_value(root, holes[i], "blackhole", "palette", v, sizeof v);
        snprintf(what, sizeof what, "%s: palette stays eht", holes[i]);
        check(!strcmp(v, "eht"), what, v);
        memset(v, 0, sizeof v);
        preset_value(root, holes[i], "blackhole", "eht-look", v, sizeof v);
        snprintf(what, sizeof what, "%s: eht-look is false/absent", holes[i]);
        check(v[0] == 0 || !strcmp(v, "false"), what, v);
    }
}

int main(int argc, char **argv) {
    test_table_row();
    test_pure_precedence_table();
    test_defaults();
    test_four_case_parsing();
    test_presets_are_off_by_default(argc > 1 ? argv[1] : ".");
    if (fails) {
        printf("%d failure(s)\n", fails);
        return 1;
    }
    printf("ok: eht-look off by default, 4-case precedence, presets at beam 0\n");
    return 0;
}
