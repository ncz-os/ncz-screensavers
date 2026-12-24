/* SPDX-License-Identifier: Apache-2.0 */
/* test_blackhole_telemetry_opt.c - the `telemetry` option (Black Hole corner
 * overlay): parsing, default and preset wiring.
 *
 * The overlay is off by default and on in the cygnus and enhanced presets.
 * The option table (src/blackhole_opts.h) is the single source of truth for
 * the engine; this test drives the REAL table through the shared option
 * parser (src/ncz_options.c) on a temporary tree so the four channels the
 * engine supports are all exercised: default, key file, environment and
 * command line, with the documented precedence (CLI > env > file > preset >
 * default).
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ncz_options.h"
#include "blackhole_opts.h"
#include "blackhole_thermal.h"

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
 * precedence order (file < environment < command line). The environment is
 * the REAL one, so the test sets and clears NCZ_BLACKHOLE_TELEMETRY itself. */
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

static void test_table_row(void) {
    const ncz_opt_def *d = row("telemetry");
    ok(d != NULL, "telemetry is in the option table");
    if (!d) return;
    ok(d->type == NCZ_OPT_BOOL, "telemetry is a boolean");
    ok(!strcmp(d->def, "true"), "telemetry defaults to true");
    ok(!strcmp(d->label, "Readouts"), "telemetry has a label");
    ok(d->desc[0] != 0, "telemetry has a description");
    /* The shared prefix and the underscore form give the env name. */
}

static void test_default_on(void) {
    ncz_opts o;
    resolve(&o, NULL, NULL, 0);
    check(ncz_opts_get_bool(&o, "telemetry"), "default is on (four corners with default settings)", ncz_opts_get(&o, "telemetry"));
    ok(!ncz_opts_is_set(&o, "telemetry"), "default is not marked as set");
    ok(ncz_opts_get_float(&o,"spin")==0 && bh_disk_edge(ncz_opts_get_float(&o,"spin"),-1)==3.f,
       "default spin preserves the Schwarzschild uniforms");
    ok(!ncz_opts_get_bool(&o,"adapt") && !ncz_opts_get_bool(&o,"synchrotron") &&
       !ncz_opts_get_bool(&o,"light-travel-time") && ncz_opts_get_float(&o,"shutter")==0 &&
       ncz_opts_get_float(&o,"disk-shear")==0 && ncz_opts_get_float(&o,"hardening")==1,
       "new effects are neutral by default");
    ncz_opts_free(&o);
    const char *argv[]={"--spin=0","--spin-direction=retrograde"};
    resolve(&o,NULL,argv,2);
    ok(ncz_opts_is_set(&o,"spin") && ncz_opts_get_float(&o,"spin")==0 &&
       bh_disk_edge(ncz_opts_get_float(&o,"spin"),-1)==3.f,"explicit zero spin uploads the original edge");
    ncz_opts_free(&o);
}

/* The scale reference has its own switch, on by default, read from every channel. */
static void test_scale_reference(void) {
    const ncz_opt_def *d = row("scale-reference");
    ok(d && d->type == NCZ_OPT_BOOL && !strcmp(d->def, "true"), "scale-reference is a boolean, on by default");
    ok(d && !strcmp(d->group, "Overlay"), "scale-reference is listed with the overlay settings");
    char kf[] = "ncz-bh-scale-XXXXXX";
    int fd = mkstemp(kf);
    ok(fd >= 0, "temp key file");
    if (fd < 0) return;
    dprintf(fd, "[blackhole]\nscale-reference=false\n");
    close(fd);
    ncz_opts o;
    resolve(&o, kf, NULL, 0);
    ok(!ncz_opts_get_bool(&o, "scale-reference"), "blackhole.conf scale-reference=false is read");
    ok(ncz_opts_get_bool(&o, "telemetry"), "and leaves the readouts on");
    ncz_opts_free(&o);
    setenv("NCZ_BLACKHOLE_SCALE_REFERENCE", "true", 1);
    resolve(&o, kf, NULL, 0);
    ok(ncz_opts_get_bool(&o, "scale-reference"), "the environment wins over the file");
    ncz_opts_free(&o);
    const char *a[] = {"--no-scale-reference"};
    resolve(&o, NULL, a, 1);
    ok(!ncz_opts_get_bool(&o, "scale-reference"), "the command line wins over the environment");
    ncz_opts_free(&o);
    unsetenv("NCZ_BLACKHOLE_SCALE_REFERENCE");
    unlink(kf);
}

