/* SPDX-License-Identifier: Apache-2.0 */
/* Platform-neutral collection host support: parsing collection.conf, choosing
 * the next saver id (sequential or seeded shuffle, broken/suspect ids skipped
 * for random pools) and building the engine executable path
 * (<install_dir>/engines/<id>[.exe]).
 *
 * Used by the generic Windows .scr host and the generic macOS saver view; the
 * platform shells around this file stay small because every saver is its own
 * engine executable (see ports/sdl). Plain C11, no platform headers, so it
 * builds and runs on any host (tests/test_collection_config.c).
 *
 * File format (docs/COLLECTION-CONFIG-FORMAT.md):
 *   # comment
 *   rotation_seconds = 600
 *   shuffle = 0
 *   saver = blackhole_gles3 enabled
 *   saver = hyprsaver_arccoil_gles3 disabled
 *   # Exactly one id per saver line, optionally followed by enabled/disabled.
 */
#ifndef NCZ_COLLECTION_CONFIG_H
#define NCZ_COLLECTION_CONFIG_H

#include <stddef.h>

/* Fallback id when the list is empty or missing (the Black Hole engine). */
#define NCZ_COLL_FALLBACK_ID "blackhole_gles3"

/* Caps. ids are engine ids like blackhole_gles3; 256 is far above any path
 * that matters and keeps the struct stack allocatable. */
#define NCZ_COLL_MAX_IDS 128
#define NCZ_COLL_ID_MAX 64
#define NCZ_COLL_DIR_MAX 512
#define NCZ_COLL_PATH_MAX 1024

/* Largest collection.conf ncz_coll_parse_file() reads. A larger file is
 * rejected, never silently truncated. */
#define NCZ_COLL_MAX_CONFIG_SIZE 16384

/* Hard bounds for rotation_seconds, parsed from config text. */
#define NCZ_COLL_ROT_MIN 5
#define NCZ_COLL_ROT_MAX 86400

/* Largest value shuffle/shuffle_seed accept (32-bit unsigned). */
#define NCZ_COLL_U32_MAX 4294967295L

/* One saver row: id, enabled flag, plus the raw line number for errors. */
struct ncz_coll_entry {
    char id[NCZ_COLL_ID_MAX];
    int enabled;
    int line; /* 1-based source line, for diagnostics */
};

struct ncz_coll_config {
    struct ncz_coll_entry ids[NCZ_COLL_MAX_IDS];
    size_t count;
    unsigned int rotation_seconds;
    int shuffle;           /* 0 = sequential order, 1 = seeded shuffle */
    unsigned int shuffle_seed;
    int have_seed;         /* seed key seen (shuffle_seed is then meaningful) */
};

/* Result codes for ncz_coll_parse_text(). */
enum ncz_coll_rc {
    NCZ_COLL_OK = 0,          /* file parsed, at least one enabled id */
    NCZ_COLL_ERR_SYNTAX = 1,  /* malformed line, rejected with a line number */
    NCZ_COLL_ERR_RANGE = 2,   /* rotation out of bounds, id name too long */
    NCZ_COLL_ERR_EMPTY = 3,   /* parsed but no enabled ids: fallback applies */
    NCZ_COLL_ERR_IO = 4       /* file cannot be opened or read */
};

/* Parse the whole file text. Returns NCZ_COLL_OK, or an error code; on error
 * err[err_sz] receives a message naming the line number. Blank lines and '#'
 * comments are ignored; leading/trailing whitespace is trimmed; '=' is the
 * key/value separator. Keys: rotation_seconds, shuffle, shuffle_seed, saver.
 * A saver line carries one id plus an optional trailing "enabled" or
 * "disabled" token (default enabled). A duplicate id is a malformed line:
 * the first row wins and the second is rejected, so a silent override cannot
 * happen. Rotation
 * outside [NCZ_COLL_ROT_MIN, NCZ_COLL_ROT_MAX] is NCZ_COLL_ERR_RANGE.
 * The file may omit keys: defaults are rotation 600, shuffle 0, no seed. */
int ncz_coll_parse_text(const char *text, struct ncz_coll_config *out,
                        char *err, size_t err_sz);

/* Read and parse a file. NCZ_COLL_ERR_IO when the file is missing or unreadable. */
int ncz_coll_parse_file(const char *path, struct ncz_coll_config *out,
                        char *err, size_t err_sz);

/* The id at index i (i < count). NULL when out of range. */
const char *ncz_coll_id(const struct ncz_coll_config *cfg, size_t i);

/* Number of enabled ids; sequential picking walks exactly these. */
size_t ncz_coll_enabled_count(const struct ncz_coll_config *cfg);

/* True when id is listed in the broken/suspect pool file (broken.tsv): the
 * first column of a tab separated line, '#' comments skipped. Such ids stay
 * runnable on demand but are skipped when a random pool is chosen. */
int ncz_coll_is_broken(const char *broken_tsv_text, const char *id);

/* The next id to launch, given what was launched last.
 * mode: 0 = sequential, 1 = shuffle.
 * broken_ids: ids from a broken/suspect pool file; skipped in shuffle mode
 *             (random pool) but never skipped in sequential mode, matching
 *             the launcher rule that broken ids still run on request.
 * prev_id: id launched last, or NULL; in shuffle mode it is excluded so a
 *          saver does not repeat immediately.
 * seed: shuffle RNG state. *seed is advanced and stored back so the caller
 *       can persist or reuse it; the same seed and prev_id always give the
 *       same id (deterministic shuffle).
 * last_id receives the chosen id (always set on success).
 * When no candidate remains (all disabled or still equal to prev_id), write
 * NCZ_COLL_FALLBACK_ID instead of returning NCZ_COLL_ERR_EMPTY, matching the
 * single-fallback rule. Shuffle mode requires seed; NULL seed in shuffle mode
 * is NCZ_COLL_ERR_RANGE. Sequential mode with an empty config is
 * NCZ_COLL_ERR_EMPTY. */
int ncz_coll_next_id(const struct ncz_coll_config *cfg, int mode,
                     const char *broken_ids, const char *prev_id,
                     unsigned int *seed, char *last_id, size_t last_sz);

/* Build <install_dir>/engines/<id>[.exe] into out. .exe is appended only when
 * windows is nonzero. Returns 0, or NCZ_COLL_ERR_RANGE when the result would
 * not fit out (path_sz). */
int ncz_coll_engine_path(const char *install_dir, const char *id, int windows,
                         char *out, size_t path_sz);

/* The default config file path for a platform:
 * windows 1: <appdata>/NCZ-OS/collection.conf (e.g. %APPDATA%\NCZ-OS\...)
 * windows 0: <home>/.config/NCZ-OS/collection.conf on Linux,
 *            <home>/Library/Application Support/NCZ-OS/collection.conf on macOS.
 * appdata and home are the values the caller resolved (GetFolderPath on
 * Windows, HOME on Unix); NULL means the key is unset and NCZ_COLL_ERR_RANGE
 * is returned. */
int ncz_coll_config_path(int windows, const char *appdata, const char *home,
                         char *out, size_t path_sz);

#endif /* NCZ_COLLECTION_CONFIG_H */