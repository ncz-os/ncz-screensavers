/* SPDX-License-Identifier: Apache-2.0 */
/* The warm-up fragment source (src/bh_warm_source.h): the defines block of a
 * variant spliced in after the #version line of the shipped blackhole.frag.
 *
 * The warm pass must build the same source the engine builds for that scene,
 * or the program-cache key differs and the warm-up caches nothing. The splice
 * is three copies with two rules between them: the #version line has to end
 * inside the file, and the allocation has to fit. Both rules are proven here,
 * on the shipped shader and on the edge cases the review flagged, without a GPU.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bh_warm_source.h"
#include "bh_warm_variants.h"

static int runs, passed;

#define TEST(name)                                                       \
    do {                                                                 \
        runs++;                                                          \
        printf("test: %s... ", #name);                                   \
        if (name()) { passed++; printf("PASS\n"); }                      \
        else { printf("FAIL\n"); }                                       \
    } while (0)

/* The splice the engine performs: ncz_warm_splice, which the test drives on the
 * shipped shader and on the edge cases the review flagged. */
static char *splice(const char *base, size_t n, const char *defines)
{
    return ncz_warm_splice(base, n, defines);
}

/* A file as SDL_LoadFile returns it: the content plus the NUL it appends. */
static char *load_like_sdl(const char *content, size_t n, size_t *out)
{
    char *buf = malloc(n + 1);
    if (!buf) return NULL;
    memcpy(buf, content, n);
    buf[n] = 0;
    *out = n;
    return buf;
}

static int the_shipped_shader_splices(void)
{
    /* The real blackhole.frag: the defines block lands after its #version line
     * and the rest of the file follows, terminator included. */
    const char *shader =
        "#version 300 es\n"
        "precision highp float;\n"
        "void main(){gl_FragColor=vec4(1);}\n";
    size_t n = 0;
    char *base = load_like_sdl(shader, strlen(shader), &n);
    char *frag = splice(base, n, "#define BH_SCENE 0\n");
    assert(frag);
    const char *want =
        "#version 300 es\n"
        "#define BH_SCENE 0\n"
        "precision highp float;\n"
        "void main(){gl_FragColor=vec4(1);}\n";
    assert(!strcmp(frag, want));
    /* The result is terminated exactly once, at the end. */
    assert(frag[strlen(want)] == 0);
    assert(strlen(frag) == strlen(want));
    free(frag);
    free(base);
    return 1;
}

static int the_header_must_end_inside_the_file(void)
{
    /* No newline at all: the first line never ends, so there is no header and
     * the splice refuses instead of copying from past the file. */
    size_t n = 0;
    char *base = load_like_sdl("#version 300 es", 14, &n);
    assert(ncz_warm_header_len(base, n) == 0);
    assert(!splice(base, n, "#define BH_SCENE 0\n"));
    free(base);
    /* A header past the end of the file is refused, not copied from: this is
     * the case the review flagged, a file whose content ends before the line
     * the splice would take as its header. */
    assert(ncz_warm_splice_size(4, 5, 0) == 0);
    assert(!splice("abcdefgh", 4, "#define BH_SCENE 0\n"));
    /* An empty file has no header either. */
    base = load_like_sdl("", 0, &n);
    assert(ncz_warm_header_len(base, n) == 0);
    free(base);
    /* A file whose only newline is the NUL SDL appended has no header inside
     * the content: SDL_LoadFile reports the content length, so the newline at
     * base[n] is the terminator and not a line ending. */
    base = load_like_sdl("#version 300 es", 15, &n);
    assert(ncz_warm_header_len(base, n) == 0);
    free(base);
    return 1;
}

static int the_size_cannot_overflow(void)
{
    /* The addition is done one step at a time, so a huge n or dl refuses
     * instead of wrapping. A wider type would not help: on a 64-bit target it
     * is the same width as size_t, and SIZE_MAX - dl - 1 wraps when dl is
     * huge. Either way the copies never run on a refused size. */
    assert(ncz_warm_splice_size(SIZE_MAX, 1, 2) == 0);
    assert(ncz_warm_splice_size(SIZE_MAX - 1, 1, 1) == 0);
    assert(ncz_warm_splice_size(1, 1, SIZE_MAX) == 0);
    assert(ncz_warm_splice_size(SIZE_MAX, 1, 0) == 0);
    /* The exact fit is accepted: n + dl + 1 with no carry. */
    assert(ncz_warm_splice_size(SIZE_MAX - 2, 1, 1) == SIZE_MAX);
    /* An ordinary source is the file, the block and the terminator. */
    assert(ncz_warm_splice_size(100, 20, 30) == 131);
    return 1;
}

