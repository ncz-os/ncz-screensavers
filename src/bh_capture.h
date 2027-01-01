/* SPDX-License-Identifier: Apache-2.0 */
/* bh_capture.h - capture layer over the engine's GL uniform uploads.
 *
 * Step 2a of the uniform specialization: capture every uniform value the
 * engine uploads (name, kind, components) into a BhspTable, so a later step
 * can bake the values that never change. NOTHING changes behaviour here:
 * every wrapper forwards to the real GL call unconditionally, and capture is
 * OFF by default (NCZ_BH_CAPTURE_FRAMES=1 turns it on for the first draw of
 * the main program).
 *
 * Two files: src/bh_capture.c is the pure half (the location->name map and
 * the table sink; no GL, unit-tested everywhere) and src/bh_capture_gl.c is
 * the GL half (the glGetUniformLocation wrapper that fills the map and the
 * glUniform wrappers; linked against the real GL in the engine and against
 * counting stubs in tests/test_bh_capture.c).
 *
 * The engine (gles3_blackhole.c) renames the calls it wants captured inside
 * its own translation unit only:
 *   #define glGetUniformLocation bh_cap_glGetUniformLocation
 *   #define glUniform1f          bh_cap_glUniform1f   (etc.)
 * so the real entry points stay reachable under the bh_cap_gl* names and the
 * engine never sees a conflicting declaration. */
#ifndef BH_CAPTURE_H
#define BH_CAPTURE_H

#include "bh_specialize.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* ---- the pure half (no GL) ------------------------------------------------ */

/* The GL handle types the map and the wrappers speak, defined here as
 * fixed-width integers so the pure half needs no GL header (the GL half
 * includes <GLES3/gl32.h>, whose GLuint/GLint are the same widths). */
typedef uint32_t BhcGLuint;
typedef int32_t BhcGLint;
typedef int32_t BhcGLsizei;

/* Map from (program id, uniform location) to uniform name. A location of -1
 * (the driver's "not found") is never recorded. The engine deletes programs
 * only at teardown, so live program ids never reuse a location: a fixed
 * table of entries is enough. */
#define BHC_MAP_MAX 512

typedef struct {
    int used;
    BhcGLuint program;
    BhcGLint loc;
    char name[64];
} BhcEntry;

void bh_cap_map_init(void);
/* Record the name for a location. Returns 0 when the map is full. */
int bh_cap_map_set(BhcGLuint program, BhcGLint loc, const char *name);
/* Look the name up; NULL when unknown. */
const char *bh_cap_map_name(BhcGLuint program, BhcGLint loc);
/* Forget every entry (tests). */
void bh_cap_map_reset(void);
/* Drop every entry recorded under `program` (call when the engine deletes a
 * program: locations are per-program indices, so a live program reuses the
 * same small numbers for different names, and stale entries would attribute
 * the new program's uploads to the dead program's names). */
void bh_cap_map_drop_program(BhcGLuint program);

/* The capture sink: one BhspTable plus the on/off flag. */
typedef struct {
    BhspTable table;
    int on;
} BhcSink;

void bhc_sink_init(BhcSink *s);
void bhc_sink_free(BhcSink *s);
int bhc_sink_enabled(const BhcSink *s);
void bhc_sink_enable(BhcSink *s, int on);
void bhc_sink_disable(BhcSink *s);
/* Store one value under `name` when capture is on. Skips array names ('['),
 * more than 4 components, NULL/empty names and a full table. Returns 1 when
 * the value was stored. */
int bhc_sink_store(BhcSink *s, const char *name, BhspKind kind, const float v[4], int n);
/* Reference-dump format (the evidence-dir dumps/u-frameNN.txt one):
 * "name type count v0 v1 ...", one line per entry in table order. type is
 * the GL enum of the upload (0x1406 float, 0x8b50 vec2, 0x8b51 vec3,
 * 0x8b52 vec4, 0x1404 int). Returns the number of lines, or -1 on failure. */
int bhc_dump_reference(const BhspTable *t, FILE *fp);

/* ---- the GL half ------------------------------------------------------------- */

/* The GL half (src/bh_capture_gl.c) and the engine's translation unit include
 * a GLES3 header before this header; the pure half (src/bh_capture.c and its
 * unit test) does not, and defines the GL types itself above. */
#ifdef __has_include
#if __has_include(<GLES3/gl32.h>)
#include <GLES3/gl32.h>
#endif
#endif

/* When no GLES3 header was reachable (the pure half's unit test), declare
 * the GL entry points the wrappers forward to with the same fixed-width
 * types the pure half uses. The test supplies the definitions. */
