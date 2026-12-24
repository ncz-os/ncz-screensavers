/* SPDX-License-Identifier: Apache-2.0 */
/* bh_draw_guard.c - LD_PRELOAD check for tools/tests/test_blackhole_voxel.py.
 *
 * A draw with an enabled vertex array that has neither a buffer nor a client
 * pointer reads address zero. Some drivers skip it quietly (Mesa), others
 * crash (NVIDIA), so a picture-based test cannot see it. This stops the
 * process at the draw call on any driver. */
#define _GNU_SOURCE
#include <GLES3/gl3.h>
#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>

static void check(void)
{
    static int said;
    if (!said) {
        said = 1;
        fprintf(stderr, "draw-guard: active\n");
    }
    GLint attributes = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &attributes);
    for (GLuint i = 0; i < (GLuint)attributes; i++) {
        GLint enabled = 0, buffer = 0;
        void *pointer = NULL;
        glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &enabled);
        if (!enabled) continue;
        glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &buffer);
        glGetVertexAttribPointerv(i, GL_VERTEX_ATTRIB_ARRAY_POINTER, &pointer);
        if (!buffer && !pointer) {
            fprintf(stderr, "draw-guard: draw with a null client array (attribute %u)\n", i);
            _exit(86);
        }
    }
}

void glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
    static void (*next)(GLenum, GLint, GLsizei);
    if (!next) *(void **)&next = dlsym(RTLD_NEXT, "glDrawArrays");
    if (!next) { fprintf(stderr, "draw-guard: no glDrawArrays\n"); _exit(87); }
    check();
    next(mode, first, count);
    /* Say once that the cell draw was reached: many points in one call. */
    static int cells;
    if (!cells && mode == GL_POINTS && count >= 1000) {
        cells = 1;
        fprintf(stderr, "draw-guard: cell draw\n");
    }
}

void glDrawArraysInstanced(GLenum mode, GLint first, GLsizei count, GLsizei instances)
{
    static void (*next)(GLenum, GLint, GLsizei, GLsizei);
    if (!next) *(void **)&next = dlsym(RTLD_NEXT, "glDrawArraysInstanced");
    if (!next) { fprintf(stderr, "draw-guard: no glDrawArraysInstanced\n"); _exit(87); }
    check();
    next(mode, first, count, instances);
    /* Say once that the cube draw itself was reached: 36 vertices per cube.
     * A surfaceless live run has no default framebuffer to read back. */
    static int cubes;
    if (!cubes && mode == GL_TRIANGLES && count == 36 && instances > 0) {
        cubes = 1;
        fprintf(stderr, "draw-guard: cube draw\n");
    }
}
