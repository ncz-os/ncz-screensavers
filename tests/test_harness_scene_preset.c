/* SPDX-License-Identifier: Apache-2.0 */
/* A scene the user chose wins over a preset that would show another scene. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include "ncz_harness_cfg.h"
#include "ncz_options.h"
#include "test_fs_helpers.h"

static const ncz_opt_def OPTS[] = {
    {"preset", NCZ_OPT_STRING, "", 0, 0, "", "", NULL, "Preset", "d", "Look"},
    {"scene", NCZ_OPT_ENUM, "random", 0, 0, "single,binary,quasar,random", "", NULL, "Scene", "d", "Scene"},
    {"mass", NCZ_OPT_STRING, "auto", 0, 0, "", "", NULL, "Mass", "d", "Physics"},
};
const ncz_opt_def *ncz_hack_options(size_t *n, const char **prefix, const char **group) {
    *n = 3; *prefix = "NCZ_FXHACK_"; *group = "fxhack";
    return OPTS;
}

static char g_conf[1200];
static int fails;

static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    if (!f || fputs(text, f) == EOF) { perror(path); exit(2); }
    fclose(f);
}

static void expect(const char *conf, const char *arg1, const char *arg2, const char *scene, const char *preset, const char *mass) {
    char text[400];
    snprintf(text, sizeof text, "[fxhack]\n%s", conf);
    put(g_conf, text);
    char a1[80], a2[80], prog[] = "fxhack";
    char *argv[4] = { prog, NULL, NULL, NULL };
    int n = 1;
    if (arg1) { snprintf(a1, sizeof a1, "%s", arg1); argv[n++] = a1; }
    if (arg2) { snprintf(a2, sizeof a2, "%s", arg2); argv[n++] = a2; }
    int rc = ncz_harness_cfg_init(n, argv);
    const ncz_opts *o = ncz_harness_opts();
    const char *s = ncz_opts_get(o, "scene"), *p = ncz_opts_get(o, "preset"), *m = ncz_opts_get(o, "mass");
    if (rc != -1 || strcmp(s, scene) || strcmp(p, preset) || strcmp(m, mass)) {
        fprintf(stderr, "FAIL conf=[%s] args=%s %s: scene=%s preset=%s mass=%s, want %s/%s/%s\n",
                conf, arg1 ? arg1 : "", arg2 ? arg2 : "", s, p, m, scene, preset, mass);
        fails++;
    }
}

int main(void) {
    char dir[1100], p[1200];
    int frc = th_fixture_make("ncz_scenepre", dir, sizeof dir);
    if (frc > 0) { fprintf(stderr, "SKIP: no fixture root short enough\n"); return 0; }
    if (frc < 0) return 2;
    snprintf(p, sizeof p, "%s/ton.conf", dir);
    put(p, "[preset]\nname=T\nscene=not-this-section\n[fxhack]\nscene=quasar\nmass=6e10\n");
    snprintf(p, sizeof p, "%s/look.conf", dir);
    put(p, "[preset]\nname=L\n[fxhack]\nmass=7\n");
    snprintf(g_conf, sizeof g_conf, "%s/fxhack-user.conf", dir);
    setenv("NCZ_PRESET_DIR", dir, 1);
    setenv("NCZ_FXHACK_CONFIG", g_conf, 1);
    setenv("XDG_CONFIG_HOME", dir, 1);
    unsetenv("NCZ_FXHACK_SCENE"); unsetenv("NCZ_FXHACK_PRESET"); unsetenv("NCZ_FXHACK_MASS");

    expect("", NULL, NULL, "random", "", "auto");                               /* the default: random, no object */
    expect("preset=ton\n", NULL, NULL, "quasar", "ton", "6e10");                /* a preset alone sets its scene */
    expect("preset=ton\nscene=binary\n", NULL, NULL, "binary", "", "auto");     /* the reported case */
    expect("scene=random\npreset=ton\n", NULL, NULL, "random", "", "auto");
    expect("preset=ton\nscene=quasar\n", NULL, NULL, "quasar", "ton", "6e10");  /* they agree: both stay */
    expect("preset=look\nscene=binary\n", NULL, NULL, "binary", "look", "7");   /* a look sets no scene */
    expect("preset=ton\n", "--scene=single", NULL, "single", "", "auto");       /* asked for now beats stored */
    expect("scene=binary\n", "--preset=ton", NULL, "quasar", "ton", "6e10");
    expect("", "--scene=binary", "--preset=ton", "binary", "ton", "6e10");      /* both named on purpose */
    expect("preset=gone\nscene=binary\n", NULL, NULL, "binary", "gone", "auto");/* unknown preset: as before */
    th_rmtree(dir);
    return fails ? 1 : 0;
}
