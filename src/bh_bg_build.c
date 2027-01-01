/* SPDX-License-Identifier: Apache-2.0 */
/* See bh_bg_build.h. */
#ifndef _WIN32
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#endif
#include "bh_bg_build.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <TargetConditionals.h>
#include <mach-o/dyld.h>
#include <stdint.h>
#endif

#define BBG_PATH 1400
#define BBG_JOBS 64

int bbg_enabled(void)
{
    const char *e = getenv("NCZ_BLACKHOLE_BACKGROUND");
    return !(e && !strcmp(e, "off"));
}

static BbgBusy g_hot;
void bbg_set_busy(BbgBusy hot) { g_hot = hot; }

/* 1 on battery power with less than 30 percent left, or with a saving mode on. */
static int low_battery(void)
{
#ifdef _WIN32
    SYSTEM_POWER_STATUS s;
    if (!GetSystemPowerStatus(&s)) return 0;
    return s.ACLineStatus == 0 && (s.SystemStatusFlag == 1 || s.BatteryLifePercent < 30);
#elif defined(__APPLE__)
    FILE *f = popen("/usr/bin/pmset -g batt 2>/dev/null", "r");
    if (!f) return 0;
    char line[256];
    int battery = 0, percent = 100;
    while (fgets(line, sizeof line, f)) {
        if (strstr(line, "'Battery Power'")) battery = 1;
        char *p = strchr(line, '%');
        if (p) {
            while (p > line && p[-1] >= '0' && p[-1] <= '9') p--;
            percent = atoi(p);
        }
    }
    pclose(f);
    return battery && percent < 30;
#else
    DIR *d = opendir("/sys/class/power_supply");
    if (!d) return 0;
    int low = 0;
    for (struct dirent *e; !low && (e = readdir(d));) {
        if (strncmp(e->d_name, "BAT", 3)) continue;
        char path[512], status[32] = "";
        int percent = 100;
        snprintf(path, sizeof path, "/sys/class/power_supply/%.64s/status", e->d_name);
        FILE *f = fopen(path, "r");
        if (f) {
            if (!fgets(status, sizeof status, f)) status[0] = 0;
            fclose(f);
        }
        snprintf(path, sizeof path, "/sys/class/power_supply/%.64s/capacity", e->d_name);
        f = fopen(path, "r");
        if (f) {
            if (fscanf(f, "%d", &percent) != 1) percent = 100;
            fclose(f);
        }
        low = !strncmp(status, "Discharging", 11) && percent < 30;
    }
    closedir(d);
    return low;
#endif
}

/* 1 when the processors are nearly all taken by other work. */
static int cpu_busy(void)
{
#ifdef _WIN32
    FILETIME i0, k0, u0, i1, k1, u1;
    if (!GetSystemTimes(&i0, &k0, &u0)) return 0;
    Sleep(1000);
    if (!GetSystemTimes(&i1, &k1, &u1)) return 0;
#define BBG_T(a) (((unsigned long long)(a).dwHighDateTime << 32) | (a).dwLowDateTime)
    unsigned long long idle = BBG_T(i1) - BBG_T(i0);
    unsigned long long all = BBG_T(k1) - BBG_T(k0) + BBG_T(u1) - BBG_T(u0); /* kernel time has idle in it */
#undef BBG_T
    return all && idle * 100 / all < 15;
#else
    double load[1];
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 && getloadavg(load, 1) == 1 && load[0] > (double)n;
#endif
}

int bbg_busy(void)
{
    const char *e = getenv("NCZ_BH_BUILD_BUSY");
    if (e && *e) return atoi(e) != 0;
    return (g_hot && g_hot()) || low_battery() || cpu_busy();
}

#define BBG_HOLD_S 30
#define BBG_HOLDS 120
/* Waits for a quiet machine. 0: still busy after an hour; the jobs stay queued
 * for the builder a later start brings. */
static int hold(void)
{
    for (int i = 0; i < BBG_HOLDS; i++) {
        if (!bbg_busy()) return 1;
        const char *set = getenv("NCZ_BH_BUILD_BUSY"); /* a test's busy stays busy */
        if (set && *set) break;
#ifdef _WIN32
        Sleep(BBG_HOLD_S * 1000);
#else
        sleep(BBG_HOLD_S);
#endif
    }
    return 0;
}

