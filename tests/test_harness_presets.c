/* SPDX-License-Identifier: Apache-2.0 */
/* --list-presets must list every preset in the search dirs (it used to stop
 * at 64) with the first directory winning a duplicated id. */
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
#include <fcntl.h>
#include <sys/stat.h>
#include "ncz_harness_cfg.h"
#include "ncz_options.h"
#include "test_fs_helpers.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static const ncz_opt_def OPTS[] = {
    {"preset", NCZ_OPT_STRING, "", 0, 0, "", "", "NCZ_FXHACK_PRESET", "Preset", "d", "Look"},
};
const ncz_opt_def *ncz_hack_options(size_t *n, const char **prefix, const char **group) {
    *n = 1; *prefix = "NCZ_FXHACK_"; *group = "fxhack";
    return OPTS;
}

static void *failing_calloc(size_t n, size_t sz) { (void)n; (void)sz; return NULL; }
/* Option-array allocation accounting: the k-th calloc fails, every other call
 * is counted so a leaked partial table shows as outstanding > 0. */
static int opt_calls, opt_fail_at, opt_live;
static void *counting_calloc(size_t n, size_t sz) {
    if (++opt_calls == opt_fail_at) return NULL;
    void *p = calloc(n, sz);
    if (p) opt_live++;
    return p;
}
static void counting_free(void *p) { if (p) opt_live--; free(p); }
static int fail_after, alloc_calls;
static void *flaky_realloc(void *p, size_t n) {
    if (++alloc_calls > fail_after) return NULL;
    return realloc(p, n);
}

