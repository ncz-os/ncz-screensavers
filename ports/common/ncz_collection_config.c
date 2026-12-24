/* SPDX-License-Identifier: Apache-2.0 */
#include "ncz_collection_config.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- helpers */

static void trim(char *s)
{
    char *start = s;
    while (*start && isspace((unsigned char)*start)) start++;
    if (start != s) memmove(s, start, strlen(start) + 1);
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = '\0';
}

static int id_valid(const char *id)
{
    /* Engine ids are lowercase [a-z0-9_]; anything else is a malformed line. */
    if (!*id) return 0;
    for (const char *p = id; *p; p++) {
        if (*p >= 'a' && *p <= 'z') continue;
        if (*p >= '0' && *p <= '9') continue;
        if (*p == '_') continue;
        return 0;
    }
    return 1;
}

static int find_id(const struct ncz_coll_config *cfg, const char *id)
{
    for (size_t i = 0; i < cfg->count; i++)
        if (!strcmp(cfg->ids[i].id, id)) return (int)i;
    return -1;
}

static void errf(char *err, size_t err_sz, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, err_sz, fmt, ap);
    va_end(ap);
}

/* ------------------------------------------------------------- parse text */

int ncz_coll_parse_text(const char *text, struct ncz_coll_config *out,
                        char *err, size_t err_sz)
{
    if (!text || !out) return NCZ_COLL_ERR_IO;
    out->count = 0;
    out->rotation_seconds = 600;
    out->shuffle = 0;
    out->have_seed = 0;
    out->shuffle_seed = 0;

    const char *p = text;
    int line = 0;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        char buf[1024];
        line++;
        /* Overlong lines are truncated to the buffer, never rejected, so a
         * line that still parses cleanly after truncation keeps working. */
        if (len >= sizeof(buf)) len = sizeof(buf) - 1;
        memcpy(buf, p, len);
        buf[len] = '\0';
        /* Strip a trailing CR so CRLF files parse too. */
        if (len > 0 && buf[len - 1] == '\r') buf[len - 1] = '\0';
        trim(buf);
        p = nl ? nl + 1 : p + len;
        if (!*buf || buf[0] == '#') continue;

        char *eq = strchr(buf, '=');
        if (!eq) {
            errf(err, err_sz, "line %d: missing '='", line);
            return NCZ_COLL_ERR_SYNTAX;
        }
        *eq = '\0';
        char *key = buf;
        char *val = eq + 1;
        trim(key);
        trim(val);

        if (!strcmp(key, "rotation_seconds")) {
            char *end = NULL;
            long v = strtol(val, &end, 10);
            if (!*val || (end && *end)) {
                errf(err, err_sz, "line %d: rotation_seconds needs an integer", line);
                return NCZ_COLL_ERR_SYNTAX;
            }
            if (v < NCZ_COLL_ROT_MIN || v > NCZ_COLL_ROT_MAX) {
                errf(err, err_sz,
                     "line %d: rotation_seconds %ld out of range %d..%d",
                     line, v, NCZ_COLL_ROT_MIN, NCZ_COLL_ROT_MAX);
                return NCZ_COLL_ERR_RANGE;
            }
            out->rotation_seconds = (unsigned int)v;
        } else if (!strcmp(key, "shuffle") || !strcmp(key, "shuffle_seed")) {
            char *end = NULL;
            long v = strtol(val, &end, 10);
            if (!*val || (end && *end)) {
                errf(err, err_sz, "line %d: %s needs an integer", line, key);
                return NCZ_COLL_ERR_SYNTAX;
            }
            if (v < 0 || v > NCZ_COLL_U32_MAX) {
                errf(err, err_sz, "line %d: %s out of range", line, key);
                return NCZ_COLL_ERR_RANGE;
            }
            if (!strcmp(key, "shuffle")) out->shuffle = v ? 1 : 0;
            else { out->shuffle_seed = (unsigned int)v; out->have_seed = 1; }
        } else if (!strcmp(key, "saver")) {
            /* Value: exactly one id, then an optional single trailing
             * "enabled" or "disabled" token. Anything else is rejected. */
            const char *v = val;
            while (*v == ' ' || *v == '\t') v++;
            const char *sp = v;
            while (*v && *v != ' ' && *v != '\t') v++;
            size_t tok = (size_t)(v - sp);
            if (!tok) {
                errf(err, err_sz, "line %d: saver needs an id", line);
                return NCZ_COLL_ERR_SYNTAX;
            }
            char word[NCZ_COLL_ID_MAX];
            if (tok >= NCZ_COLL_ID_MAX) {
                errf(err, err_sz, "line %d: id too long", line);
                return NCZ_COLL_ERR_RANGE;
            }
            memcpy(word, sp, tok);
            word[tok] = '\0';
            int enabled = 1;
            while (*v == ' ' || *v == '\t') v++;
            if (*v) {
                const char *fsp = v;
                while (*v && *v != ' ' && *v != '\t') v++;
                size_t ftok = (size_t)(v - fsp);
                char flag[32];
                if (ftok == 0 || ftok >= sizeof(flag)) {
                    errf(err, err_sz, "line %d: trailing junk after saver id", line);
                    return NCZ_COLL_ERR_SYNTAX;
                }
                memcpy(flag, fsp, ftok);
                flag[ftok] = '\0';
                if (!strcmp(flag, "enabled")) enabled = 1;
                else if (!strcmp(flag, "disabled")) enabled = 0;
                else {
                    errf(err, err_sz, "line %d: bad flag '%s'", line, flag);
                    return NCZ_COLL_ERR_SYNTAX;
                }
                /* Only one trailing token is accepted: a second id or flag
                 * after it is rejected instead of silently ignored. */
                while (*v == ' ' || *v == '\t') v++;
                if (*v) {
                    errf(err, err_sz, "line %d: trailing junk after saver id", line);
                    return NCZ_COLL_ERR_SYNTAX;
                }
            }
            if (!id_valid(word)) {
                errf(err, err_sz, "line %d: bad id '%s'", line, word);
                return NCZ_COLL_ERR_SYNTAX;
            }
            if (find_id(out, word) >= 0) {
                errf(err, err_sz, "line %d: duplicate id '%s'", line, word);
                return NCZ_COLL_ERR_SYNTAX;
            }
            if (out->count >= NCZ_COLL_MAX_IDS) {
                errf(err, err_sz, "line %d: too many savers", line);
                return NCZ_COLL_ERR_RANGE;
            }
            snprintf(out->ids[out->count].id, NCZ_COLL_ID_MAX, "%s", word);
            out->ids[out->count].enabled = enabled;
            out->ids[out->count].line = line;
            out->count++;
        } else {
            errf(err, err_sz, "line %d: unknown key '%s'", line, key);
            return NCZ_COLL_ERR_SYNTAX;
        }
    }

    /* Any enabled id wins over the empty fallback; a file with rows but all
     * disabled is NCZ_COLL_ERR_EMPTY so the caller falls back to blackhole. */
    for (size_t i = 0; i < out->count; i++)
        if (out->ids[i].enabled) return NCZ_COLL_OK;
    return NCZ_COLL_ERR_EMPTY;
}

