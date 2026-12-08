/* SPDX-License-Identifier: Apache-2.0 */
/* bh_capture_gl.c - the GL half of the capture layer: the glGetUniformLocation
 * wrapper (which fills the location->name map in bh_capture.c) and the
 * glUniform wrappers.
 *
 * Every wrapper ALWAYS forwards to the real GL call first; the capture is
 * bookkeeping only, so behaviour and output never change with capture on or
 * off. The engine's translation unit (gles3_blackhole.c) renames the calls
 * with #defines; the wrapper bodies live HERE, compiled without those
 * #defines, so the glUniform1f() and friends inside this file ARE the real
 * GL entry points (the unit test links counting stubs for them). */
#include "bh_capture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- the sink the engine's wrappers share ------------------------------------ */

static BhcSink g_bhc_sink;
static int g_bhc_dumped; /* the one-time dump has run */

BhspTable *bh_cap_table(void) { return &g_bhc_sink.table; }

int bh_cap_init(void) {
    const char *e = getenv("NCZ_BH_CAPTURE_FRAMES");
    g_bhc_sink.on = e && *e && strcmp(e, "0") ? 1 : 0;
    return g_bhc_sink.on;
}

void bh_cap_arm_first_draw(void) {
    /* The engine calls this at the first draw of the main program: every
     * upload path (main program, infall program, sprite pass) is live by
     * then, so the snapshot is complete from here on. */
    g_bhc_sink.on = 1;
}

int bh_cap_enabled(void) { return g_bhc_sink.on; }

void bh_cap_dump_once(void) {
    static int calls;
    if (g_bhc_dumped) return;
    const char *path = getenv("NCZ_BH_DUMP_SPEC_TABLE");
    if (!path || !*path) return;
    /* Armed at the end of the first draw: let NCZ_BH_CAPTURE_FRAMES (default
     * 2) further full frames upload before the table is written. */
    const char *fe = getenv("NCZ_BH_CAPTURE_FRAMES");
    int frames = fe && *fe ? atoi(fe) : 2;
    if (frames < 1) frames = 1;
    if (++calls <= frames) return;
    g_bhc_dumped = 1;
    FILE *fp = fopen(path, "w");
    if (!fp) { fprintf(stderr, "blackhole: cannot open NCZ_BH_DUMP_SPEC_TABLE=%s\n", path); return; }
    bhc_dump_reference(&g_bhc_sink.table, fp);
    fclose(fp);
    fprintf(stderr, "blackhole: spec table dumped to %s (%zu entries)\n", path, g_bhc_sink.table.n);
}

/* ---- the wrappers ------------------------------------------------------------- */

/* Record one upload under the location's name. `kind` is BHSP_F32 for the
 * float/vec forms and BHSP_I32 for the int forms (a sampler is a glUniform1i
 * to a sampler uniform: recorded as int; the rewrite never bakes sampler
 * declarations, so this is harmless). */
static GLuint g_bhc_target; /* 0 = record every program */
void bh_cap_set_target(GLuint program) { g_bhc_target = program; }

/* A uniform the linker dropped (baked into a const) has no real location.
 * While capture is on the wrapper hands the engine a virtual location for it
 * and forwards -1 to GL, so the engine keeps uploading the live value and the
 * drift monitor can still see it. Real locations are small; virtual ones sit
 * far above them. */
#define BHC_VLOC_BASE 0x40000000
static GLint g_bhc_vseq;
/* Names that resolved to a real location in some program. Only those get a
 * virtual location later: a name the shader never declared must still answer
 * -1 (the engine uses that to skip optional passes). */
#define BHC_SEEN_MAX 512
static char g_bhc_seen[BHC_SEEN_MAX][64];
static int g_bhc_nseen;
static int bhc_seen(const char *name) {
    for (int i = 0; i < g_bhc_nseen; i++)
        if (!strcmp(g_bhc_seen[i], name)) return 1;
    return 0;
}
static void bhc_mark_seen(const char *name) {
    if (g_bhc_nseen >= BHC_SEEN_MAX || strlen(name) >= sizeof g_bhc_seen[0] || bhc_seen(name)) return;
    strcpy(g_bhc_seen[g_bhc_nseen++], name);
}
static GLint bhc_real(GLint loc) { return loc >= BHC_VLOC_BASE ? -1 : loc; }

static void bhc_record(GLuint program, GLint loc, BhspKind kind, const float v[4], int n) {
    if (!g_bhc_sink.on || loc < 0) return;
    if (g_bhc_target && program != g_bhc_target) return;
    const char *name = bh_cap_map_name(program, loc);
    if (name) bhc_sink_store(&g_bhc_sink, name, kind, v, n);
}

static GLuint g_bhc_cur;
void bh_cap_glUseProgram(GLuint program) {
    g_bhc_cur = program;
    glUseProgram(program);
}

GLint bh_cap_glGetUniformLocation(GLuint program, const GLchar *name) {
    GLint loc = glGetUniformLocation(program, name);
    if (name && name[0] && !strchr(name, '[')) {
        if (loc >= 0) {
            bh_cap_map_set(program, loc, name);
            bhc_mark_seen(name);
        } else if (g_bhc_sink.on && bhc_seen(name)) {
            GLint v = BHC_VLOC_BASE + (g_bhc_vseq++ & 0xFFFFFF);
            if (bh_cap_map_set(program, v, name)) loc = v;
        }
    }
    return loc;
}