static void test_channels(void) {
    char kf[] = "ncz-bh-telemetry-XXXXXX";
    int fd = mkstemp(kf);
    ok(fd >= 0, "temp key file");
    if (fd < 0) return;
    dprintf(fd, "[blackhole]\ntelemetry=true\n");
    close(fd);

    ncz_opts o;
    /* key file */
    resolve(&o, kf, NULL, 0);
    check(ncz_opts_get_bool(&o, "telemetry"), "blackhole.conf telemetry=true is read",
          ncz_opts_get(&o, "telemetry"));
    ncz_opts_free(&o);

    /* environment beats the file */
    setenv("NCZ_BLACKHOLE_TELEMETRY", "false", 1);
    resolve(&o, kf, NULL, 0);
    check(!ncz_opts_get_bool(&o, "telemetry"), "env NCZ_BLACKHOLE_TELEMETRY=false wins over the file",
          ncz_opts_get(&o, "telemetry"));
    ncz_opts_free(&o);

    /* command line beats the environment: bare --telemetry and --no-telemetry */
    {
        const char *a1[] = {"--telemetry"};
        resolve(&o, kf, a1, 1);
        check(ncz_opts_get_bool(&o, "telemetry"), "--telemetry turns it on", ncz_opts_get(&o, "telemetry"));
        ncz_opts_free(&o);
        const char *a2[] = {"--no-telemetry"};
        setenv("NCZ_BLACKHOLE_TELEMETRY", "true", 1);
        resolve(&o, kf, a2, 1);
        check(!ncz_opts_get_bool(&o, "telemetry"), "--no-telemetry turns it off",
              ncz_opts_get(&o, "telemetry"));
        ncz_opts_free(&o);
        const char *a3[] = {"--telemetry=true"};
        resolve(&o, NULL, a3, 1);
        check(ncz_opts_get_bool(&o, "telemetry"), "--telemetry=true is read", ncz_opts_get(&o, "telemetry"));
        ncz_opts_free(&o);
    }
    unsetenv("NCZ_BLACKHOLE_TELEMETRY");
    unlink(kf);
}

/* The presets that turn the overlay on ship as .conf files next to the table. */
static int conf_has(const char *path, const char *key) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    char line[512];
    int found = 0;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, key, strlen(key)) && line[strlen(key)] == '=') {
            const char *v = line + strlen(key) + 1;
            while (*v == ' ' || *v == '\t') v++;
            if (!strncmp(v, "true", 4)) found = 1;
        }
    }
    fclose(f);
    return found;
}

static void test_presets(const char *root) {
    char p1[1024], p2[1024];
    snprintf(p1, sizeof p1, "%s/assets/screensaver-chooser/options/presets/blackhole/cygnus.conf", root);
    snprintf(p2, sizeof p2, "%s/assets/screensaver-chooser/options/presets/blackhole/enhanced.conf", root);
    ok(conf_has(p1, "telemetry") == 1, "cygnus preset turns telemetry on");
    ok(conf_has(p2, "telemetry") == 1, "enhanced preset turns telemetry on");
}

/* The `telemetry-contrast` option: automatic per-corner ink, default on.
 * Same four channels as `telemetry` (default, key file, env, CLI). */