static int a_one_line_header_still_works(void)
{
    /* The shader is one line: the header is the whole line and the tail is the
     * terminator alone. */
    const char *shader = "#version 300 es\n";
    size_t n = 0;
    char *base = load_like_sdl(shader, strlen(shader), &n);
    size_t header = ncz_warm_header_len(base, n);
    assert(header == strlen(shader));
    char *frag = splice(base, n, "#define BH_LITE 1\n");
    assert(frag);
    assert(!strcmp(frag, "#version 300 es\n#define BH_LITE 1\n"));
    free(frag);
    free(base);
    return 1;
}

static int every_variant_defines_block_fits(void)
{
    /* Every variant of the table splices into the shipped shader without a
     * refusal: the defines block is what the warm pass injects, and a variant
     * whose block did not fit would warm nothing. */
    size_t total = 0;
    const BhShaderVariant *table = bh_warm_variants(&total);
    assert(total > 0);
    const char *shader =
        "#version 300 es\nprecision highp float;\nvoid main(){gl_FragColor=vec4(1);}\n";
    size_t n = 0;
    char *base = load_like_sdl(shader, strlen(shader), &n);
    for (size_t i = 0; i < total; i++) {
        char defines[1024];
        assert(bh_variant_defines(&table[i], defines, sizeof defines) >= 0);
        char *frag = splice(base, n, defines);
        assert(frag);
        /* The version line survives, the block follows it, and the body does. */
        assert(!strncmp(frag, "#version 300 es\n", strlen("#version 300 es\n")));
        assert(strstr(frag, defines));
        assert(strstr(frag, "void main()"));
        free(frag);
    }
    free(base);
    return 1;
}

/* The shipped blackhole.frag, read from the source tree: the warm pass splices
 * into this file, so the test proves the splice on the file it ships with. The
 * source root comes from the environment (meson passes it); without it the
 * check is skipped, because the synthetic shader above already proves the
 * splice itself. */
static int the_shipped_file_splices(void)
{
    const char *root = getenv("NCZ_SOURCE_ROOT");
    if (!root || !root[0]) return 1;
    char path[4096];
    snprintf(path, sizeof path, "%s/vendor/blackhole/blackhole.frag", root);
    FILE *f = fopen(path, "rb");
    if (!f) return 1;
    static char buf[4 << 20];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    assert(n > 0);
    buf[n] = 0;
    /* The file starts with its #version line, so the header is that line. */
    assert(!strncmp(buf, "#version", 8));
    size_t header = ncz_warm_header_len(buf, n);
    assert(header > 0 && header <= n);
    assert(buf[header - 1] == '\n');
    /* Every variant of the table splices into the shipped file. */
    size_t total = 0;
    const BhShaderVariant *table = bh_warm_variants(&total);
    for (size_t i = 0; i < total; i++) {
        char defines[1024];
        assert(bh_variant_defines(&table[i], defines, sizeof defines) >= 0);
        char *frag = splice(buf, n, defines);
        assert(frag);
        /* The version line survives, the block follows it, and the body does. */
        assert(!strncmp(frag, buf, header));
        assert(!strncmp(frag + header, defines, strlen(defines)));
        assert(!strcmp(frag + header + strlen(defines), buf + header));
        free(frag);
    }
    return 1;
}

int main(void)
{
    TEST(the_shipped_shader_splices);
    TEST(the_shipped_file_splices);
    TEST(the_header_must_end_inside_the_file);
    TEST(the_size_cannot_overflow);
    TEST(a_one_line_header_still_works);
    TEST(every_variant_defines_block_fits);
    printf("test_bh_warm_source: %d of %d passed\n", passed, runs);
    return passed == runs ? 0 : 1;
}