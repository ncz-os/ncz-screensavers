/* SPDX-License-Identifier: Apache-2.0 */
/* The background build's queue, retry rule, single instance and time limit.
 * No GPU. POSIX only: it forks. */
#define _GNU_SOURCE
#include "../src/bh_bg_build.h"
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char dir[256], program[320], side[400];
static int built, result;
static const char *with(const char *suffix)
{
    snprintf(side, sizeof side, "%s%s", program, suffix);
    return side;
}
static int fake_build(const char *path, const char *vs, const char *fs)
{
    assert(!strcmp(path, program) && !strcmp(vs, "vertex\n") && !strcmp(fs, "fragment"));
    built++;
    if (!result) assert(bbg_write(path, "x", 1));
    return result;
}
/* A second builder while the first holds the lock must do nothing. */
static int nested_build(const char *path, const char *vs, const char *fs)
{
    int before = built;
    pid_t p = fork();
    assert(p >= 0);
    if (!p) {
        bbg_run(program, fake_build);
        _exit(built == before ? 0 : 1);
    }
    int status;
    assert(waitpid(p, &status, 0) == p && WIFEXITED(status) && !WEXITSTATUS(status));
    return fake_build(path, vs, fs);
}
static int marked_endless_build(const char *path, const char *vs, const char *fs)
{
    char mark[400], pid[32];
    (void)vs, (void)fs;
    snprintf(mark, sizeof mark, "%s.building", path);
    int n = snprintf(pid, sizeof pid, "%ld %ld", (long)getpid(), (long)getsid(0));
    assert(bbg_write(mark, pid, (size_t)n));
    for (;;) pause();
    return 0;
}
static int endless_build(const char *path, const char *vs, const char *fs)
{
    (void)path, (void)vs, (void)fs;
    for (;;) pause();
    return 0;
}

int main(void)
{
    /* Started as the builder by bbg_request below: a compile that never returns. */
    if (getenv("NCZ_BH_BUILDER")) {
        snprintf(program, sizeof program, "%s", getenv("NCZ_BH_BUILD_TEST_PROGRAM"));
        bbg_run(program, marked_endless_build);
        return 0;
    }
    /* A quiet machine, whatever this one is doing. */
    setenv("NCZ_BH_BUILD_BUSY", "1", 1);
    assert(bbg_busy());
    setenv("NCZ_BH_BUILD_BUSY", "0", 1);
    assert(!bbg_busy());
    /* A caller that wants only the text passes no size. */
    char note[256];
    snprintf(note, sizeof note, "test-bbg-note-%ld.txt", (long)getpid());
    assert(bbg_write(note, "12.5\n", 5));
    unsigned char *text = bbg_read(note, NULL);
    assert(text && !strcmp((char *)text, "12.5\n"));
    free(text);
    bbg_remove(note);
    assert(bbg_may_try(0, 0, 100) && bbg_may_try(BBG_TRIES - 1, 100, 100));
    assert(!bbg_may_try(BBG_TRIES, 100, 100 + BBG_COOL_S - 1));
    assert(bbg_may_try(BBG_TRIES, 100, 100 + BBG_COOL_S));

    unsetenv("NCZ_BLACKHOLE_BACKGROUND");
    assert(bbg_enabled());
    setenv("NCZ_BLACKHOLE_BACKGROUND", "off", 1);
    assert(!bbg_enabled());

    snprintf(dir, sizeof dir, "%s/bbg-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : ".");
    assert(mkdtemp(dir));
    snprintf(program, sizeof program, "%s/prog-1.bin", dir);

    /* Built once: program written, job and attempt count gone. */
    assert(bbg_queue(program, "vertex\n", "fragment") && bbg_exists(with(".job")));
    bbg_run(program, nested_build);
    assert(built == 1 && bbg_exists(program));
    assert(!bbg_exists(with(".job")) && !bbg_exists(with(".tries")));

    /* A job that is another graphics path's is dropped, not counted against it. */
    bbg_remove(program);
    result = BBG_OTHER_GPU;
    assert(bbg_queue(program, "vertex\n", "fragment"));
    bbg_run(program, fake_build);
    assert(built == 2 && !bbg_exists(with(".tries")) && !bbg_exists(with(".job")) && !bbg_exists(program));
    built = 1;

    /* A program that cannot be built is not tried again for a while. */
    bbg_remove(program);
    result = -1;
    assert(bbg_queue(program, "vertex\n", "fragment"));
    bbg_run(program, fake_build);
    assert(built == 2 && bbg_exists(with(".tries")) && !bbg_exists(with(".job")));
    assert(bbg_queue(program, "vertex\n", "fragment"));
    bbg_run(program, fake_build);
    assert(built == 2 && !bbg_exists(with(".job")));
    assert(bbg_request(program, "vertex\n", "fragment") == 1 && !bbg_exists(with(".job")));
    bbg_remove(with(".tries"));

    /* The time limit ends the builder, and that was an attempt. */
    setenv("NCZ_BH_BUILD_TIMEOUT", "1", 1);
    for (int i = 0; i < BBG_TRIES; i++) {
        assert(bbg_queue(program, "vertex\n", "fragment"));
        pid_t p = fork();
        assert(p >= 0);
        if (!p) {
            bbg_run(program, endless_build);
            _exit(0);
        }
        int status;
        assert(waitpid(p, &status, 0) == p && WIFSIGNALED(status) && WTERMSIG(status) == SIGALRM);
    }
    assert(bbg_request(program, "vertex\n", "fragment") == 1);

    /* The lock went with the dead builder. */
    bbg_remove(with(".tries"));
    result = 0;
    bbg_run(program, fake_build);
    assert(built == 3);

    /* The saver's side returns at once although the compile never does, and the
     * builder is in a session of its own, so ending the saver does not end it. */
    bbg_remove(program);
    setenv("NCZ_BH_BUILD_TEST_PROGRAM", program, 1);
    setenv("NCZ_BH_BUILD_TIMEOUT", "3", 1);
    setenv("NCZ_BH_BUILD_BUSY", "0", 1); /* a loaded host must not hold the builder */
    unsetenv("NCZ_BLACKHOLE_BACKGROUND");
    time_t begun = time(NULL);
    assert(bbg_request(program, "vertex\n", "fragment") == 1);
    assert(time(NULL) - begun <= 1);
    for (int i = 0; i < 100 && !bbg_exists(with(".building")); i++) usleep(50000);
    size_t size = 0;
    char *mark = (char *)bbg_read(with(".building"), &size);
    long pid = 0, session = 0;
    assert(mark && sscanf(mark, "%ld %ld", &pid, &session) == 2 && session != (long)getsid(0));
    free(mark);
    for (int i = 0; i < 100 && !kill((pid_t)pid, 0); i++) usleep(100000);
    assert(kill((pid_t)pid, 0)); /* the time limit ended it */
    assert(bbg_exists(with(".tries")));
    bbg_remove(with(".building"));
    bbg_remove(with(".job"));
    bbg_remove(with(".tries"));

    bbg_remove(program);
    char lock[320];
    snprintf(lock, sizeof lock, "%s/build.lock", dir);
    bbg_remove(lock);
    assert(!rmdir(dir));
    puts("ok");
    return 0;
}