int ncz_coll_parse_file(const char *path, struct ncz_coll_config *out,
                        char *err, size_t err_sz)
{
    if (!path) return NCZ_COLL_ERR_IO;
    FILE *f = fopen(path, "rb");
    if (!f) {
        errf(err, err_sz, "cannot open %s", path);
        return NCZ_COLL_ERR_IO;
    }
    char text[NCZ_COLL_MAX_CONFIG_SIZE];
    size_t n = fread(text, 1, sizeof(text) - 1, f);
    int read_err = ferror(f);
    int over = !read_err && !feof(f); /* file is longer than the buffer */
    fclose(f);
    if (read_err) {
        errf(err, err_sz, "cannot read %s", path);
        return NCZ_COLL_ERR_IO;
    }
    if (over) {
        errf(err, err_sz, "%s larger than %d bytes", path, NCZ_COLL_MAX_CONFIG_SIZE - 1);
        return NCZ_COLL_ERR_RANGE;
    }
    text[n] = '\0';
    return ncz_coll_parse_text(text, out, err, err_sz);
}

/* ----------------------------------------------------------------- picks */

const char *ncz_coll_id(const struct ncz_coll_config *cfg, size_t i)
{
    if (!cfg || i >= cfg->count) return NULL;
    return cfg->ids[i].id;
}

size_t ncz_coll_enabled_count(const struct ncz_coll_config *cfg)
{
    if (!cfg) return 0;
    size_t n = 0;
    for (size_t i = 0; i < cfg->count; i++)
        if (cfg->ids[i].enabled) n++;
    return n;
}

int ncz_coll_is_broken(const char *broken_tsv_text, const char *id)
{
    if (!broken_tsv_text || !id || !*id) return 0;
    const char *p = broken_tsv_text;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        /* buf[len] stays '\0': lines are truncated to the buffer, so every
         * buffer handed to strchr/strcmp below is null-terminated. */
        char buf[256];
        if (len >= sizeof(buf)) len = sizeof(buf) - 1;
        memcpy(buf, p, len);
        buf[len] = '\0';
        p = nl ? nl + 1 : p + len;
        /* First column of a tab separated line is the id; '#' comments skip. */
        if (!*buf || buf[0] == '#') continue;
        char *tab = strchr(buf, '\t');
        if (tab) *tab = '\0';
        if (!strcmp(buf, id)) return 1;
    }
    return 0;
}

/* Deterministic shuffle RNG (xorshift32). Seed 0 is lifted to 1 so the state
 * never sticks at zero; a caller passing seed 0 gets the xorshift32 sequence
 * from 1, which is still fully deterministic for a fixed seed. */