static void test_contrast_row(void) {
    const ncz_opt_def *d = row("telemetry-contrast");
    ok(d != NULL, "telemetry-contrast is in the option table");
    if (!d) return;
    ok(d->type == NCZ_OPT_BOOL, "telemetry-contrast is a boolean");
    ok(!strcmp(d->def, "true"), "telemetry-contrast defaults to true");
    ok(strstr(d->label, "contrast") != NULL || strstr(d->label, "Contrast") != NULL,
       "telemetry-contrast has a label");
    ok(d->desc[0] != 0, "telemetry-contrast has a description");
    ok(d->group && !strcmp(d->group, "Overlay"), "telemetry-contrast is in the Overlay group");
}

static void test_contrast_channels(void) {
    ncz_opts o;
    /* default on */
    resolve(&o, NULL, NULL, 0);
    check(ncz_opts_get_bool(&o, "telemetry-contrast"), "contrast defaults on",
          ncz_opts_get(&o, "telemetry-contrast"));
    ncz_opts_free(&o);
    /* CLI off: --no-telemetry-contrast and --telemetry-contrast=false win */
    {
        const char *a1[] = {"--no-telemetry-contrast"};
        resolve(&o, NULL, a1, 1);
        check(!ncz_opts_get_bool(&o, "telemetry-contrast"), "--no-telemetry-contrast turns it off",
              ncz_opts_get(&o, "telemetry-contrast"));
        ncz_opts_free(&o);
        const char *a2[] = {"--telemetry-contrast=false"};
        resolve(&o, NULL, a2, 1);
        check(!ncz_opts_get_bool(&o, "telemetry-contrast"), "--telemetry-contrast=false is read",
              ncz_opts_get(&o, "telemetry-contrast"));
        ncz_opts_free(&o);
    }
    /* environment off, CLI back on */
    setenv("NCZ_BLACKHOLE_TELEMETRY_CONTRAST", "false", 1);
    resolve(&o, NULL, NULL, 0);
    check(!ncz_opts_get_bool(&o, "telemetry-contrast"), "env NCZ_BLACKHOLE_TELEMETRY_CONTRAST=false wins",
          ncz_opts_get(&o, "telemetry-contrast"));
    ncz_opts_free(&o);
    {
        const char *a[] = {"--telemetry-contrast"};
        resolve(&o, NULL, a, 1);
        check(ncz_opts_get_bool(&o, "telemetry-contrast"), "--telemetry-contrast beats the env off",
              ncz_opts_get(&o, "telemetry-contrast"));
        ncz_opts_free(&o);
    }
    unsetenv("NCZ_BLACKHOLE_TELEMETRY_CONTRAST");
}

static void test_font(void) {
    ncz_opts o;
    unsetenv("NCZ_BLACKHOLE_TELEMETRY_FONT");
    resolve(&o,NULL,NULL,0);
    ok(!strcmp(ncz_opts_get(&o,"telemetry-font"),"hud"),"default HUD font");
    ncz_opts_free(&o);
    setenv("NCZ_BLACKHOLE_TELEMETRY_FONT","classic",1);
    resolve(&o,NULL,NULL,0);
    ok(!strcmp(ncz_opts_get(&o,"telemetry-font"),"classic"),"classic font via env");
    ncz_opts_free(&o);
    const char *args[]={"--telemetry-font=hud"};
    resolve(&o,NULL,args,1);
    ok(!strcmp(ncz_opts_get(&o,"telemetry-font"),"hud"),"font CLI overrides env");
    ncz_opts_free(&o);
    unsetenv("NCZ_BLACKHOLE_TELEMETRY_FONT");
}

int main(int argc, char **argv) {
    test_font();
    test_table_row();
    test_contrast_row();
    test_default_on();
    test_channels();
    test_scale_reference();
    test_contrast_channels();
    if (argc > 1) test_presets(argv[1]);
    if (fails) {
        printf("%d telemetry option test(s) failed\n", fails);
        return 1;
    }
    printf("blackhole telemetry option ok\n");
    return 0;
}
