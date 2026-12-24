/* SPDX-License-Identifier: Apache-2.0 */
/* test_blackhole_cinematic_post_opt.c - the cinematic post options
 * (hdr, bloom-mode, auto-exposure-mode, grade) and the agx tone-map value.
 *
 * Every one of them defaults to the pre-option path, so with the defaults the
 * engine compiles no post program and renders the frames it rendered before.
 * This drives the REAL option table through the shared parser (src/ncz_options.c)
 * on a temporary key file so all four channels are exercised with the
 * documented precedence (CLI > env > file > default).
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>

#include "ncz_options.h"
#include "blackhole_opts.h"

static int fails;

static void ok(int cond, const char *what) {
    if (!cond) {
        printf("FAIL %s\n", what);
        fails++;
    }
}

static void check_eq(const char *got, const char *want, const char *what) {
    if (!got || strcmp(got, want)) {
        printf("FAIL %s (got \"%s\", want \"%s\")\n", what, got ? got : "(null)", want);
        fails++;
    }
}

static const ncz_opt_def *row(const char *name) {
    for (size_t i = 0; i < BH_NOPTS; i++)
        if (!strcmp(BH_OPTS[i].name, name)) return &BH_OPTS[i];
    return NULL;
}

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

static void test_table_rows(void) {
    struct { const char *name, *def, *choices; } rows[] = {
        {"hdr", "off", "off,on"},
        {"bloom-mode", "legacy", "legacy,karis"},
        {"auto-exposure-mode", "flight", "flight,histogram"},
        {"grade", "0", NULL},
    };
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        const ncz_opt_def *d = row(rows[i].name);
        ok(d != NULL, "option is in the table");
        if (!d) continue;
        ok(d->type == NCZ_OPT_ENUM || d->type == NCZ_OPT_FLOAT, "option has the documented type");
        check_eq(d->def, rows[i].def, "option defaults to the pre-option path");
        if (rows[i].choices) check_eq(d->choices, rows[i].choices, "option choice list");
        ok(d->desc[0] != 0, "option has a description");
        ok(d->group && !strcmp(d->group, "Image"), "option is in the Image group");
    }
    const ncz_opt_def *g = row("grade");
    ok(g && g->type == NCZ_OPT_FLOAT && g->min == 0 && g->max == 1,
       "grade is a float bounded to 0..1");
    const ncz_opt_def *tm = row("tonemap");
    ok(tm && strstr(tm->choices, "agx") != NULL, "tonemap gained the agx value");
    ok(tm && !strncmp(tm->choices, "classic,luminance,aces", 22),
       "the existing tonemap values keep their order");
}

static void test_defaults_off(void) {
    ncz_opts o;
    resolve(&o, NULL, NULL, 0);
    check_eq(ncz_opts_get(&o, "hdr"), "off", "hdr defaults off");
    check_eq(ncz_opts_get(&o, "bloom-mode"), "legacy", "bloom-mode defaults legacy");
    check_eq(ncz_opts_get(&o, "auto-exposure-mode"), "flight", "auto-exposure-mode defaults flight");
    ok(ncz_opts_get_float(&o, "grade") == 0.f, "grade defaults 0");
    check_eq(ncz_opts_get(&o, "tonemap"), "classic", "tonemap still defaults classic");
    ok(!ncz_opts_is_set(&o, "hdr") && !ncz_opts_is_set(&o, "bloom-mode") &&
       !ncz_opts_is_set(&o, "auto-exposure-mode") && !ncz_opts_is_set(&o, "grade"),
       "no post option is marked as set at the defaults");
    ncz_opts_free(&o);
}

static void test_channels(void) {
    char kf[] = "ncz-bh-post-XXXXXX";
    int fd = mkstemp(kf);
    ok(fd >= 0, "temp key file");
    if (fd < 0) return;
    dprintf(fd, "[blackhole]\nhdr=on\nbloom-mode=karis\nauto-exposure-mode=histogram\n"
                "grade=0.4\ntonemap=agx\n");
    close(fd);

    ncz_opts o;
    resolve(&o, kf, NULL, 0);
    check_eq(ncz_opts_get(&o, "hdr"), "on", "key file hdr=on is read");
    check_eq(ncz_opts_get(&o, "bloom-mode"), "karis", "key file bloom-mode=karis is read");
    check_eq(ncz_opts_get(&o, "auto-exposure-mode"), "histogram", "key file auto-exposure-mode is read");
    ok(fabs(ncz_opts_get_float(&o, "grade") - 0.4) < 1e-6, "key file grade is read");
    check_eq(ncz_opts_get(&o, "tonemap"), "agx", "key file tonemap=agx is read");
    ncz_opts_free(&o);

    setenv("NCZ_BLACKHOLE_HDR", "off", 1);
    setenv("NCZ_BLACKHOLE_GRADE", "0.25", 1);
    resolve(&o, kf, NULL, 0);
    check_eq(ncz_opts_get(&o, "hdr"), "off", "env beats the key file");
    ok(fabs(ncz_opts_get_float(&o, "grade") - 0.25) < 1e-6, "env grade beats the key file");
    ncz_opts_free(&o);

    {
        const char *a1[] = {"--hdr=on", "--bloom-mode=legacy", "--auto-exposure-mode=flight",
                            "--grade=0.1", "--tonemap=classic"};
        resolve(&o, kf, a1, 5);
        check_eq(ncz_opts_get(&o, "hdr"), "on", "CLI beats the environment");
        check_eq(ncz_opts_get(&o, "bloom-mode"), "legacy", "CLI bloom-mode is read");
        check_eq(ncz_opts_get(&o, "auto-exposure-mode"), "flight", "CLI auto-exposure-mode is read");
        ok(fabs(ncz_opts_get_float(&o, "grade") - 0.1) < 1e-6, "CLI grade is read");
        check_eq(ncz_opts_get(&o, "tonemap"), "classic", "CLI tonemap is read");
        ncz_opts_free(&o);
    }
    unsetenv("NCZ_BLACKHOLE_HDR");
    unsetenv("NCZ_BLACKHOLE_GRADE");
    unlink(kf);
}

/* The preset that turns the whole chain on ships next to the table. */
static int conf_value(const char *path, const char *key, char *out, size_t n) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    char line[1024];
    int found = 0;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, key, strlen(key)) && line[strlen(key)] == '=') {
            const char *v = line + strlen(key) + 1;
            while (*v == ' ' || *v == '\t') v++;
            size_t len = strcspn(v, "\r\n");
            if (len >= n) len = n - 1;
            memcpy(out, v, len);
            out[len] = 0;
            found = 1;
        }
    }
    fclose(f);
    return found;
}

