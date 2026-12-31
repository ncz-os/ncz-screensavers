/* SPDX-License-Identifier: Apache-2.0 */
/* SDL branch of ncz_preset_open: only a missing path or a non-directory
 * component is skipped; an unreadable or overlong path is a failure. Built
 * with -DNCZ_SDL against SDL3 (POSIX hosts):
 *   cc -std=c11 -D_XOPEN_SOURCE=700 -DNCZ_SDL=1 -Isrc -Itests -I/opt/homebrew/include \
 *      tests/test_preset_io_sdl.c -L/opt/homebrew/lib -lSDL3 */
#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "ncz_preset_io.h"
#include "test_fs_helpers.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main(void) {
    char base[1100], p[1300];
    int frc = th_fixture_make("ncz_presetio", base, sizeof base);
    if (frc > 0) { fprintf(stderr, "SKIP: no fixture root short enough\n"); return 0; }
    if (frc < 0) return 2;
    ncz_preset_dir d = NULL;

    snprintf(p, sizeof p, "%s/ok", base);
    mkdir(p, 0700);
    FILE *f = fopen((snprintf(p, sizeof p, "%s/ok/a.conf", base), p), "w");
    if (f) fclose(f);
    snprintf(p, sizeof p, "%s/ok", base);
    CHECK(ncz_preset_open(p, &d) == 0 && d && d[0]);
    if (d) ncz_preset_close(d);

    snprintf(p, sizeof p, "%s/missing", base);
    CHECK(ncz_preset_open(p, &d) == 1);

    snprintf(p, sizeof p, "%s/afile", base);
    f = fopen(p, "w"); if (f) fclose(f);
    CHECK(ncz_preset_open(p, &d) == 1);          /* regular file used as directory */
    snprintf(p, sizeof p, "%s/afile/sub", base);
    CHECK(ncz_preset_open(p, &d) == 1);          /* non-directory component */

    if (geteuid() != 0) {
        snprintf(p, sizeof p, "%s/locked", base);
        mkdir(p, 0700);
        chmod(p, 0);
        CHECK(ncz_preset_open(p, &d) == -1);     /* exists, cannot be listed */
        chmod(p, 0700);
    }

    char *longp = malloc(strlen(base) + 6000);
    if (longp) {
        strcpy(longp, base); strcat(longp, "/");
        memset(longp + strlen(longp), 'x', 5000); longp[strlen(base) + 1 + 5000] = 0;
        CHECK(ncz_preset_open(longp, &d) == -1); /* overlong: a failure, not a skip */
        free(longp);
    }
    if (th_rmtree(base) != 0) fails++;
    if (fails) return 1;
    puts("preset io sdl: ok");
    return 0;
}