/* The value wrappers: the map lookup needs the program id, which a glUniform*
 * call does not carry. The wrappers therefore record under every program the
 * location was mapped to; the name is the same either way (the engine queries
 * the same name on both programs), and the sink is keyed by name, so a
 * duplicate record is idempotent. */
#define BHC_FOREACH_PROGRAM(lobjc, body)                      \
    for (int bhc_i = 0; bhc_i < BHC_MAP_MAX; bhc_i++) {       \
        const BhcEntry *bhc_e = &bh_cap_map[bhc_i];           \
        (void)bhc_e;                                          \
        if (!bhc_e->used || bhc_e->loc != (lobjc) ||             \
            bhc_e->program != g_bhc_cur) continue;                \
        body;                                                 \
    }

void bh_cap_glUniform1f(GLint location, GLfloat v0) {
    glUniform1f(bhc_real(location), v0);
    float v[4] = {v0, 0, 0, 0};
    BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_F32, v, 1));
}

void bh_cap_glUniform2f(GLint location, GLfloat v0, GLfloat v1) {
    glUniform2f(bhc_real(location), v0, v1);
    float v[4] = {v0, v1, 0, 0};
    BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_F32, v, 2));
}

void bh_cap_glUniform3f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2) {
    glUniform3f(bhc_real(location), v0, v1, v2);
    float v[4] = {v0, v1, v2, 0};
    BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_F32, v, 3));
}

void bh_cap_glUniform4f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3) {
    glUniform4f(bhc_real(location), v0, v1, v2, v3);
    float v[4] = {v0, v1, v2, v3};
    BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_F32, v, 4));
}

void bh_cap_glUniform1i(GLint location, GLint v0) {
    glUniform1i(bhc_real(location), v0);
    float v[4] = {(float)v0, 0, 0, 0};
    BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_I32, v, 1));
}

void bh_cap_glUniform2i(GLint location, GLint v0, GLint v1) {
    glUniform2i(bhc_real(location), v0, v1);
    float v[4] = {(float)v0, (float)v1, 0, 0};
    BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_I32, v, 2));
}

void bh_cap_glUniform3i(GLint location, GLint v0, GLint v1, GLint v2) {
    glUniform3i(bhc_real(location), v0, v1, v2);
    float v[4] = {(float)v0, (float)v1, (float)v2, 0};
    BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_I32, v, 3));
}

void bh_cap_glUniform4i(GLint location, GLint v0, GLint v1, GLint v2, GLint v3) {
    glUniform4i(bhc_real(location), v0, v1, v2, v3);
    float v[4] = {(float)v0, (float)v1, (float)v2, (float)v3};
    BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_I32, v, 4));
}

/* The fv/iv forms: only count==1 is captured (count>1 is an array upload;
 * arrays are never baked). */
void bh_cap_glUniform1fv(GLint location, GLsizei count, const GLfloat *value) {
    glUniform1fv(bhc_real(location), count, value);
    if (count == 1 && value) {
        float v[4] = {value[0], 0, 0, 0};
        BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_F32, v, 1));
    }
}

void bh_cap_glUniform2fv(GLint location, GLsizei count, const GLfloat *value) {
    glUniform2fv(bhc_real(location), count, value);
    if (count == 1 && value) {
        float v[4] = {value[0], value[1], 0, 0};
        BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_F32, v, 2));
    }
}

void bh_cap_glUniform3fv(GLint location, GLsizei count, const GLfloat *value) {
    glUniform3fv(bhc_real(location), count, value);
    if (count == 1 && value) {
        float v[4] = {value[0], value[1], value[2], 0};
        BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_F32, v, 3));
    }
}

void bh_cap_glUniform4fv(GLint location, GLsizei count, const GLfloat *value) {
    glUniform4fv(bhc_real(location), count, value);
    if (count == 1 && value) {
        float v[4] = {value[0], value[1], value[2], value[3]};
        BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_F32, v, 4));
    }
}

void bh_cap_glUniform1iv(GLint location, GLsizei count, const GLint *value) {
    glUniform1iv(bhc_real(location), count, value);
    if (count == 1 && value) {
        float v[4] = {(float)value[0], 0, 0, 0};
        BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_I32, v, 1));
    }
}

void bh_cap_glUniform2iv(GLint location, GLsizei count, const GLint *value) {
    glUniform2iv(bhc_real(location), count, value);
    if (count == 1 && value) {
        float v[4] = {(float)value[0], (float)value[1], 0, 0};
        BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_I32, v, 2));
    }
}

void bh_cap_glUniform3iv(GLint location, GLsizei count, const GLint *value) {
    glUniform3iv(bhc_real(location), count, value);
    if (count == 1 && value) {
        float v[4] = {(float)value[0], (float)value[1], (float)value[2], 0};
        BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_I32, v, 3));
    }
}

void bh_cap_glUniform4iv(GLint location, GLsizei count, const GLint *value) {
    glUniform4iv(bhc_real(location), count, value);
    if (count == 1 && value) {
        float v[4] = {(float)value[0], (float)value[1], (float)value[2], (float)value[3]};
        BHC_FOREACH_PROGRAM(location, bhc_record(bhc_e->program, location, BHSP_I32, v, 4));
    }
}