static void test_cinematic_preset(const char *root) {
    char path[1024], v[128];
    snprintf(path, sizeof path, "%s/assets/screensaver-chooser/options/presets/blackhole/cinematic.conf", root);
    ok(conf_value(path, "hdr", v, sizeof v) == 1 && !strcmp(v, "on"), "cinematic preset turns hdr on");
    ok(conf_value(path, "bloom-mode", v, sizeof v) == 1 && !strcmp(v, "karis"), "cinematic preset selects karis bloom");
    ok(conf_value(path, "auto-exposure-mode", v, sizeof v) == 1 && !strcmp(v, "histogram"),
       "cinematic preset selects the histogram exposure");
    ok(conf_value(path, "tonemap", v, sizeof v) == 1 && !strcmp(v, "agx"), "cinematic preset selects agx");
    ok(conf_value(path, "grade", v, sizeof v) == 1 && atof(v) > 0., "cinematic preset sets a grade");
}

int main(int argc, char **argv) {
    const char *root = argc > 1 ? argv[1] : ".";
    test_table_rows();
    test_defaults_off();
    test_channels();
    test_cinematic_preset(root);
    if (fails) {
        printf("%d failure(s)\n", fails);
        return 1;
    }
    printf("cinematic post options: ok\n");
    return 0;
}
