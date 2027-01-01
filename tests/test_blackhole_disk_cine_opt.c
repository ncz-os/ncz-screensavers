/* SPDX-License-Identifier: Apache-2.0 */
/* test_blackhole_disk_cine_opt.c - the FB1640 cinematic-disk options:
 * disk-blackbody, disk-core, photon-ring-glow, disk-noise-mode and
 * disk-thickness-floor.
 *
 * All five default to the pre-option disk (off, single, 0). This test drives
 * the REAL option table (src/blackhole_opts.h) through the shared parser
 * (src/ncz_options.c) so the four channels the engine supports are exercised
 * together: default, key file, environment and command line, with the
 * documented precedence (CLI > env > file > preset > default).
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

static void check(int cond, const char *what, const char *got) {
    if (!cond) {
        printf("FAIL %s (got \"%s\")\n", what, got ? got : "(null)");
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

/* The table row itself: type, default, choices, group and env name. */
static void test_rows(void) {
    const ncz_opt_def *d = row("disk-blackbody");
    ok(d != NULL, "disk-blackbody is in the option table");
    if (d) {
        ok(d->type == NCZ_OPT_ENUM, "disk-blackbody is an enum");
        ok(!strcmp(d->def, "off"), "disk-blackbody defaults to off");
        ok(!strcmp(d->choices, "off,on"), "disk-blackbody choices are off,on");
        ok(d->group && !strcmp(d->group, "Style"), "disk-blackbody is in the Style group");
        ok(d->desc[0] != 0, "disk-blackbody has a description");
    }
    d = row("disk-core");
    ok(d && d->type == NCZ_OPT_FLOAT && !strcmp(d->def, "0") &&
       d->min == 0 && d->max == 2, "disk-core is a 0..2 float defaulting to 0");
    d = row("photon-ring-glow");
    ok(d && d->type == NCZ_OPT_FLOAT && !strcmp(d->def, "0") &&
       d->min == 0 && d->max == 2, "photon-ring-glow is a 0..2 float defaulting to 0");
    d = row("disk-noise-mode");
    ok(d && d->type == NCZ_OPT_ENUM && !strcmp(d->def, "single") &&
       !strcmp(d->choices, "single,dual"), "disk-noise-mode is single|dual, default single");
    d = row("disk-thickness-floor");
    ok(d && d->type == NCZ_OPT_FLOAT && !strcmp(d->def, "0") &&
       d->min == 0 && d->max == 2, "disk-thickness-floor is a 0..2 float defaulting to 0");
}

/* At the defaults the resolved values keep every shader branch off. */
static void test_defaults(void) {
    ncz_opts o;
    resolve(&o, NULL, NULL, 0);
    check(strcmp(ncz_opts_get(&o, "disk-blackbody"), "off") == 0,
          "blackbody defaults off", ncz_opts_get(&o, "disk-blackbody"));
    check(strcmp(ncz_opts_get(&o, "disk-noise-mode"), "single") == 0,
          "noise mode defaults to single", ncz_opts_get(&o, "disk-noise-mode"));
    ok(ncz_opts_get_float(&o, "disk-core") == 0 &&
       ncz_opts_get_float(&o, "photon-ring-glow") == 0 &&
       ncz_opts_get_float(&o, "disk-thickness-floor") == 0,
       "the three gains default to zero");
    ok(!ncz_opts_is_set(&o, "disk-blackbody") && !ncz_opts_is_set(&o, "disk-core"),
       "defaults are not marked as set");
    ncz_opts_free(&o);
}