int bbg_may_try(int tries, long long last, long long now)
{
    return tries < BBG_TRIES || now - last >= BBG_COOL_S;
}

#ifdef _WIN32
static int wide(const char *s, wchar_t *out, int cap)
{
    return MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap) > 0;
}
static FILE *open_file(const char *path, const char *mode)
{
    wchar_t w[BBG_PATH], m[8];
    if (!wide(path, w, BBG_PATH) || !wide(mode, m, 8)) return NULL;
    return _wfopen(w, m);
}
void bbg_remove(const char *path)
{
    wchar_t w[BBG_PATH];
    if (wide(path, w, BBG_PATH)) DeleteFileW(w);
}
static int replace_file(const char *from, const char *to)
{
    wchar_t a[BBG_PATH], b[BBG_PATH];
    return wide(from, a, BBG_PATH) && wide(to, b, BBG_PATH) &&
           MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING);
}
void bbg_mkdirs(const char *dir)
{
    wchar_t w[BBG_PATH];
    if (!wide(dir, w, BBG_PATH)) return;
    for (wchar_t *p = w + 3; *p; p++)
        if (*p == L'\\' || *p == L'/') {
            wchar_t c = *p;
            *p = 0;
            CreateDirectoryW(w, NULL);
            *p = c;
        }
    CreateDirectoryW(w, NULL);
}
static long process_id(void) { return (long)GetCurrentProcessId(); }
#else
static FILE *open_file(const char *path, const char *mode) { return fopen(path, mode); }
void bbg_remove(const char *path) { (void)unlink(path); }
static int replace_file(const char *from, const char *to) { return rename(from, to) == 0; }
void bbg_mkdirs(const char *dir)
{
    char p[BBG_PATH];
    if (snprintf(p, sizeof p, "%s", dir) >= (int)sizeof p || !p[0]) return;
    for (char *s = p + 1; *s; s++)
        if (*s == '/') {
            *s = 0;
            (void)mkdir(p, 0700);
            *s = '/';
        }
    (void)mkdir(p, 0700);
}
static long process_id(void) { return (long)getpid(); }
#endif

int bbg_exists(const char *path)
{
    FILE *f = open_file(path, "rb");
    if (f) fclose(f);
    return f != NULL;
}

unsigned char *bbg_read(const char *path, size_t *size)
{
    FILE *f = open_file(path, "rb");
    if (!f) return NULL;
    unsigned char *d = NULL;
    long n = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    if (n >= 0 && n < (64L << 20) && fseek(f, 0, SEEK_SET) == 0 && (d = malloc((size_t)n + 1))) {
        if (fread(d, 1, (size_t)n, f) != (size_t)n) {
            free(d);
            d = NULL;
        } else {
            d[n] = 0;
            if (size) *size = (size_t)n;
        }
    }
    fclose(f);
    return d;
}

int bbg_write(const char *path, const void *data, size_t size)
{
    char tmp[BBG_PATH];
    if (snprintf(tmp, sizeof tmp, "%s.%ld.tmp", path, process_id()) >= (int)sizeof tmp) return 0;
    FILE *f = open_file(tmp, "wb");
    if (!f) return 0;
    int ok = fwrite(data, 1, size, f) == size;
    ok = fclose(f) == 0 && ok;
    ok = ok && replace_file(tmp, path);
    if (!ok) bbg_remove(tmp);
    return ok;
}

static int beside(char *out, size_t cap, const char *cache_path, const char *suffix)
{
    int n = snprintf(out, cap, "%s%s", cache_path, suffix);
    return n > 0 && (size_t)n < cap;
}
/* The folder of cache_path, with its trailing separator. */
static int folder(char *out, size_t cap, const char *cache_path, const char *name)
{
    const char *end = cache_path;
    for (const char *p = cache_path; *p; p++)
        if (*p == '/' || *p == '\\') end = p + 1;
    int n = snprintf(out, cap, "%.*s%s", (int)(end - cache_path), cache_path, name);
    return n > 0 && (size_t)n < cap;
}

static void tries_read(const char *cache_path, int *tries, long long *last)
{
    char path[BBG_PATH];
    size_t n = 0;
    *tries = 0;
    *last = 0;
    if (!beside(path, sizeof path, cache_path, ".tries")) return;
    unsigned char *d = bbg_read(path, &n);
    if (d && sscanf((char *)d, "%d %lld", tries, last) != 2) {
        *tries = 0;
        *last = 0;
    }
    free(d);
}
static int tries_write(const char *cache_path, int tries)
{
    char path[BBG_PATH], line[64];
    int n = snprintf(line, sizeof line, "%d %lld\n", tries, (long long)time(NULL));
    return beside(path, sizeof path, cache_path, ".tries") && bbg_write(path, line, (size_t)n);
}

