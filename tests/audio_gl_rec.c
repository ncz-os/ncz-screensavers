/* SPDX-License-Identifier: Apache-2.0 */
/* Recording GL stubs for tests/test_audio_uniforms.c.
 *
 * glGetUniformLocation() derives a location from the program and the name so
 * the test can tell which program a glUniform* call was aimed at:
 *   location = program * 16 + slot,   slot 1..5 = audio/beat/on/wave/phase,
 *   0 = "name not found" (a negative location, as a real driver reports for
 *   an unused uniform, is what the caller skips either way).
 * Every glUniform* call is appended to a log the test inspects. */
#include <GLES3/gl32.h>

#include <string.h>

#define REC_MAX 4096

typedef struct {
    char  kind;      /* '4' = vec4, '2' = vec2, 'i' = int, 'v' = vecN */
    GLint loc;
    int   count;
    float val[4];
} Rec;

static Rec g_rec[REC_MAX];
static int g_nrec;

static int slot_for(const GLchar *name) {
    if (!name) return 0;
    if (!strcmp(name, "u_ncz_audio")) return 1;
    if (!strcmp(name, "u_ncz_beat")) return 2;
    if (!strcmp(name, "u_ncz_audio_on")) return 3;
    if (!strcmp(name, "u_ncz_wave")) return 4;
    if (!strcmp(name, "u_ncz_audio_phase")) return 5;
    return 0;
}

GLint glGetUniformLocation(GLuint program, const GLchar *name) {
    int slot = slot_for(name);
    if (!slot) return -1;
    return (GLint)(program * 16u + (GLuint)slot);
}

/* Record one upload. `count` may exceed the 4 values kept per record (a wave
 * upload passes the buffer length): only the first four are stored, and the
 * loop bound is the record's own array, so no caller can write past it. */
#define REC_VALS 4
static void push(char kind, GLint loc, int count, const float *v) {
    if (g_nrec >= REC_MAX) return;
    Rec *r = &g_rec[g_nrec++];
    r->kind = kind;
    r->loc = loc;
    r->count = count;
    for (int i = 0; i < REC_VALS; i++)
        r->val[i] = (v && i < count) ? v[i] : 0.f;
}

void glUniform4f(GLint location, GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
    float v[4] = {x, y, z, w};
    push('4', location, 4, v);
}
void glUniform2f(GLint location, GLfloat x, GLfloat y) {
    float v[2] = {x, y};
    push('2', location, 2, v);
}
void glUniform1i(GLint location, GLint v0) {
    float v[1] = {(float)v0};
    push('i', location, 1, v);
}
void glUniform1fv(GLint location, GLsizei count, const GLfloat *value) {
    push('v', location, (int)count, value);
}

/* ---- hooks used by the test (not part of the GL API) -------------------- */

void rec_gl_clear(void) { g_nrec = 0; }
int rec_gl_count(void) { return g_nrec; }
int rec_gl_kind_at(int i, char *kind, GLint *loc) {
    if (i < 0 || i >= g_nrec) return 0;
    *kind = g_rec[i].kind;
    *loc = g_rec[i].loc;
    return 1;
}
int rec_gl_count_at(int i) {
    if (i < 0 || i >= g_nrec) return 0;
    return g_rec[i].count;
}
double rec_gl_val_at(int i, int k) {
    if (i < 0 || i >= g_nrec || k < 0 || k >= REC_VALS) return 0.0;
    return (double)g_rec[i].val[k];
}
