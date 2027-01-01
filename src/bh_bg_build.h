/* SPDX-License-Identifier: Apache-2.0 */
/* The ray marcher built in a process of its own (Windows and Linux).
 *
 * When the program cache has no ray marcher yet, the saver draws with the voxel
 * engine at once and leaves a job beside the cache: <program>.bin.job. A second
 * copy of the engine, started detached and at low priority, builds the queued
 * jobs and writes the cache. It outlives the saver.
 *
 * Bounds: one builder at a time (a lock file the system releases when the
 * process ends), a time limit for each job after which the builder ends itself,
 * and BBG_TRIES attempts for a program, then none for BBG_COOL_S seconds.
 * <program>.bin.tries holds the count. No GL here; paths are UTF-8. */
#ifndef BH_BG_BUILD_H
#define BH_BG_BUILD_H
#include <stddef.h>

#define BBG_TRIES 3
#define BBG_COOL_S (7LL * 24 * 3600)
#define BBG_TIMEOUT_S 3600

/* NCZ_BLACKHOLE_BACKGROUND=off keeps the build in the saver process. */
int bbg_enabled(void);
/* The builder waits while the machine is short of power or busy, and while
 * this says so (the caller's thermal reading; NULL: none). NCZ_BH_BUILD_BUSY=0
 * or 1 overrides the answer (tests). */
typedef int (*BbgBusy)(void);
void bbg_set_busy(BbgBusy hot);
int bbg_busy(void);
/* Whether a program that failed `tries` times, last at `last`, may be tried. */
int bbg_may_try(int tries, long long last, long long now);

/* Whole-file read (NUL terminated, free() it) and atomic replace. */
unsigned char *bbg_read(const char *path, size_t *size); /* size may be NULL */
int bbg_write(const char *path, const void *data, size_t size);
void bbg_remove(const char *path);
int bbg_exists(const char *path);
void bbg_mkdirs(const char *dir);

/* The saver's side: queue the sources of the program that belongs at
 * cache_path and see that a builder runs. 1: the caller draws without the ray
 * marcher (a builder has the job, or the program failed too often). 0: no
 * builder can be had here; build in this process. */
int bbg_request(const char *cache_path, const char *vs, const char *fs);
/* Queue only. 1 when the job is on disk. */
int bbg_queue(const char *cache_path, const char *vs, const char *fs);

/* A BbgBuild result: the job is not for this process. Its attempt is not counted. */
#define BBG_OTHER_GPU 1

/* The builder's side. build() returns 0 when cache_path was written and -1
 * when this program cannot be built. Builds every queued job beside
 * cache_path, unless another builder holds the lock. */
typedef int (*BbgBuild)(const char *cache_path, const char *vs, const char *fs);
void bbg_run(const char *cache_path, BbgBuild build);
#endif
