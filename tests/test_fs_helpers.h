/* SPDX-License-Identifier: Apache-2.0 */
/* Fixture directory helpers for the C tests: no shell, so a TMPDIR holding an
 * apostrophe, space or other shell metacharacter cannot break or redirect
 * setup and cleanup. */
#ifndef NCZ_TEST_FS_HELPERS_H
#define NCZ_TEST_FS_HELPERS_H
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Longest fixture directory the tests create. The catalogue and the harness
 * keep search directories in 512-byte buffers (511 usable), and the tests
 * append up to ~40 bytes of subdirectories (xdg/ncz-screensavers/presets/<grp>),
 * so a longer fixture would be silently truncated by the code under test. */
#define TH_FIXTURE_MAX 400

/* Resolve `path` to an absolute canonical path with realpath(path, NULL) (no
 * fixed-size destination) and make "<root>/<tag>-XXXXXX" into out.
 * Returns 0 ok, 1 when the root does not fit, -1 on error. */
static inline int th_fixture_try(const char *path, const char *tag, char *out, size_t sz) {
    char *root = realpath(path, NULL);
    if (!root) return -1;
    size_t need = strlen(root) + 1 + strlen(tag) + 7;
    int rc;
    if (need > TH_FIXTURE_MAX || need >= sz) rc = 1;
    else {
        snprintf(out, sz, "%s/%s-XXXXXX", root, tag);
        rc = mkdtemp(out) ? 0 : -1;
    }
    free(root);
    return rc;
}

/* Fixture dir under an absolute TMPDIR, falling back to the current directory
 * when TMPDIR is unset or too long for the code under test. 0 ok; 1 = nothing
 * short enough (caller reports a skip); -1 error. */
static inline int th_fixture_make(const char *tag, char *out, size_t sz) {
    const char *work = getenv("TMPDIR");
    if (work && *work) {
        int rc = th_fixture_try(work, tag, out, sz);
        if (rc <= 0) return rc;
        fprintf(stderr, "note: TMPDIR too long for the catalogue buffers, using cwd\n");
    }
    return th_fixture_try(".", tag, out, sz);
}

/* Snapshot and restore of an environment variable the fixture changes. */
typedef struct { char *val; int was_set; } th_env_save;
static inline void th_env_keep(th_env_save *s, const char *name) {
    const char *v = getenv(name);
    s->was_set = v != NULL;
    s->val = v ? strdup(v) : NULL;
}
static inline void th_env_restore(th_env_save *s, const char *name) {
    if (s->was_set && s->val) setenv(name, s->val, 1); else unsetenv(name);
    free(s->val); s->val = NULL;
}

/* mkdir -p: 0 on success. */
static inline int th_mkdir_p(const char *path) {
    char buf[1024];
    size_t n = strlen(path);
    if (n == 0 || n >= sizeof buf) return -1;
    memcpy(buf, path, n + 1);
    for (size_t i = 1; i < n; i++) {
        if (buf[i] != '/') continue;
        buf[i] = 0;
        if (mkdir(buf, 0700) != 0 && errno != EEXIST) return -1;
        buf[i] = '/';
    }
    return (mkdir(buf, 0700) != 0 && errno != EEXIST) ? -1 : 0;
}

/* rm -rf of a tree the test created: lstat, never follows symlinks. 0 on success. */
static inline int th_rmtree(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode)) return unlink(path);
    chmod(path, 0700);
    DIR *d = opendir(path);
    if (!d) return -1;
    int rc = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char child[1400];
        if ((size_t)snprintf(child, sizeof child, "%s/%s", path, e->d_name) >= sizeof child) { rc = -1; continue; }
        if (th_rmtree(child) != 0) rc = -1;
    }
    closedir(d);
    return rmdir(path) == 0 ? rc : -1;
}
#endif
