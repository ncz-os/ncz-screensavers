/* SPDX-License-Identifier: Apache-2.0 */
/* Scene rotation re-execs the engine in place (same pid, same argv). The
 * relay file the viewer already mapped must survive that re-exec: when the
 * file at the path is ours (writer_pid == getpid()) and matches the geometry
 * we are about to open, ncz_relay_open() reopens it instead of unlinking and
 * creating a new inode the viewer would never see.
 *
 * This test forks. The child opens the relay, then execv()s itself with
 * "--reopened"; the re-exec'd image opens the relay again and waits for the
 * parent's heartbeat. The parent maps the file exactly like the saver view
 * (MAP_SHARED) and writes heartbeat_ns every 50 ms. Success requires the
 * child to see the parent's heartbeat AND the inode to be unchanged.
 *
 * A negative case checks that a file owned by a different pid is still
 * replaced (new inode): only same-pid reuse is allowed.
 *
 * On the unpatched ncz_relay_open the re-exec unlinks the file and creates a
 * new inode with heartbeat_ns = 0, so the child never sees the parent's
 * heartbeat (timeout, exit 1) and the parent sees the inode change. */
#define NCZ_RELAY_ENGINE 1
#include "ncz_saver_relay.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define TEST_W 64
#define TEST_H 64

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void sleep_ms(long ms)
{
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

/* Resolve our own executable for the re-exec. Prefer /proc/self/exe (Linux);
 * fall back to argv[0]. */
static const char *exe_path(char *buf, size_t n, const char *argv0)
{
    ssize_t k = readlink("/proc/self/exe", buf, n - 1);
    if (k > 0) { buf[k] = 0; return buf; }
    return argv0;
}

/* The re-exec'd image: reopen the relay, then wait (up to 5 s) for a live
 * heartbeat from the parent. Exit 0 on success, 1 on timeout. */
static int reopened_child(const char *path)
{
    if (ncz_relay_open(path, TEST_W, TEST_H) != 0) {
        fprintf(stderr, "reopened: ncz_relay_open failed\n");
        return 1;
    }
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) { perror("reopened: open"); return 1; }
    size_t bytes = ncz_relay_file_bytes(TEST_W, TEST_H);
    ncz_relay_hdr *hd = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (hd == MAP_FAILED) { perror("reopened: mmap"); close(fd); return 1; }

    /* The parent is the sole writer of heartbeat_ns and writes strictly
     * increasing CLOCK_MONOTONIC_RAW values every 50 ms; it writes the first
     * one before releasing us to re-exec, so a live value is already present
     * when we start. The header fields are _Atomic and we use atomic_load /
     * atomic_store, which gives the cross-process ordering on MAP_SHARED; no
     * extra barrier is needed.
     *
     * Success = observe a fresh non-zero value, then a strictly larger one.
     * Because the parent's writes increase monotonically, "larger than the
     * first live value we saw" is guaranteed within ~50 ms and is immune to
     * reading the same value on consecutive polls (no timing fragility). On
     * the unpatched open the re-exec zeroes heartbeat_ns on a new inode, so no
     * live value ever appears and we time out. */
    uint64_t deadline = now_ns() + 5000000000ull;
    uint64_t first = 0;
    int ok = 0;
    while (now_ns() < deadline) {
        uint64_t hb = atomic_load(&hd->heartbeat_ns);
        uint64_t n = now_ns();
        /* A value the parent is writing right now: non-zero and fresh. */
        if (hb != 0 && n >= hb && n - hb < 2000000000ull) {
            if (first == 0) first = hb;
            else if (hb > first) { ok = 1; break; } /* parent advanced past it */
        }
        sleep_ms(10);
    }
    munmap(hd, bytes);
    close(fd);
    ncz_relay_close(0);
    if (!ok) fprintf(stderr, "reopened: timed out waiting for a live heartbeat (inode replaced?)\n");
    return ok ? 0 : 1;
}

/* Write a relay file owned by a pid other than ours, to prove the ownership
 * check still forces a replace. Returns 0 on success. */