int bbg_queue(const char *cache_path, const char *vs, const char *fs)
{
    char path[BBG_PATH], head[64];
    size_t a = strlen(vs), b = strlen(fs);
    int h = snprintf(head, sizeof head, "BHJ1 %zu %zu\n", a, b);
    if (!beside(path, sizeof path, cache_path, ".job")) return 0;
    char *job = malloc((size_t)h + a + b);
    if (!job) return 0;
    memcpy(job, head, (size_t)h);
    memcpy(job + h, vs, a);
    memcpy(job + h + a, fs, b);
    int ok = bbg_write(path, job, (size_t)h + a + b);
    free(job);
    return ok;
}
/* Splits a job into two strings the caller frees. */
static int job_load(const char *path, char **vs, char **fs)
{
    size_t n = 0, a = 0, b = 0;
    char *d = (char *)bbg_read(path, &n);
    char *nl = d ? memchr(d, '\n', n) : NULL;
    *vs = *fs = NULL;
    if (nl && sscanf(d, "BHJ1 %zu %zu", &a, &b) == 2) {
        size_t h = (size_t)(nl - d) + 1;
        if (a <= n - h && b == n - h - a) {
            *vs = calloc(1, a + 1);
            *fs = calloc(1, b + 1);
            if (*vs && *fs) {
                memcpy(*vs, d + h, a);
                memcpy(*fs, d + h + a, b);
            }
        }
    }
    free(d);
    if (*vs && *fs) return 1;
    free(*vs);
    free(*fs);
    return 0;
}

#ifdef _WIN32
typedef HANDLE BbgLock;
#define BBG_NO_LOCK INVALID_HANDLE_VALUE
static BbgLock lock_take(const char *path)
{
    wchar_t w[BBG_PATH];
    if (!wide(path, w, BBG_PATH)) return BBG_NO_LOCK;
    /* No sharing: the system lets go when the process ends, however it ends. */
    return CreateFileW(w, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}
static void lock_drop(BbgLock l) { CloseHandle(l); }

static HANDLE g_watch_done, g_watch_thread;
static DWORD WINAPI watch_main(LPVOID ms)
{
    if (WaitForSingleObject(g_watch_done, (DWORD)(ULONG_PTR)ms) == WAIT_TIMEOUT)
        TerminateProcess(GetCurrentProcess(), 3);
    return 0;
}
static void watch_start(int seconds)
{
    g_watch_done = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_watch_thread = CreateThread(NULL, 0, watch_main, (LPVOID)(ULONG_PTR)((DWORD)seconds * 1000u), 0, NULL);
}
static void watch_stop(void)
{
    if (g_watch_done) SetEvent(g_watch_done);
    if (g_watch_thread) {
        WaitForSingleObject(g_watch_thread, INFINITE);
        CloseHandle(g_watch_thread);
    }
    if (g_watch_done) CloseHandle(g_watch_done);
    g_watch_done = g_watch_thread = NULL;
}
static void low_priority(void) { SetPriorityClass(GetCurrentProcess(), IDLE_PRIORITY_CLASS); }

static int spawn_builder(void)
{
    wchar_t exe[MAX_PATH * 2], line[MAX_PATH * 2 + 64], desktop[] = L"winsta0\\default";
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH * 2);
    if (!n || n >= MAX_PATH * 2) return 0;
    _snwprintf(line, MAX_PATH * 2 + 63, L"\"%ls\" --warm-cache --windowed", exe);
    line[MAX_PATH * 2 + 63] = 0;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.lpDesktop = desktop; /* not the screen saver's own desktop */
    DWORD flags = IDLE_PRIORITY_CLASS | DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP;
    SetEnvironmentVariableW(L"NCZ_BH_BUILDER", L"1");
    _wputenv(L"NCZ_BH_BUILDER=1");
    /* The launcher holds its engines in a job that ends them with the saver;
     * the builder leaves it. A job that does not allow that refuses the flag. */
    BOOL ok = CreateProcessW(exe, line, NULL, NULL, FALSE, flags | CREATE_BREAKAWAY_FROM_JOB,
                             NULL, NULL, &si, &pi);
    if (!ok) ok = CreateProcessW(exe, line, NULL, NULL, FALSE, flags, NULL, NULL, &si, &pi);
    SetEnvironmentVariableW(L"NCZ_BH_BUILDER", NULL);
    _wputenv(L"NCZ_BH_BUILDER=");
    if (!ok) return 0;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}