/* Not with a GL header: a second declaration would drop its import attribute on
 * Windows, where the calls must go through the import pointers (bh_gl_win32.c). */
#if !defined(GL_ES_VERSION_2_0) && !defined(GL_VERSION_ES_CM_1_0)
typedef BhcGLuint GLuint;
typedef BhcGLint GLint;
typedef BhcGLsizei GLsizei;
typedef float GLfloat;
typedef char GLchar;
GLint glGetUniformLocation(GLuint program, const GLchar *name);
void glUseProgram(GLuint program);
void glUniform1f(GLint location, GLfloat v0);
void glUniform2f(GLint location, GLfloat v0, GLfloat v1);
void glUniform3f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2);
void glUniform4f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3);
void glUniform1i(GLint location, GLint v0);
void glUniform2i(GLint location, GLint v0, GLint v1);
void glUniform3i(GLint location, GLint v0, GLint v1, GLint v2);
void glUniform4i(GLint location, GLint v0, GLint v1, GLint v2, GLint v3);
void glUniform1fv(GLint location, GLsizei count, const GLfloat *value);
void glUniform2fv(GLint location, GLsizei count, const GLfloat *value);
void glUniform3fv(GLint location, GLsizei count, const GLfloat *value);
void glUniform4fv(GLint location, GLsizei count, const GLfloat *value);
void glUniform1iv(GLint location, GLsizei count, const GLint *value);
void glUniform2iv(GLint location, GLsizei count, const GLint *value);
void glUniform3iv(GLint location, GLsizei count, const GLint *value);
void glUniform4iv(GLint location, GLsizei count, const GLint *value);
#endif

/* The pure half declares the map (defined in src/bh_capture.c); the GL half
 * uses it from the wrappers below. */
extern BhcEntry bh_cap_map[BHC_MAP_MAX];

/* The engine's one-time init: reads NCZ_BH_CAPTURE_FRAMES (default 0) and
 * arms capture. Returns 1 when capture is on. */
/* Wrapper for glUseProgram: the capture records an upload only for the
 * program bound at that moment (location indices are per program, so a
 * location alone would attribute other programs' uploads to wrong names). */
void bh_cap_glUseProgram(BhcGLuint program);
/* Record uploads only for this program (the engine's main program; set it in
 * the bind path, 0 = every program). Other programs reuse uniform names such
 * as "size" with different values and would overwrite the table. */
void bh_cap_set_target(BhcGLuint program);
int bh_cap_init(void);
/* The engine's snapshot table (bhsp_table_init'ed; the later step reads it). */
BhspTable *bh_cap_table(void);
/* Turn capture on for the first draw (engine hook). */
void bh_cap_arm_first_draw(void);
/* One-time debug dump: when NCZ_BH_DUMP_SPEC_TABLE=<file> is set, writes the
 * capture table in the reference format once. */
void bh_cap_dump_once(void);
/* Test/diagnostic accessor: is capture on right now? */
int bh_cap_enabled(void);

/* The wrappers. Each ALWAYS forwards to the real GL call first (or, in the
 * unit test, to the counting stub); the capture is bookkeeping only. The
 * parameters are the GL types (GLuint/GLint/...); this header's GL section
 * is included by the GL half and by tests that include a GL header. */
GLint bh_cap_glGetUniformLocation(GLuint program, const GLchar *name);
void bh_cap_glUniform1f(GLint location, GLfloat v0);
void bh_cap_glUniform2f(GLint location, GLfloat v0, GLfloat v1);
void bh_cap_glUniform3f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2);
void bh_cap_glUniform4f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3);
void bh_cap_glUniform1i(GLint location, GLint v0);
void bh_cap_glUniform2i(GLint location, GLint v0, GLint v1);
void bh_cap_glUniform3i(GLint location, GLint v0, GLint v1, GLint v2);
void bh_cap_glUniform4i(GLint location, GLint v0, GLint v1, GLint v2, GLint v3);
void bh_cap_glUniform1fv(GLint location, GLsizei count, const GLfloat *value);
void bh_cap_glUniform2fv(GLint location, GLsizei count, const GLfloat *value);
void bh_cap_glUniform3fv(GLint location, GLsizei count, const GLfloat *value);
void bh_cap_glUniform4fv(GLint location, GLsizei count, const GLfloat *value);
void bh_cap_glUniform1iv(GLint location, GLsizei count, const GLint *value);
void bh_cap_glUniform2iv(GLint location, GLsizei count, const GLint *value);
void bh_cap_glUniform3iv(GLint location, GLsizei count, const GLint *value);
void bh_cap_glUniform4iv(GLint location, GLsizei count, const GLint *value);

#endif /* BH_CAPTURE_H */