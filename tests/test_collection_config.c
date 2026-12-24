/* SPDX-License-Identifier: Apache-2.0 */
/* Hermetic tests for ports/common/ncz_collection_config.c: parsing,
 * sequential and seeded-shuffle picking, broken-pool skip rules, the empty
 * list fallback to blackhole_gles3, malformed lines and path building. */
#include <stdio.h>
#include <string.h>

#include "../ports/common/ncz_collection_config.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void seq_check(const struct ncz_coll_config *cfg, const char *prev,
                      const char *want)
{
    unsigned int seed = 12345;
    char got[NCZ_COLL_ID_MAX];
    int rc = ncz_coll_next_id(cfg, 0, NULL, prev, &seed, got, sizeof(got));
    if (rc != NCZ_COLL_OK || strcmp(got, want)) {
        fprintf(stderr, "FAIL seq prev=%s got=%s rc=%d want=%s\n",
                prev ? prev : "(null)", got, rc, want);
        fails++;
    }
}

int main(void)
{
    char err[256];
    struct ncz_coll_config cfg;

    /* --- sequential order ------------------------------------------------ */
    const char *seq =
        "rotation_seconds = 600\n"
        "shuffle = 0\n"
        "saver = blackhole_gles3 enabled\n"
        "saver = hyprsaver_arccoil_gles3\n"
        "saver = xshadertoy_alienbeacon_gles3 disabled\n";
    CHECK(ncz_coll_parse_text(seq, &cfg, err, sizeof(err)) == NCZ_COLL_OK);
    CHECK(cfg.count == 3 && cfg.rotation_seconds == 600 && cfg.shuffle == 0);
    CHECK(!strcmp(ncz_coll_id(&cfg, 0), "blackhole_gles3"));
    CHECK(!strcmp(ncz_coll_id(&cfg, 1), "hyprsaver_arccoil_gles3"));
    CHECK(!strcmp(ncz_coll_id(&cfg, 2), "xshadertoy_alienbeacon_gles3"));
    CHECK(!cfg.ids[2].enabled);
    CHECK(ncz_coll_enabled_count(&cfg) == 2);
    seq_check(&cfg, NULL, "blackhole_gles3");
    seq_check(&cfg, "blackhole_gles3", "hyprsaver_arccoil_gles3");
    seq_check(&cfg, "hyprsaver_arccoil_gles3", "blackhole_gles3"); /* wraps */
    /* Disabled ids are never picked sequentially. */
    seq_check(&cfg, "xshadertoy_alienbeacon_gles3", "blackhole_gles3");

    /* --- shuffle determinism with a seed ---------------------------------- */
    const char *shuf =
        "rotation_seconds = 300\n"
        "shuffle = 1\n"
        "shuffle_seed = 777\n"
        "saver = blackhole_gles3\n"
        "saver = hyprsaver_arccoil_gles3\n"
        "saver = hyprsaver_aurora_gles3\n"
        "saver = hyprsaver_blob_gles3\n";
    CHECK(ncz_coll_parse_text(shuf, &cfg, err, sizeof(err)) == NCZ_COLL_OK);
    CHECK(cfg.rotation_seconds == 300 && cfg.shuffle == 1 && cfg.have_seed);
    {
        unsigned int s1 = cfg.shuffle_seed, s2 = cfg.shuffle_seed;
        char a[NCZ_COLL_ID_MAX], b[NCZ_COLL_ID_MAX];
        for (int i = 0; i < 8; i++) {
            CHECK(ncz_coll_next_id(&cfg, 1, NULL, NULL, &s1, a, sizeof(a)) == NCZ_COLL_OK);
            CHECK(ncz_coll_next_id(&cfg, 1, NULL, NULL, &s2, b, sizeof(b)) == NCZ_COLL_OK);
            CHECK(!strcmp(a, b)); /* same seed, same sequence */
        }
    }
    {
        /* Different seeds give different walks (statistically certain with
         * four ids over eight draws). */
        unsigned int sa = 1, sb = 2;
        char a[NCZ_COLL_ID_MAX], b[NCZ_COLL_ID_MAX];
        int differ = 0;
        for (int i = 0; i < 8; i++) {
            ncz_coll_next_id(&cfg, 1, NULL, NULL, &sa, a, sizeof(a));
            ncz_coll_next_id(&cfg, 1, NULL, NULL, &sb, b, sizeof(b));
            if (strcmp(a, b)) differ = 1;
        }
        CHECK(differ);
    }
    {
        /* No immediate repeat: the drawn id is never prev_id. */
        unsigned int s = cfg.shuffle_seed;
        char got[NCZ_COLL_ID_MAX];
        for (int i = 0; i < 20; i++) {
            const char *prev = "hyprsaver_aurora_gles3";
            CHECK(ncz_coll_next_id(&cfg, 1, NULL, prev, &s, got, sizeof(got)) == NCZ_COLL_OK);
            CHECK(strcmp(got, prev));
        }
    }

    /* --- broken.tsv skip rules (random pools only) ------------------------- */
    const char *broken =
        "# comment line\n"
        "klein_gles3\tsuspect\tlarge single-color areas\t2026-09-29\tLEAD 11\n";
    CHECK(ncz_coll_is_broken(broken, "klein_gles3"));
    CHECK(!ncz_coll_is_broken(broken, "blackhole_gles3"));
    CHECK(!ncz_coll_is_broken(broken, "klein"));       /* prefix is not a match */
    CHECK(!ncz_coll_is_broken(broken, ""));
    {
        /* An overlong line (no newline within 255 bytes) is truncated, not
         * read past its buffer: the first column still compares exactly. */
        char big[600];
        memset(big, 'k', sizeof(big) - 1);
        big[sizeof(big) - 1] = '\0';
        CHECK(!ncz_coll_is_broken(big, "kkk"));   /* 'kkk' != 599 k's */
        CHECK(!ncz_coll_is_broken(big, "kk"));    /* prefix is not a match */
        CHECK(ncz_coll_is_broken("klein_gles3\tbig column\n", "klein_gles3"));
    }
    {
        const char *mix =
            "saver = klein_gles3\n"
            "saver = blackhole_gles3\n"
            "saver = hyprsaver_arccoil_gles3\n";
        CHECK(ncz_coll_parse_text(mix, &cfg, err, sizeof(err)) == NCZ_COLL_OK);
        /* Shuffle skips klein_gles3 forever: every draw is one of the rest. */
        unsigned int s = 99;
        char got[NCZ_COLL_ID_MAX];
        for (int i = 0; i < 30; i++) {
            CHECK(ncz_coll_next_id(&cfg, 1, broken, NULL, &s, got, sizeof(got)) == NCZ_COLL_OK);
            CHECK(strcmp(got, "klein_gles3"));
        }
        /* Sequential does NOT skip it: the list is explicit. */
        seq_check(&cfg, NULL, "klein_gles3");
        seq_check(&cfg, "klein_gles3", "blackhole_gles3");
    }

    /* --- empty list fallback ---------------------------------------------- */
    CHECK(ncz_coll_parse_text("# nothing here\n", &cfg, err, sizeof(err)) == NCZ_COLL_ERR_EMPTY);
    {
        unsigned int s = 5;
        char got[NCZ_COLL_ID_MAX];
        CHECK(ncz_coll_next_id(&cfg, 0, NULL, NULL, &s, got, sizeof(got)) == NCZ_COLL_ERR_EMPTY);
        CHECK(ncz_coll_next_id(&cfg, 1, NULL, NULL, &s, got, sizeof(got)) == NCZ_COLL_OK);
        CHECK(!strcmp(got, NCZ_COLL_FALLBACK_ID));
        CHECK(!strcmp(got, "blackhole_gles3"));
    }
    /* Shuffle with a NULL seed is rejected, never treated as sequential. */
    {
        char got[NCZ_COLL_ID_MAX];
        CHECK(ncz_coll_next_id(&cfg, 1, NULL, NULL, NULL, got, sizeof(got))
              == NCZ_COLL_ERR_RANGE);
    }
    /* All rows disabled is also the empty case. */
    CHECK(ncz_coll_parse_text("saver = klein_gles3 disabled\n", &cfg, err, sizeof(err))
          == NCZ_COLL_ERR_EMPTY);
    /* prev_id pointing at a disabled (or unknown) row is still never picked:
     * sequential mode walks only the enabled rows. */
    CHECK(ncz_coll_parse_text("saver = blackhole_gles3 enabled\n"
                              "saver = xshadertoy_alienbeacon_gles3 disabled\n",
                              &cfg, err, sizeof(err)) == NCZ_COLL_OK);
    seq_check(&cfg, "xshadertoy_alienbeacon_gles3", "blackhole_gles3");
    seq_check(&cfg, "no_such_id", "blackhole_gles3");
    /* Only one enabled id: every prev value lands back on it. */
    CHECK(ncz_coll_parse_text("saver = blackhole_gles3\n"
                              "saver = klein_gles3 disabled\n",
                              &cfg, err, sizeof(err)) == NCZ_COLL_OK);
    seq_check(&cfg, "blackhole_gles3", "blackhole_gles3");
    seq_check(&cfg, "klein_gles3", "blackhole_gles3");

    /* --- malformed lines ---------------------------------------------------- */
    CHECK(ncz_coll_parse_text("nonsense\n", &cfg, err, sizeof(err)) == NCZ_COLL_ERR_SYNTAX);
    CHECK(strstr(err, "line 1") != NULL);
    CHECK(ncz_coll_parse_text("rotation_seconds = abc\n", &cfg, err, sizeof(err))
          == NCZ_COLL_ERR_SYNTAX);
    CHECK(ncz_coll_parse_text("rotation_seconds = 1\n", &cfg, err, sizeof(err))
          == NCZ_COLL_ERR_RANGE);
    CHECK(ncz_coll_parse_text("rotation_seconds = 99999999\n", &cfg, err, sizeof(err))
          == NCZ_COLL_ERR_RANGE);
    CHECK(ncz_coll_parse_text("saver = Bad-Id\n", &cfg, err, sizeof(err))
          == NCZ_COLL_ERR_SYNTAX);
    CHECK(ncz_coll_parse_text("saver = id with junk\n", &cfg, err, sizeof(err))
          == NCZ_COLL_ERR_SYNTAX);
    CHECK(ncz_coll_parse_text("saver = id maybe\n", &cfg, err, sizeof(err))
          == NCZ_COLL_ERR_SYNTAX);
    /* A second trailing token after the flag is rejected, not ignored. */
    CHECK(ncz_coll_parse_text("saver = id enabled disabled\n", &cfg, err, sizeof(err))
          == NCZ_COLL_ERR_SYNTAX);
    CHECK(ncz_coll_parse_text("mode = playlist\n", &cfg, err, sizeof(err))
          == NCZ_COLL_ERR_SYNTAX);
    /* Invalid pick mode is rejected, not silently treated as shuffle. */
    {
        unsigned int s = 1;
        char got[NCZ_COLL_ID_MAX];
        CHECK(ncz_coll_parse_text("saver = blackhole_gles3\n", &cfg, err, sizeof(err))
              == NCZ_COLL_OK);
        CHECK(ncz_coll_next_id(&cfg, 7, NULL, NULL, &s, got, sizeof(got))
              == NCZ_COLL_ERR_RANGE);
    }
    /* A buffer too small for the fallback id is an error, not truncation. */
    {
        unsigned int s = 1;
        char tiny[4];
        CHECK(ncz_coll_parse_text("# empty\n", &cfg, err, sizeof(err)) == NCZ_COLL_ERR_EMPTY);
        CHECK(ncz_coll_next_id(&cfg, 1, NULL, NULL, &s, tiny, sizeof(tiny))
              == NCZ_COLL_ERR_RANGE);
    }
    /* trim() on an all-whitespace line does not underflow. */
    CHECK(ncz_coll_parse_text("   \t  \nsaver = blackhole_gles3\n", &cfg, err, sizeof(err))
          == NCZ_COLL_OK);
    /* CRLF, comments, blank lines and defaults all behave.
     * Uppercase ids are malformed: engine ids are lowercase. */
    CHECK(ncz_coll_parse_text("saver = Upper_gles3\n", &cfg, err, sizeof(err))
          == NCZ_COLL_ERR_SYNTAX);
    {
        const char *crlf =
            "# c\r\n"
            "\r\n"
            "rotation_seconds=45\r\n"
            "saver = blackhole_gles3\r\n";
        CHECK(ncz_coll_parse_text(crlf, &cfg, err, sizeof(err)) == NCZ_COLL_OK);
        CHECK(cfg.count == 1 && cfg.rotation_seconds == 45);
    }
    /* A duplicate id is a malformed line: the second row is rejected. */
    CHECK(ncz_coll_parse_text("saver = blackhole_gles3\n"
                              "saver = blackhole_gles3 enabled\n",
                              &cfg, err, sizeof(err)) == NCZ_COLL_ERR_SYNTAX);
    CHECK(strstr(err, "duplicate") != NULL);
    /* A second trailing token after one flag is rejected, not ignored. */
    CHECK(ncz_coll_parse_text("saver = blackhole_gles3 enabled extra\n", &cfg,
                              err, sizeof(err)) == NCZ_COLL_ERR_SYNTAX);
    CHECK(strstr(err, "trailing junk") != NULL);
    /* Missing keys use defaults. */
    CHECK(ncz_coll_parse_text("saver = blackhole_gles3\n", &cfg, err, sizeof(err))
          == NCZ_COLL_OK);
    CHECK(cfg.rotation_seconds == 600 && cfg.shuffle == 0 && !cfg.have_seed);

    /* --- engine path building ------------------------------------------------ */
    {
        char path[NCZ_COLL_PATH_MAX];
        CHECK(ncz_coll_engine_path("/opt/ncz", "blackhole_gles3", 0, path, sizeof(path))
              == NCZ_COLL_OK);
        CHECK(!strcmp(path, "/opt/ncz/engines/blackhole_gles3"));
        CHECK(ncz_coll_engine_path("C:\\Program Files\\NCZ-OS", "blackhole_gles3", 1,
                                   path, sizeof(path)) == NCZ_COLL_OK);
        CHECK(!strcmp(path, "C:\\Program Files\\NCZ-OS/engines/blackhole_gles3.exe"));
        CHECK(ncz_coll_engine_path("/opt/ncz", "id", 0, path, 10) == NCZ_COLL_ERR_RANGE);
    }

    /* --- config path per platform --------------------------------------------- */
    {
        char path[NCZ_COLL_PATH_MAX];
        CHECK(ncz_coll_config_path(1, "%APPDATA%", NULL, path, sizeof(path)) == NCZ_COLL_OK);
        CHECK(strstr(path, "NCZ-OS/collection.conf") != NULL);
        CHECK(ncz_coll_config_path(1, NULL, NULL, path, sizeof(path)) == NCZ_COLL_ERR_RANGE);
        CHECK(ncz_coll_config_path(0, NULL, "/home/user", path, sizeof(path)) == NCZ_COLL_OK);
        CHECK(strstr(path, "NCZ-OS/collection.conf") != NULL);
#ifdef __APPLE__
        CHECK(strstr(path, "/Library/Application Support/") != NULL);
#endif
    }

    if (fails) {
        fprintf(stderr, "%d failures\n", fails);
        return 1;
    }
    printf("collection config: all checks passed\n");
    return 0;
}