#else
typedef int BbgLock;
#define BBG_NO_LOCK (-1)
static BbgLock lock_take(const char *path)
{
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) return BBG_NO_LOCK;
    if (flock(fd, LOCK_EX | LOCK_NB)) {
        close(fd);
        return BBG_NO_LOCK;
    }
    return fd;
}
static void lock_drop(BbgLock l)
{
    (void)flock(l, LOCK_UN);
    close(l);
}
static void watch_start(int seconds)
{
    sigset_t set;
    signal(SIGALRM, SIG_DFL);
    sigemptyset(&set);
    sigaddset(&set, SIGALRM);
    sigprocmask(SIG_UNBLOCK, &set, NULL);
    alarm((unsigned)seconds);
}
static void watch_stop(void) { alarm(0); }
static void low_priority(void) { (void)setpriority(PRIO_PROCESS, 0, 19); }

extern char **environ;
/* What the builder keeps of the saver's NCZ_ settings: which GPU, where the
 * cache is and the limits. Everything else (feed socket, output, session
 * state) belongs to the saver. */
static int keep_env(const char *e)
{
    if (strncmp(e, "NCZ_", 4)) return 1;
    return !strncmp(e, "NCZ_GPU_", 8) || !strncmp(e, "NCZ_BH_BUILD_", 13) ||
           !strncmp(e, "NCZ_BLACKHOLE_PROGRAM_CACHE=", 28)
#ifdef __APPLE__
           || !strncmp(e, "NCZ_BHM_", 8) /* the Metal renderer's files */
#endif
        ;
}
#if defined(TARGET_OS_TV) && TARGET_OS_TV
/* tvOS starts no second process. */
static int spawn_builder(void) { return 0; }
#else
static int spawn_builder(void)
{
    static char builder[] = "NCZ_BH_BUILDER=1", headless[] = "NCZ_HARNESS_HEADLESS=64x64";
    static char arg_warm[] = "--warm-cache", arg_window[] = "--windowed";
    char exe[BBG_PATH];
#ifdef __APPLE__
    uint32_t room = sizeof exe;
    if (_NSGetExecutablePath(exe, &room)) return 0;
#else
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) return 0;
    exe[n] = 0;
#endif
    size_t count = 0, k = 0;
    while (environ[count]) count++;
    char **env = calloc(count + 3, sizeof *env);
    if (!env) return 0;
    for (size_t i = 0; i < count; i++)
        if (keep_env(environ[i])) env[k++] = environ[i];
    env[k++] = builder;
#ifdef NCZ_SDL
    (void)headless;
    char *argv[] = {exe, arg_warm, arg_window, NULL};
#else
    (void)arg_warm;
    (void)arg_window;
    env[k++] = headless;
    char *argv[] = {exe, NULL};
#endif
    pid_t child = fork();
    if (child < 0) {
        free(env);
        return 0;
    }
    if (child == 0) {
        /* A session of its own, and a grandchild nobody waits for: ending the
         * saver's process group does not reach it. */
        if (setsid() < 0 || fork() != 0) _exit(0);
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) {
            dup2(null, 0);
            dup2(null, 1);
            dup2(null, 2);
        }
        /* No pipe, socket or device of the saver's stays open here. */
        struct rlimit r;
        int top = !getrlimit(RLIMIT_NOFILE, &r) && r.rlim_cur < 65536 ? (int)r.rlim_cur : 65536;
#ifdef __GLIBC__ /* __GLIBC_PREREQ is not defined elsewhere, so it has its own line */
#if __GLIBC_PREREQ(2, 34)
        if (close_range(3, ~0U, 0))
#endif
#endif
            for (int fd = 3; fd < top; fd++) close(fd);
        (void)setpriority(PRIO_PROCESS, 0, 19);
        execve(exe, argv, env);
        _exit(127);
    }
    int status;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    free(env);
    return 1;
}
#endif
#endif