static void test_channels(void) {
    char kf[] = "ncz-bh-diskcine-XXXXXX";
    int fd = mkstemp(kf);
    ok(fd >= 0, "temp key file");
    if (fd < 0) return;
    dprintf(fd, "[blackhole]\ndisk-blackbody=on\ndisk-core=0.75\n"
                "photon-ring-glow=0.5\ndisk-noise-mode=dual\n"
                "disk-thickness-floor=0.25\n");
    close(fd);

    ncz_opts o;
    resolve(&o, kf, NULL, 0);
    check(strcmp(ncz_opts_get(&o, "disk-blackbody"), "on") == 0,
          "blackhole.conf disk-blackbody=on is read", ncz_opts_get(&o, "disk-blackbody"));
    check(strcmp(ncz_opts_get(&o, "disk-noise-mode"), "dual") == 0,
          "blackhole.conf disk-noise-mode=dual is read", ncz_opts_get(&o, "disk-noise-mode"));
    ok(ncz_opts_get_float(&o, "disk-core") == 0.75f &&
       ncz_opts_get_float(&o, "photon-ring-glow") == 0.5f &&
       ncz_opts_get_float(&o, "disk-thickness-floor") == 0.25f,
       "the three gains are read from the key file");
    ncz_opts_free(&o);

    setenv("NCZ_BLACKHOLE_DISK_BLACKBODY", "off", 1);
    setenv("NCZ_BLACKHOLE_DISK_NOISE_MODE", "single", 1);
    setenv("NCZ_BLACKHOLE_DISK_CORE", "1.5", 1);
    resolve(&o, kf, NULL, 0);
    check(strcmp(ncz_opts_get(&o, "disk-blackbody"), "off") == 0 &&
          strcmp(ncz_opts_get(&o, "disk-noise-mode"), "single") == 0,
          "environment beats the key file", ncz_opts_get(&o, "disk-blackbody"));
    ok(ncz_opts_get_float(&o, "disk-core") == 1.5f, "env disk-core=1.5 wins over the file");
    ncz_opts_free(&o);

    {
        const char *a[] = {"--disk-blackbody=on", "--disk-noise-mode=dual",
                           "--disk-core=0.2", "--photon-ring-glow=2",
                           "--disk-thickness-floor=1"};
        resolve(&o, kf, a, 5);
        check(strcmp(ncz_opts_get(&o, "disk-blackbody"), "on") == 0,
              "command line beats the environment", ncz_opts_get(&o, "disk-blackbody"));
        check(strcmp(ncz_opts_get(&o, "disk-noise-mode"), "dual") == 0,
              "command line noise mode", ncz_opts_get(&o, "disk-noise-mode"));
        check(ncz_opts_get_float(&o, "disk-core") == 0.2,
              "command line disk-core is read", ncz_opts_get(&o, "disk-core"));
        check(ncz_opts_get_float(&o, "photon-ring-glow") == 2.f,
              "command line photon-ring-glow is read", ncz_opts_get(&o, "photon-ring-glow"));
        check(ncz_opts_get_float(&o, "disk-thickness-floor") == 1.f,
              "command line disk-thickness-floor is read",
              ncz_opts_get(&o, "disk-thickness-floor"));
        ncz_opts_free(&o);
    }
    unsetenv("NCZ_BLACKHOLE_DISK_BLACKBODY");
    unsetenv("NCZ_BLACKHOLE_DISK_NOISE_MODE");
    unsetenv("NCZ_BLACKHOLE_DISK_CORE");
    unlink(kf);
}

/* The bundled preset turns the whole chain on together. */
static int conf_value(const char *path, const char *key, char *out, size_t n) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char line[512];
    int found = 0;
    while (fgets(line, sizeof line, f)) {
        size_t k = strlen(key);
        if (!strncmp(line, key, k) && line[k] == '=') {
            const char *v = line + k + 1;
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

static void test_preset(const char *root) {
    char path[1024], value[64];
    snprintf(path, sizeof path,
             "%s/assets/screensaver-chooser/options/presets/blackhole/cinematic-disk.conf", root);
    ok(conf_value(path, "disk-blackbody", value, sizeof value) &&
       !strcmp(value, "on"), "cinematic-disk preset turns the blackbody on");
    ok(conf_value(path, "disk-noise-mode", value, sizeof value) &&
       !strcmp(value, "dual"), "cinematic-disk preset selects dual noise");
    ok(conf_value(path, "disk-core", value, sizeof value) && strcmp(value, "0") != 0,
       "cinematic-disk preset raises the core");
}

int main(int argc, char **argv) {
    test_rows();
    test_defaults();
    test_channels();
    test_preset(argc > 1 ? argv[1] : ".");
    if (fails) {
        printf("%d failure(s)\n", fails);
        return 1;
    }
    printf("blackhole disk cine options: ok\n");
    return 0;
}