static int foreign_pid_case(const char *path)
{
    size_t bytes = ncz_relay_file_bytes(TEST_W, TEST_H);
    unlink(path);
    int fd = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) { perror("foreign: open"); return 1; }
    if (ftruncate(fd, (off_t)bytes) != 0) { perror("foreign: ftruncate"); close(fd); unlink(path); return 1; }
    ncz_relay_hdr *hd = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (hd == MAP_FAILED) { perror("foreign: mmap"); close(fd); unlink(path); return 1; }
    memset(hd, 0, NCZ_RELAY_HDR_BYTES);
    hd->magic = NCZ_RELAY_MAGIC;
    hd->version = NCZ_RELAY_VERSION;
    hd->width = TEST_W;
    hd->height = TEST_H;
    hd->stride = TEST_W * 4;
    hd->slots = NCZ_RELAY_SLOTS;
    hd->slot_bytes = (uint64_t)TEST_W * TEST_H * 4;
    /* A sentinel that can never be a live pid (pid_max is far below this),
     * so the ownership check must reject it regardless of who opens next. */
    atomic_store(&hd->writer_pid, 0xFFFFFFFEu);
    atomic_store(&hd->ready, 1);
    struct stat st_before;
    if (fstat(fd, &st_before) != 0) { perror("foreign: fstat"); munmap(hd, bytes); close(fd); unlink(path); return 1; }
    munmap(hd, bytes);
    /* Keep fd open across the open: it pins the old inode so a replace cannot
     * recycle its inode number, making the inode comparison reliable. */

    if (ncz_relay_open(path, TEST_W, TEST_H) != 0) {
        fprintf(stderr, "foreign: ncz_relay_open failed\n");
        close(fd);
        unlink(path);
        return 1;
    }
    struct stat st_after;
    int rc = 0;
    if (stat(path, &st_after) != 0) { perror("foreign: stat"); rc = 1; }
    else if (st_after.st_ino == st_before.st_ino) {
        fprintf(stderr, "foreign: file owned by another pid was reused, expected a new inode\n");
        rc = 1;
    }
    ncz_relay_close(1);
    close(fd);
    unlink(path);
    return rc;
}