static unsigned int rng_next(unsigned int *state)
{
    unsigned int x = *state ? *state : 1u;
    x *= 2654435761u + 2654435761u;
    x ^= x >> 16;
    x ^= x << 16;
    x *= 687194767u + 687194767u;
    *state = x;
    return x;
}

int ncz_coll_next_id(const struct ncz_coll_config *cfg, int mode,
                     const char *broken_ids, const char *prev_id,
                     unsigned int *seed, char *last_id, size_t last_sz)
{
    if (!cfg || !last_id || last_sz == 0) return NCZ_COLL_ERR_IO;
    if (mode != 0 && mode != 1) return NCZ_COLL_ERR_RANGE;
    last_id[0] = '\0';

    if (!mode) {
        /* Sequential: walk the enabled rows in order, skipping prev so the
         * next rotation always moves. Broken ids are NOT skipped here: the
         * list is explicit, and the launcher rule is that broken savers still
         * run on request. */
        size_t n = cfg->count;
        if (!n) return NCZ_COLL_ERR_EMPTY;
        size_t start = 0;
        if (prev_id) {
            for (size_t i = 0; i < n; i++)
                if (!strcmp(cfg->ids[i].id, prev_id)) { start = (i + 1) % n; break; }
        }
        /* Candidates are only the enabled rows: prev_id is skipped inside the
         * loop, and disabled rows never reach the output even when prev_id is
         * disabled or absent from the list. */
        for (size_t k = 0; k < n; k++) {
            size_t i = (start + k) % n;
            if (!cfg->ids[i].enabled) continue;
            if (prev_id && !strcmp(cfg->ids[i].id, prev_id)) continue;
            int m = snprintf(last_id, last_sz, "%s", cfg->ids[i].id);
            if (m < 0 || (size_t)m >= last_sz) return NCZ_COLL_ERR_RANGE;
            return NCZ_COLL_OK;
        }
        /* Nothing left enabled or every candidate is prev_id: use the
         * documented single-fallback id so callers always get NCZ_COLL_OK. */
        int m = snprintf(last_id, last_sz, "%s", NCZ_COLL_FALLBACK_ID);
        if (m < 0 || (size_t)m >= last_sz) return NCZ_COLL_ERR_RANGE;
        return NCZ_COLL_OK;
    }

    /* Shuffle: pick among enabled ids, excluding prev (no immediate repeat)
     * and ids listed in the broken/suspect pool (random pool rule). */
    if (!seed) return NCZ_COLL_ERR_RANGE;
    size_t cand[NCZ_COLL_MAX_IDS];
    size_t nc = 0;
    for (size_t i = 0; i < cfg->count && nc < NCZ_COLL_MAX_IDS; i++) {
        if (!cfg->ids[i].enabled) continue;
        if (prev_id && !strcmp(cfg->ids[i].id, prev_id)) continue;
        if (broken_ids && ncz_coll_is_broken(broken_ids, cfg->ids[i].id)) continue;
        cand[nc++] = i;
    }
    if (!nc) {
        /* Every candidate was excluded: fall back to the default saver. */
        int m = snprintf(last_id, last_sz, "%s", NCZ_COLL_FALLBACK_ID);
        if (m < 0 || (size_t)m >= last_sz) return NCZ_COLL_ERR_RANGE;
        return NCZ_COLL_OK;
    }
    unsigned int pick = rng_next(seed) % (unsigned int)nc;
    snprintf(last_id, last_sz, "%s", cfg->ids[cand[pick]].id);
    return NCZ_COLL_OK;
}

/* ----------------------------------------------------------------- paths */

int ncz_coll_engine_path(const char *install_dir, const char *id, int windows,
                         char *out, size_t path_sz)
{
    if (!install_dir || !id || !out || path_sz == 0) return NCZ_COLL_ERR_IO;
    int n = snprintf(out, path_sz, "%s/engines/%s%s", install_dir, id,
                     windows ? ".exe" : "");
    if (n < 0 || (size_t)n >= path_sz) return NCZ_COLL_ERR_RANGE;
    return NCZ_COLL_OK;
}

int ncz_coll_config_path(int windows, const char *appdata, const char *home,
                         char *out, size_t path_sz)
{
    if (!out || path_sz == 0) return NCZ_COLL_ERR_IO;
    if (windows) {
        if (!appdata || !*appdata) return NCZ_COLL_ERR_RANGE;
        int n = snprintf(out, path_sz, "%s/NCZ-OS/collection.conf", appdata);
        if (n < 0 || (size_t)n >= path_sz) return NCZ_COLL_ERR_RANGE;
        return NCZ_COLL_OK;
    }
    if (!home || !*home) return NCZ_COLL_ERR_RANGE;
#ifdef __APPLE__
    int n = snprintf(out, path_sz, "%s/Library/Application Support/NCZ-OS/collection.conf", home);
#else
    int n = snprintf(out, path_sz, "%s/.config/NCZ-OS/collection.conf", home);
#endif
    if (n < 0 || (size_t)n >= path_sz) return NCZ_COLL_ERR_RANGE;
    return NCZ_COLL_OK;
}