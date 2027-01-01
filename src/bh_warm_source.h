/* SPDX-License-Identifier: Apache-2.0 */
/* bh_warm_source.h - the fragment source of one warm-up variant.
 *
 * Why this exists
 * ---------------
 * A warm-up pass compiles the program a scene selects, so its fragment source
 * is the shipped blackhole.frag with the variant's defines block spliced in
 * after the #version line (the same place and the same order the engine's
 * load() uses, which is what makes a warm build and a live build hash to the
 * same program-cache key). gles3_blackhole.c owns that splice next to the GL
 * calls; this header owns the splice, so the bounds are written down in one
 * place and tests/test_bh_warm_source.c can prove them without a GPU.
 *
 * The contract the splice works to:
 *
 *   base   the file as SDL_LoadFile returned it: n bytes of content plus the
 *          NUL byte SDL appends, so base[n] == 0 and nothing past it is read.
 *   header the length of the first line including its newline, so the defines
 *          block goes in at base[header] and the tail starts at base[header].
 *
 * A header is only usable when the line it ended is inside the file, and a tail
 * is only copyable when it ends on the NUL SDL appended. The splice refuses
 * both, so its three copies can never read or write past either buffer, and the
 * allocation size is checked one step at a time before it is added.
 *
 * This file is pure logic: no GL, no SDL, no platform code. It builds and
 * unit-tests anywhere.
 */
#ifndef BH_WARM_SOURCE_H
#define BH_WARM_SOURCE_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The length of the first line of base, the newline included, or 0 when the
 * first line does not end inside the file: no newline at all, a newline in the
 * NUL byte SDL appended (the file is one line with no terminator), or a header
 * that would reach past the content. Every refusal is the same mistake -- a
 * shader that does not start with a #version line -- so the caller reports one
 * message for all of them. */
static inline size_t ncz_warm_header_len(const char *base, size_t n)
{
    if (!base) return 0;
    const char *nl = strchr(base, '\n');
    /* The newline must be inside the content, not the terminator SDL added. */
    if (!nl || (size_t)(nl - base) + 1 > n) return 0;
    size_t header = (size_t)(nl - base) + 1;
    /* header <= n here, so header + 1 cannot wrap and the tail below always
     * has at least the NUL byte to copy. */
    return header;
}

/* The size of the spliced source, or 0 when it cannot be built. dl is the
 * length of the defines block, which never counts its own terminator. */
static inline size_t ncz_warm_splice_size(size_t n, size_t header, size_t dl)
{
    /* The tail is base[header .. n], the content after the #version line plus
     * the NUL SDL appended; header > n would read past the file. */
    if (header > n) return 0;
    /* n + dl + 1 bytes: the whole file, the defines block, and the terminator
     * of the result. The addition is done one step at a time, so a huge n or dl
     * refuses instead of wrapping: a wider type would not help on a 64-bit
     * target, where it is the same width as size_t, and SIZE_MAX - dl - 1 wraps
     * when dl is huge. */
    if (n > SIZE_MAX - 1) return 0;
    size_t want = n + 1;
    if (dl > SIZE_MAX - want) return 0;
    want += dl;
    /* A source this large is never built and malloc would refuse it anyway;
     * refusing a zero size keeps one rule for "does not fit", and the copies
     * below never run on a refused size. */
    if (!want) return 0;
    return want;
}

/* Build the fragment source of one variant: the whole file with the defines
 * block spliced in after its #version line, terminated once. Returns the source
 * the caller frees, or NULL when the file does not start with a #version line
 * that ends inside it, when the source would not fit, or when the allocation
 * failed. Nothing is written when this returns NULL. */
static inline char *ncz_warm_splice(const char *base, size_t n, const char *defines)
{
    if (!base || !defines) return NULL;
    size_t header = ncz_warm_header_len(base, n);
    if (!header) return NULL;
    size_t dl = strlen(defines);
    size_t want = ncz_warm_splice_size(n, header, dl);
    if (!want) return NULL;
    char *frag = (char *)malloc(want);
    if (!frag) return NULL;
    /* The three copies, each inside the buffer the size above was checked
     * against: the #version line, the defines block, then the rest of the file
     * down to and including the NUL SDL appended. */
    memcpy(frag, base, header);
    memcpy(frag + header, defines, dl);
    memcpy(frag + header + dl, base + header, n - header + 1);
    return frag;
}

#ifdef __cplusplus
}
#endif

#endif /* BH_WARM_SOURCE_H */