int bbg_request(const char *cache_path, const char *vs, const char *fs)
{
    int tries;
    long long last;
    char lock[BBG_PATH];
    tries_read(cache_path, &tries, &last);
    if (!bbg_may_try(tries, last, (long long)time(NULL))) {
        fprintf(stderr, "[engine] blackhole ray marcher failed %d times; not tried again for now\n", tries);
        return 1;
    }
    if (!folder(lock, sizeof lock, cache_path, "build.lock") || !bbg_queue(cache_path, vs, fs)) return 0;
    BbgLock l = lock_take(lock);
    if (l == BBG_NO_LOCK) return 1; /* a builder is at work and will see the job */
    lock_drop(l);
    return spawn_builder();
}

/* A queued job beside cache_path, as the path of its program. It only looks:
 * nothing is consumed, and it names the same job until that job is removed. */
static int next_job(char *out, size_t cap, const char *cache_path)
{
    char dir[BBG_PATH];
    if (!folder(dir, sizeof dir, cache_path, "")) return 0;
#ifdef _WIN32
    char pattern[BBG_PATH];
    wchar_t w[BBG_PATH];
    char name[MAX_PATH * 3];
    WIN32_FIND_DATAW fd;
    if (!folder(pattern, sizeof pattern, cache_path, "*.bin.job") || !wide(pattern, w, BBG_PATH)) return 0;
    HANDLE h = FindFirstFileW(w, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    FindClose(h);
    if (!WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, sizeof name, NULL, NULL)) return 0;
    int n = snprintf(out, cap, "%s%.*s", dir, (int)(strlen(name) - 4), name);
    return n > 0 && (size_t)n < cap;
#else
    DIR *d = opendir(dir[0] ? dir : ".");
    if (!d) return 0;
    int found = 0;
    for (struct dirent *e; !found && (e = readdir(d));) {
        size_t len = strlen(e->d_name);
        if (len > 8 && !strcmp(e->d_name + len - 8, ".bin.job")) {
            int n = snprintf(out, cap, "%s%.*s", dir, (int)(len - 4), e->d_name);
            found = n > 0 && (size_t)n < cap;
        }
    }
    closedir(d);
    return found;
#endif
}

void bbg_run(const char *cache_path, BbgBuild build)
{
    char lock[BBG_PATH], program[BBG_PATH], job[BBG_PATH];
    if (!folder(lock, sizeof lock, cache_path, "build.lock")) return;
    low_priority();
    const char *e = getenv("NCZ_BH_BUILD_TIMEOUT");
    int limit = e && atoi(e) > 0 && atoi(e) <= 24 * 3600 ? atoi(e) : BBG_TIMEOUT_S;
    /* done bounds the run. Every pass of the outer loop takes at least one job. */
    int done = 0, stop = 0;
    do {
        BbgLock l = lock_take(lock);
        if (l == BBG_NO_LOCK) return;
        while (!stop && done < BBG_JOBS && next_job(program, sizeof program, cache_path)) {
            done++;
            int tries;
            long long last, now = (long long)time(NULL);
            char *vs, *fs;
            if (!beside(job, sizeof job, program, ".job")) {
                stop = 1; /* no usable name */
                break;
            }
            tries_read(program, &tries, &last);
            if (!bbg_exists(program) && bbg_may_try(tries, last, now) && job_load(job, &vs, &fs)) {
                if (!hold()) {
                    free(vs);
                    free(fs);
                    stop = 1;
                    break;
                }
                /* Counted before the build: one that dies or runs out of time has
                 * had its attempt. */
                if (tries_write(program, tries >= BBG_TRIES ? 1 : tries + 1)) {
                    watch_start(limit);
                    int r = build(program, vs, fs);
                    watch_stop();
                    if (r == 0 || r == BBG_OTHER_GPU) { /* built, or never tried */
                        char t[BBG_PATH];
                        if (beside(t, sizeof t, program, ".tries")) bbg_remove(t);
                    } else
                        (void)tries_write(program, BBG_TRIES);
                }
                free(vs);
                free(fs);
            }
            bbg_remove(job);
            stop = bbg_exists(job); /* cannot be removed: do not build it again */
        }
        lock_drop(l);
        /* A saver that queued a job while the lock was held started no builder,
         * so look once more after letting go of it. */
    } while (!stop && done < BBG_JOBS && next_job(program, sizeof program, cache_path));
}
