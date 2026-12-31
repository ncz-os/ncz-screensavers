/* Seed log: one line per launch and per cycle re-roll, so any picture of the screen can be matched to the
 * seed that drew it and replayed with NCZ_BLACKHOLE_SEED=N.
 *
 * Lines go to the system log (identifier ncz-screensaver-blackhole, priority info) and to a file the
 * user owns: $XDG_STATE_HOME/ncz-screensavers/blackhole-seeds.log, or ~/.local/state/... when that is
 * unset. The file is appended to, never truncated, and kept under BH_SEED_LOG_MAX bytes with one rotated
 * copy (.1). NCZ_BLACKHOLE_SEED_LOG names another file; "off" disables the file. The lines hold only
 * rendering parameters: no user names, host names or paths. */
#ifndef BH_SEED_LOG_H
#define BH_SEED_LOG_H

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define BH_SEED_LOG_MAX (2 * 1024 * 1024)

/* Strict -std=c11 hides these on macOS; Darwin's own values keep the symlink check. Windows has neither. */
#ifndef O_CLOEXEC
#  ifdef __APPLE__
#    define O_CLOEXEC 0x01000000
#  else
#    define O_CLOEXEC 0
#  endif
#endif
#ifndef O_NOFOLLOW
#  ifdef __APPLE__
#    define O_NOFOLLOW 0x0100
#  else
#    define O_NOFOLLOW 0
#  endif
#endif

/* Resolve the log file. Returns 0 and fills path, or -1 when the file log is off or has no home. */
static inline int bh_seed_log_path(char *path, size_t size)
{
    const char *over = getenv("NCZ_BLACKHOLE_SEED_LOG");
    if (over && *over) {
        if (!strcmp(over, "off") || !strcmp(over, "0")) return -1;
        return snprintf(path, size, "%s", over) < (int)size ? 0 : -1;
    }
    const char *state = getenv("XDG_STATE_HOME"), *home = getenv("HOME");
    int n;
    if (state && state[0] == '/') n = snprintf(path, size, "%s/ncz-screensavers/blackhole-seeds.log", state);
    else if (home && home[0] == '/') n = snprintf(path, size, "%s/.local/state/ncz-screensavers/blackhole-seeds.log", home);
    else return -1;
    return n > 0 && n < (int)size ? 0 : -1;
}

/* Create the directories above path, private to the user. */
static inline void bh_seed_log_mkdirs(const char *path)
{
    char dir[1024];
    if (snprintf(dir, sizeof dir, "%s", path) >= (int)sizeof dir) return;
    for (char *p = dir + 1; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        if (mkdir(dir, 0700) != 0 && errno != EEXIST) { *p = '/'; return; }
        *p = '/';
    }
}

/* Append "<local time with zone> <line>\n" to path, rotating once past max bytes. Returns 0 on success. */
static inline int bh_seed_log_append(const char *path, const char *line, long max)
{
    char stamp[40], old[1100], out[1400];
    struct stat st;
    time_t now = time(NULL);
    struct tm tm;
    if (!localtime_r(&now, &tm) || !strftime(stamp, sizeof stamp, "%Y-%m-%dT%H:%M:%S%z", &tm)) return -1;
    int len = snprintf(out, sizeof out, "%s %s\n", stamp, line);
    if (len <= 0 || len >= (int)sizeof out) return -1;
    bh_seed_log_mkdirs(path);
    if (stat(path, &st) == 0 && st.st_size + len > max &&
        snprintf(old, sizeof old, "%s.1", path) < (int)sizeof old)
        rename(path, old);          /* replaces the previous rotated copy */
    int fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return -1;
    ssize_t wrote = write(fd, out, (size_t)len);
    close(fd);
    return wrote == len ? 0 : -1;
}

#endif
