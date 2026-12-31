/* SPDX-License-Identifier: Apache-2.0 */
/* ncz_uniform_gl.h - the GL side of the uniform-location cache.
 *
 * ncz_render.h holds the cache itself (pure state plus an NczUniformLookupFn
 * hook) so it can be unit-tested without a context. This header is the one
 * piece that needs GL: it provides the hook that calls glGetUniformLocation.
 *
 * A hack that already used #include "ncz_gl.h" / cs_common.h (i.e. every GLES3
 * saver) only has to do:
 *
 *     static NczUniformCache u;                  // per saver instance
 *     ncz_uniform_gl_init(&u, NULL, 0);          // once, after the programs link
 *     ...
 *     glUniformMatrix4fv(ncz_uniform(&u, prog, "uP"), 1, GL_FALSE, P.m);
 *
 * and, on relink or context loss,
 *
 *     ncz_uniform_invalidate(&u, prog);          // one program
 *     ncz_uniform_invalidate_all(&u);            // new context
 *
 * The lookup is only issued for a (program, name) pair the cache has not seen:
 * the cache never binds a program, so the caller's glUseProgram() still has to
 * select the program the location belongs to, exactly as before. The
 * test-side stub lives in tests/uniform_gl_stub.c.
 */
#ifndef NCZ_UNIFORM_GL_H
#define NCZ_UNIFORM_GL_H

#include "ncz_gl.h"
#include "ncz_render.h"

/* glGetUniformLocation through the NczUniformLookupFn signature: `ctx` is
 * unused (the query is keyed by the program id in `prog`). */
static int ncz_uniform_gl_lookup(void *ctx, unsigned int prog, const char *name) {
    (void)ctx;
    return glGetUniformLocation((GLuint)prog, name);
}

/* Initialise `c` with the GL query hook. `entries`/`capacity` may be NULL/0 to
 * use the table embedded in `c` itself (NCZ_UNIFORM_CACHE_MAX entries), which
 * is what every saver in the tree does; the cache never shares storage with
 * another cache. Call it after the saver's programs are linked (the cache does
 * not query anything until the first ncz_uniform()) and again after a context
 * loss (that drops every cached location). */
static void ncz_uniform_gl_init(NczUniformCache *c, NczUniformEntry *entries,
                                int capacity) {
    ncz_uniform_init(c, ncz_uniform_gl_lookup, NULL, entries, capacity);
}

#endif