#define N 220
int main(void) {
    /* Fixture root: an absolute TMPDIR, or the absolute cwd when it is unset. */
    char dir[1100];
    int frc = th_fixture_make("ncz_listpre", dir, sizeof dir);
    if (frc > 0) { fprintf(stderr, "SKIP: no fixture root short enough\n"); return 0; }
    if (frc < 0) return 2;
    th_env_save keep_dir, keep_xdg;
    th_env_keep(&keep_dir, "NCZ_PRESET_DIR");
    th_env_keep(&keep_xdg, "XDG_DATA_HOME");
    for (int i = 0; i < N; i++) {
        char p[1200];
        snprintf(p, sizeof p, "%s/p-%03d.conf", dir, i);
        FILE *f = fopen(p, "w");
        if (!f) { th_rmtree(dir); th_env_restore(&keep_dir, "NCZ_PRESET_DIR"); th_env_restore(&keep_xdg, "XDG_DATA_HOME"); return 2; }
        fprintf(f, "[preset]\nname=Name %d\naccuracy=a\ndescription=d\n", i);
        fclose(f);
    }
    char out[1200];
    snprintf(out, sizeof out, "%s/out.txt", dir);
    setenv("NCZ_PRESET_DIR", dir, 1);
    fflush(stdout);
    int saved = dup(1);
    int fd = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    dup2(fd, 1); close(fd);
    char *argv[] = {"fxhack", "--list-presets", NULL};
    int rc = ncz_harness_cfg_init(2, argv);
    fflush(stdout);
    dup2(saved, 1); close(saved);
    CHECK(rc == 0);
    static char seen[N];
    int lines = 0;
    FILE *f = fopen(out, "r");
    char line[900];
    while (f && fgets(line, sizeof line, f)) {
        int i;
        if (sscanf(line, "p-%d\t", &i) == 1 && i >= 0 && i < N) { CHECK(!seen[i]); seen[i] = 1; lines++; }
    }
    if (f) fclose(f);
    CHECK(lines == N);
    for (int i = 0; i < N; i++) CHECK(seen[i]);
    /* Allocation failure while listing is an error exit, never a short list
     * reported as success; a 64-character id is not a preset id. */
    {
        char longid[80];
        memset(longid, 'z', 64); longid[64] = 0;
        char p[1300];
        snprintf(p, sizeof p, "%s/%s.conf", dir, longid);
        FILE *lf = fopen(p, "w");
        if (lf) { fputs("[preset]\nname=Long\n", lf); fclose(lf); }
        for (int k = 0; k < 2; k++) {
            alloc_calls = 0; fail_after = k;
            ncz_harness_cfg_realloc_hook = flaky_realloc;
            int saved2 = dup(1), saved_err = dup(2);
            int fd2 = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0600);
            dup2(fd2, 1); dup2(fd2, 2); close(fd2);
            rc = ncz_harness_cfg_init(2, argv);
            fflush(stdout); fflush(stderr);
            dup2(saved2, 1); dup2(saved_err, 2); close(saved2); close(saved_err);
            ncz_harness_cfg_realloc_hook = NULL;
            CHECK(rc != 0);
            FILE *lg = fopen(out, "r");
            int saw_long = 0, saw_oom = 0;
            while (lg && fgets(line, sizeof line, lg)) {
                if (strstr(line, longid)) saw_long = 1;
                if (strstr(line, "out of memory")) saw_oom = 1;
            }
            if (lg) fclose(lg);
            CHECK(saw_oom);
            CHECK(!saw_long);
        }
        /* and no failure: still exit 0, long id still absent */
        fflush(stdout);
        int saved3 = dup(1);
        int fd3 = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        dup2(fd3, 1); close(fd3);
        rc = ncz_harness_cfg_init(2, argv);
        fflush(stdout);
        dup2(saved3, 1); close(saved3);
        CHECK(rc == 0);
        FILE *lg = fopen(out, "r");
        int saw_long = 0;
        while (lg && fgets(line, sizeof line, lg)) if (strstr(line, longid)) saw_long = 1;
        if (lg) fclose(lg);
        CHECK(!saw_long);
    }
    /* Round 3: a shipped directory that exists but cannot be opened is an
     * error exit, never an empty list reported as success. An absent one is
     * still skipped. */
    if (geteuid() != 0) {
        char *argv2[] = {"fxhack", "--list-presets", NULL};
        fflush(stdout);
        int saved4 = dup(1), saved4e = dup(2);
        int fd4 = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        chmod(dir, 0);
        dup2(fd4, 1); dup2(fd4, 2); close(fd4);
        rc = ncz_harness_cfg_init(2, argv2);
        fflush(stdout); fflush(stderr);
        dup2(saved4, 1); dup2(saved4e, 2); close(saved4); close(saved4e);
        chmod(dir, 0700);
        CHECK(rc > 0);
    }
    {
        char missing[1200];
        snprintf(missing, sizeof missing, "%s/absent", dir);
        setenv("NCZ_PRESET_DIR", missing, 1);
        fflush(stdout);
        int saved5 = dup(1);
        char out2[1200];
        snprintf(out2, sizeof out2, "%s/out2.txt", dir);
        int fd5 = open(out2, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        dup2(fd5, 1); close(fd5);
        rc = ncz_harness_cfg_init(2, argv);
        fflush(stdout);
        dup2(saved5, 1); close(saved5);
        CHECK(rc == 0);
        setenv("NCZ_PRESET_DIR", dir, 1);
    }
    /* Round 3: allocation failure while building the option table is a
     * positive exit code; -1 alone means "continue and render". */
    {
        char *argv3[] = {"fxhack", NULL};
        ncz_harness_cfg_calloc_hook = failing_calloc;
        int saved6e = dup(2);
        int fd6 = open("/dev/null", O_WRONLY);
        dup2(fd6, 2); close(fd6);
        rc = ncz_harness_cfg_init(1, argv3);
        dup2(saved6e, 2); close(saved6e);
        ncz_harness_cfg_calloc_hook = NULL;
        CHECK(rc > 0);
    }
    /* ncz_opts_init failing after a partial allocation must release what it
     * took: fail each of the three arrays in turn, nothing stays live. */
    for (int k = 1; k <= 3; k++) {
        char *argv4[] = {"fxhack", NULL};
        opt_calls = 0; opt_live = 0; opt_fail_at = k;
        ncz_opts_calloc_hook = counting_calloc;
        ncz_opts_free_hook = counting_free;
        int saved7e = dup(2);
        int fd7 = open("/dev/null", O_WRONLY);
        dup2(fd7, 2); close(fd7);
        rc = ncz_harness_cfg_init(1, argv4);
        dup2(saved7e, 2); close(saved7e);
        ncz_opts_calloc_hook = NULL;
        ncz_opts_free_hook = NULL;
        CHECK(rc > 0);
        CHECK(opt_calls >= k);
        CHECK(opt_live == 0);
    }
    int rm = th_rmtree(dir);
    {
        char *od = keep_dir.val ? strdup(keep_dir.val) : NULL, *ox = keep_xdg.val ? strdup(keep_xdg.val) : NULL;
        int wd = keep_dir.was_set, wx = keep_xdg.was_set;
        th_env_restore(&keep_dir, "NCZ_PRESET_DIR");
        th_env_restore(&keep_xdg, "XDG_DATA_HOME");
        const char *d = getenv("NCZ_PRESET_DIR"), *x = getenv("XDG_DATA_HOME");
        CHECK((d != NULL) == wd && (!d || !strcmp(d, od)));
        CHECK((x != NULL) == wx && (!x || !strcmp(x, ox)));
        free(od); free(ox);
    }
    if (rm != 0) return 2;
    if (fails) return 1;
    printf("harness presets: all %d listed\n", N);
    return 0;
}