int main(int argc, char **argv)
{
    const char *path = (argc > 1) ? argv[1] : "relay_reexec_test.shm";

    if (argc > 2 && strcmp(argv[2], "--reopened") == 0)
        return reopened_child(path);

    /* Negative case first: a foreign-pid file must be replaced. */
    if (foreign_pid_case(path) != 0) {
        fprintf(stderr, "FAIL: foreign-pid replace case\n");
        return 1;
    }

    /* Two pipes order the race: the child creates the relay, the parent maps
     * that original inode (like the viewer), and only then does the child
     * re-exec. Without this the parent could map the post-re-exec inode. */
    int ready_pipe[2], go_pipe[2];
    if (pipe(ready_pipe) != 0) { perror("pipe"); return 1; }
    if (pipe(go_pipe) != 0) {
        perror("pipe");
        close(ready_pipe[0]); close(ready_pipe[1]);
        return 1;
    }

    unlink(path);
    pid_t child = fork();
    if (child < 0) { perror("fork"); return 1; }
    if (child == 0) {
        close(ready_pipe[0]); close(go_pipe[1]);
        /* Original image: create the relay, then re-exec ourselves. */
        if (ncz_relay_open(path, TEST_W, TEST_H) != 0) _exit(2);
        /* ncz_relay_close(unlink_file=0) tears down the mapping and fd but
         * does NOT unlink: it unlinks only when the argument is non-zero (the
         * negative case below passes 1). The file must survive into the
         * re-exec'd image; execve does not run atexit handlers. */
        ncz_relay_close(0);
        if (write(ready_pipe[1], "R", 1) != 1) _exit(4);
        close(ready_pipe[1]);
        char c;
        if (read(go_pipe[0], &c, 1) != 1) _exit(5); /* wait until parent mapped */
        close(go_pipe[0]);
        char exe[4096];
        const char *e = exe_path(exe, sizeof exe, argv[0]);
        char *args[] = { (char *)e, (char *)path, "--reopened", NULL };
        execv(e, args);
        perror("execv");
        _exit(3);
    }

    close(ready_pipe[1]); close(go_pipe[0]);
    char c;
    if (read(ready_pipe[0], &c, 1) != 1) { /* child's first open is done */
        fprintf(stderr, "FAIL: child did not signal ready\n");
        kill(child, SIGKILL); waitpid(child, NULL, 0); unlink(path); return 1;
    }
    close(ready_pipe[0]);

    /* Parent: map the original file exactly like the saver view, record inode. */
    size_t bytes = ncz_relay_file_bytes(TEST_W, TEST_H);
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) { perror("parent: open"); kill(child, SIGKILL); waitpid(child, NULL, 0); unlink(path); return 1; }
    struct stat st_mapped;
    if (fstat(fd, &st_mapped) != 0 || (size_t)st_mapped.st_size != bytes) {
        fprintf(stderr, "FAIL: parent relay file missing or wrong size\n");
        close(fd); kill(child, SIGKILL); waitpid(child, NULL, 0); unlink(path); return 1;
    }
    ncz_relay_hdr *hd = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (hd == MAP_FAILED || atomic_load(&hd->ready) != 1) {
        fprintf(stderr, "FAIL: parent could not map a ready relay\n");
        if (hd != MAP_FAILED) munmap(hd, bytes);
        close(fd); kill(child, SIGKILL); waitpid(child, NULL, 0); unlink(path); return 1;
    }
    ino_t mapped_ino = st_mapped.st_ino;

    /* Write the first heartbeat before releasing the child, so a live value
     * is already in the shared header when the re-exec'd image starts polling
     * (the child's success check never depends on catching our loop start). */
    atomic_store(&hd->heartbeat_ns, now_ns());
    /* Let the child re-exec now that we hold the original mapping. */
    if (write(go_pipe[1], "G", 1) != 1) { perror("parent: go"); }
    close(go_pipe[1]);

    /* Keep writing heartbeat_ns every 50 ms, like the live viewer; values
     * increase monotonically (same CLOCK_MONOTONIC_RAW). The ceiling must
     * outlast the child's 5 s poll window plus exec/scheduling margin, so a
     * slow exec cannot make us give up before the child finishes. Both the
     * success (~0.1 s) and failure (~5 s, child times out) paths exit well
     * before this ceiling via the waitpid check below. */
    uint64_t deadline = now_ns() + 12000000000ull;
    while (now_ns() < deadline) {
        atomic_store(&hd->heartbeat_ns, now_ns());
        int status;
        pid_t r = waitpid(child, &status, WNOHANG);
        if (r == child) {
            munmap(hd, bytes);
            close(fd);
            struct stat st_now;
            int inode_ok = (stat(path, &st_now) == 0 && st_now.st_ino == mapped_ino);
            unlink(path);
            if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
                fprintf(stderr, "FAIL: re-exec'd child exit status %d (expected 0)\n",
                        WIFEXITED(status) ? WEXITSTATUS(status) : -1);
                return 1;
            }
            if (!inode_ok) {
                fprintf(stderr, "FAIL: relay inode changed across re-exec\n");
                return 1;
            }
            printf("PASS: relay survived re-exec (same inode, heartbeat seen)\n");
            return 0;
        }
        sleep_ms(50);
    }

    /* Timed out: the child never saw our heartbeat. */
    munmap(hd, bytes);
    close(fd);
    kill(child, SIGKILL);
    waitpid(child, NULL, 0);
    struct stat st_now;
    int inode_changed = (stat(path, &st_now) == 0 && st_now.st_ino != mapped_ino);
    unlink(path);
    fprintf(stderr, "FAIL: timed out waiting for child; inode %s\n",
            inode_changed ? "changed (file was replaced on re-exec)" : "unchanged");
    return 1;
}
