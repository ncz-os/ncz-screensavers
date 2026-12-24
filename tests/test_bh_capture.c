/* SPDX-License-Identifier: Apache-2.0 */
/* Unit tests for the capture layer (src/bh_capture.c + src/bh_capture_gl.c).
 *
 * The GL entry points the wrappers forward to are counting stubs defined in
 * this file (the same pattern as tests/audio_gl_rec.c): the test counts the
 * forwarded calls and the values they carried, and inspects the capture
 * table afterwards. No GPU, no EGL: builds and runs everywhere. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "bh_capture.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

/* ---- the counting GL stubs --------------------------------------------------- */

/* The stubs stand in for the real GL entry points. Every call is counted
 * (so "forwarded call count equals call count" is checkable) and the last
 * value of each form is remembered (so the forward is checkable too). */
static int g_fwd_getloc, g_fwd_1f, g_fwd_2f, g_fwd_3f, g_fwd_4f;
static int g_fwd_1i, g_fwd_2i, g_fwd_3i, g_fwd_4i;
static int g_fwd_1fv, g_fwd_2fv, g_fwd_3fv, g_fwd_4fv;
static int g_fwd_1iv, g_fwd_2iv, g_fwd_3iv, g_fwd_4iv;
static float g_last_1f;
static int g_last_1i;
static GLsizei g_last_4fv_count;
static float g_last_4fv[4];

/* The stub "driver": program 1 has locations 0..3, program 2 has 0..1. */
GLint glGetUniformLocation(GLuint program, const GLchar *name) {
    g_fwd_getloc++;
    (void)name;
    if (program == 1) return (GLint)(strlen(name) % 4);
    if (program == 2) return (GLint)(strlen(name) % 2);
    return -1;
}
void glUseProgram(GLuint program) { (void)program; }
static GLint g_last_loc;
void glUniform1f(GLint l, GLfloat v) { g_fwd_1f++; g_last_1f = v; g_last_loc = l; }
void glUniform2f(GLint l, GLfloat a, GLfloat b) { g_fwd_2f++; (void)l; (void)a; (void)b; }
void glUniform3f(GLint l, GLfloat a, GLfloat b, GLfloat c) { g_fwd_3f++; (void)l; (void)a; (void)b; (void)c; }
void glUniform4f(GLint l, GLfloat a, GLfloat b, GLfloat c, GLfloat d) {
    g_fwd_4f++; (void)l; (void)a; (void)b; (void)c; (void)d;
}
void glUniform1i(GLint l, GLint v) { g_fwd_1i++; g_last_1i = v; (void)l; }
void glUniform2i(GLint l, GLint a, GLint b) { g_fwd_2i++; (void)l; (void)a; (void)b; }
void glUniform3i(GLint l, GLint a, GLint b, GLint c) { g_fwd_3i++; (void)l; (void)a; (void)b; (void)c; }
void glUniform4i(GLint l, GLint a, GLint b, GLint c, GLint d) { g_fwd_4i++; (void)l; (void)a; (void)b; (void)c; (void)d; }
void glUniform1fv(GLint l, GLsizei c, const GLfloat *v) { g_fwd_1fv++; (void)l; (void)c; (void)v; }
void glUniform2fv(GLint l, GLsizei c, const GLfloat *v) { g_fwd_2fv++; (void)l; (void)c; (void)v; }
void glUniform3fv(GLint l, GLsizei c, const GLfloat *v) { g_fwd_3fv++; (void)l; (void)c; (void)v; }
void glUniform4fv(GLint l, GLsizei c, const GLfloat *v) {
    g_fwd_4fv++; (void)l; (void)c; (void)v; g_last_4fv_count = c;
    /* count is the number of 4-component vec4 elements (4 * count floats),
     * so a single upload copies all four components of the first vec4. */
    if (v && c >= 1) {
        for (GLsizei i = 0; i < 4; i++) {
            g_last_4fv[i] = v[i];
        }
    }
}
void glUniform1iv(GLint l, GLsizei c, const GLint *v) { g_fwd_1iv++; (void)l; (void)c; (void)v; }
void glUniform2iv(GLint l, GLsizei c, const GLint *v) { g_fwd_2iv++; (void)l; (void)c; (void)v; }
void glUniform3iv(GLint l, GLsizei c, const GLint *v) { g_fwd_3iv++; (void)l; (void)c; (void)v; }
void glUniform4iv(GLint l, GLsizei c, const GLint *v) { g_fwd_4iv++; (void)l; (void)c; (void)v; }

static void reset_stubs(void) {
    g_fwd_getloc = g_fwd_1f = g_fwd_2f = g_fwd_3f = g_fwd_4f = 0;
    g_fwd_1i = g_fwd_2i = g_fwd_3i = g_fwd_4i = 0;
    g_fwd_1fv = g_fwd_2fv = g_fwd_3fv = g_fwd_4fv = 0;
    g_fwd_1iv = g_fwd_2iv = g_fwd_3iv = g_fwd_4iv = 0;
    g_last_1f = 0; g_last_1i = 0; g_last_4fv_count = 0;
    memset(g_last_4fv, 0, sizeof g_last_4fv);
}

/* ---- tests ------------------------------------------------------------------- */

static void test_map(void) {
    bh_cap_map_reset();
    CHECK(bh_cap_map_set(1, 3, "u_spin"));
    CHECK(!strcmp(bh_cap_map_name(1, 3), "u_spin"));
    /* A different program with the same location is a different entry. */
    CHECK(bh_cap_map_set(2, 3, "u_zoom"));
    CHECK(!strcmp(bh_cap_map_name(2, 3), "u_zoom"));
    CHECK(!strcmp(bh_cap_map_name(1, 3), "u_spin"));
    /* Unknown locations and programs. */
    CHECK(!bh_cap_map_name(1, 9));
    CHECK(!bh_cap_map_name(3, 3));
    /* -1 is never recorded. */
    CHECK(!bh_cap_map_set(1, -1, "u_x"));
    CHECK(!bh_cap_map_name(1, -1));
    /* Empty names. */
    CHECK(!bh_cap_map_set(1, 4, ""));
    /* Re-querying the same slot refreshes the name. */
    CHECK(bh_cap_map_set(1, 3, "u_spin2"));
    CHECK(!strcmp(bh_cap_map_name(1, 3), "u_spin2"));
    bh_cap_map_reset();
    CHECK(!bh_cap_map_name(1, 3));
}

static void test_map_drop_program(void) {
    /* Two live programs share small location numbers for different names
     * (locations are per-program indices). Dropping the dead program's
     * entries keeps its names from shadowing the survivor's uploads. */
    bh_cap_map_reset();
    CHECK(bh_cap_map_set(7, 3, "u_seed"));   /* generic program's entry */
    CHECK(bh_cap_map_set(9, 3, "u_time"));   /* variant program's entry */
    bh_cap_map_drop_program(7);
    CHECK(!bh_cap_map_name(7, 3));
    CHECK(!strcmp(bh_cap_map_name(9, 3), "u_time"));
    /* Dropping an unknown program is a no-op. */
    bh_cap_map_drop_program(12345);
    CHECK(!strcmp(bh_cap_map_name(9, 3), "u_time"));
    bh_cap_map_reset();
}

static void test_sink(void) {
    BhcSink s;
    bhc_sink_init(&s);
    float v[4] = {1.5f, 2.5f, 0, 0};
    /* Off: nothing is stored. */
    CHECK(!bhc_sink_enabled(&s));
    CHECK(!bhc_sink_store(&s, "u_x", BHSP_F32, v, 2));
    CHECK(s.table.n == 0);
    /* On: stored. */
    bhc_sink_enable(&s, 1);
    CHECK(bhc_sink_enabled(&s));
    CHECK(bhc_sink_store(&s, "u_x", BHSP_F32, v, 2));
    const BhspValue *got = bhsp_table_find(&s.table, "u_x");
    CHECK(got && got->n == 2 && got->kind == BHSP_F32);
    CHECK(got && got->f[0] == 1.5f && got->f[1] == 2.5f);
    /* Array names are skipped. */
    CHECK(!bhc_sink_store(&s, "u_arr[0]", BHSP_F32, v, 1));
    CHECK(!bhsp_table_find(&s.table, "u_arr[0]"));
    /* More than 4 components. */
    CHECK(!bhc_sink_store(&s, "u_big", BHSP_F32, v, 5));
    /* NULL/empty names. */
    CHECK(!bhc_sink_store(&s, NULL, BHSP_F32, v, 1));
    CHECK(!bhc_sink_store(&s, "", BHSP_F32, v, 1));
    bhc_sink_disable(&s);
    CHECK(!bhc_sink_enabled(&s));
    bhc_sink_free(&s);
}

static void test_dump_format(void) {
    BhspTable t;
    bhsp_table_init(&t);
    float v1[4] = {1.25f, 0, 0, 0};
    float v2[4] = {0.5f, 0.25f, 0, 0};
    float v4[4] = {1, 2, 3, 4};
    float vi[4] = {7, 0, 0, 0};
    CHECK(bhsp_table_set(&t, "u_f", BHSP_F32, v1, 1));
    CHECK(bhsp_table_set(&t, "u_v2", BHSP_F32, v2, 2));
    CHECK(bhsp_table_set(&t, "u_v4", BHSP_F32, v4, 4));
    CHECK(bhsp_table_set(&t, "u_i", BHSP_I32, vi, 1));
    FILE *fp = tmpfile();
    char tmppath[256] = "";
    /* Fleet /tmp can be out of inodes while TMPDIR (or the cwd) still works;
     * fall back there instead of failing on a full shared /tmp. */
    if (!fp) {
        const char *dir = getenv("TMPDIR");
        int n = snprintf(tmppath, sizeof tmppath, "%s/bh-cap-dump-XXXXXX",
                 dir && dir[0] ? dir : ".");
        /* Truncation would cut off the trailing XXXXXX mkstemp template. */
        if (n < 0 || (size_t)n >= sizeof tmppath) {
            tmppath[0] = 0;
        } else {
            int fd = mkstemp(tmppath);
            if (fd >= 0) {
                fp = fdopen(fd, "w+");
                if (!fp) { close(fd); unlink(tmppath); tmppath[0] = 0; }
            } else {
                tmppath[0] = 0;
            }
        }
    }
    CHECK(fp);
    CHECK(bhc_dump_reference(&t, fp) == 4);
    fflush(fp);
    rewind(fp);
    char line[256];
    CHECK(fgets(line, sizeof line, fp));
    CHECK(!strcmp(line, "u_f 0x1406 1 1.25\n"));
    CHECK(fgets(line, sizeof line, fp));
    CHECK(!strcmp(line, "u_v2 0x8b50 2 0.5 0.25\n"));
    CHECK(fgets(line, sizeof line, fp));
    CHECK(!strcmp(line, "u_v4 0x8b52 4 1.0 2.0 3.0 4.0\n"));
    CHECK(fgets(line, sizeof line, fp));
    CHECK(!strcmp(line, "u_i 0x1404 1 7\n"));
    CHECK(!fgets(line, sizeof line, fp));
    fclose(fp);
    if (tmppath[0]) unlink(tmppath);
    bhsp_table_free(&t);
}

/* The wrappers against the engine sink: values stored correctly, arrays and
 * count>1 skipped, forwarded call count equals call count, capture off
 * stores nothing. */
static void test_wrappers(void) {
    BhspTable *t = bh_cap_table();
    /* Start clean: off, empty table, empty map. */
    setenv("NCZ_BH_CAPTURE_FRAMES", "0", 1);
    bh_cap_init();
    bh_cap_map_reset();
    bhsp_table_init(t);
    CHECK(!bh_cap_enabled());

    /* Query locations through the wrapper: the map is filled, the real
     * glGetUniformLocation is forwarded to. */
    reset_stubs();
    /* The stub driver maps a name to strlen(name) % 4 (program 1) / % 2
     * (program 2): pick names with distinct lengths so the locations differ. */
    GLint l1 = bh_cap_glGetUniformLocation(1, "u_spin");      /* 6 % 4 = 2 */
    GLint l2 = bh_cap_glGetUniformLocation(1, "u_x");         /* 3 % 4 = 3 */
    CHECK(g_fwd_getloc == 2);
    CHECK(l1 >= 0 && l2 >= 0);
    CHECK(l1 != l2);

    /* Capture off: uploads forward, nothing is stored. */
    reset_stubs();
    bh_cap_glUniform1f(l1, 1.5f);
    bh_cap_glUniform4f(l2, 1, 2, 3, 4);
    bh_cap_glUniform1i(l1, 7);
    CHECK(g_fwd_1f == 1 && g_fwd_4f == 1 && g_fwd_1i == 1);
    CHECK(g_last_1f == 1.5f);
    CHECK(t->n == 0);

    /* Capture on: the same uploads are stored under their names. */
    bh_cap_arm_first_draw();
    CHECK(bh_cap_enabled());
    bh_cap_glUseProgram(1);
    reset_stubs();
    bh_cap_glUniform1f(l1, 1.5f);
    bh_cap_glUniform2f(l2, 0.5f, 0.25f);
    bh_cap_glUniform3f(l1, 1, 2, 3);
    bh_cap_glUniform4f(l2, 1, 2, 3, 4);
    bh_cap_glUniform1i(l1, 7);
    bh_cap_glUniform2i(l2, 8, 9);
    bh_cap_glUniform3i(l1, 10, 11, 12);
    bh_cap_glUniform4i(l2, 13, 14, 15, 16);
    const float fv4[4] = {1, 2, 3, 4};
    const float fv2[2] = {5, 6};
    const float fv3[3] = {7, 8, 9};
    const float fv1[1] = {10};
    const int iv4[4] = {1, 2, 3, 4};
    bh_cap_glUniform1fv(l1, 1, fv1);
    bh_cap_glUniform2fv(l2, 1, fv2);
    bh_cap_glUniform3fv(l1, 1, fv3);
    bh_cap_glUniform4fv(l2, 1, fv4);
    const int iv1[1] = {42};
    const int iv2[2] = {1, 2};
    const int iv3[3] = {1, 2, 3};
    bh_cap_glUniform1iv(l1, 1, iv1);
    bh_cap_glUniform2iv(l2, 1, iv2);
    bh_cap_glUniform3iv(l1, 1, iv3);
    bh_cap_glUniform4iv(l2, 1, iv4);
    /* Every wrapper forwarded exactly once. */
    CHECK(g_fwd_1f == 1 && g_fwd_2f == 1 && g_fwd_3f == 1 && g_fwd_4f == 1);
    CHECK(g_fwd_1i == 1 && g_fwd_2i == 1 && g_fwd_3i == 1 && g_fwd_4i == 1);
    CHECK(g_fwd_1fv == 1 && g_fwd_2fv == 1 && g_fwd_3fv == 1 && g_fwd_4fv == 1);
    CHECK(g_fwd_1iv == 1 && g_fwd_2iv == 1 && g_fwd_3iv == 1 && g_fwd_4iv == 1);
    CHECK(g_last_4fv_count == 1);
    /* The stub forwards all four components of the first vec4 element. */
    CHECK(g_last_4fv[0] == 1 && g_last_4fv[3] == 4);
    /* The last upload to each location wins: l1 ("u_spin") ends with the
     * 3iv (1,2,3), l2 ("u_x") with the 4iv (1,2,3,4). */
    const BhspValue *v = bhsp_table_find(t, "u_spin");
    CHECK(v && v->kind == BHSP_I32 && v->n == 3 && v->f[0] == 1.0f && v->f[2] == 3.0f);
    v = bhsp_table_find(t, "u_x");
    CHECK(v && v->kind == BHSP_I32 && v->n == 4 && v->f[0] == 1.0f && v->f[3] == 4.0f);
    /* Location indices are per program: with program 2 bound, an upload to a
     * location that program 1 maps to another name must record only
     * program 2's name. */
    GLint pa = bh_cap_glGetUniformLocation(1, "abcd"); /* 4 % 4 = 0 */
    GLint pb = bh_cap_glGetUniformLocation(2, "ab");   /* 2 % 2 = 0 */
    CHECK(pa == 0 && pb == 0);
    bh_cap_glUseProgram(2);
    bh_cap_glUniform1f(pb, 9.0f);
    CHECK(bhsp_table_find(t, "ab") && bhsp_table_find(t, "ab")->f[0] == 9.0f);
    CHECK(!bhsp_table_find(t, "abcd"));
    bh_cap_glUseProgram(1);
    /* Target filter: with program 1 the target, program 2's upload is not
     * recorded even when it is the bound program. */
    bh_cap_set_target(1);
    bh_cap_glUseProgram(2);
    bh_cap_glUniform1f(pb, 77.0f);
    CHECK(bhsp_table_find(t, "ab") && bhsp_table_find(t, "ab")->f[0] == 9.0f);
    bh_cap_set_target(0);
    bh_cap_glUseProgram(1);
    /* A uniform the linker dropped (stub returns -1 for names of length 5)
     * gets a virtual location while capture is on: GL sees -1, the table
     * still records the value under the name. */
    /* A name that never resolved anywhere stays -1. */
    CHECK(bh_cap_glGetUniformLocation(3, "u_nvr") == -1);
    /* Once some program resolved it, the dropped one gets a virtual slot. */
    CHECK(bh_cap_glGetUniformLocation(1, "u_gon") >= 0);
    GLint vloc = bh_cap_glGetUniformLocation(3, "u_gon");
    CHECK(vloc >= 0x40000000);
    bh_cap_set_target(3);
    bh_cap_glUseProgram(3);
    reset_stubs();
    bh_cap_glUniform1f(vloc, 5.5f);
    CHECK(g_fwd_1f == 1 && g_last_loc == -1);
    CHECK(bhsp_table_find(t, "u_gon") && bhsp_table_find(t, "u_gon")->f[0] == 5.5f);
    bh_cap_set_target(0);
    bh_cap_glUseProgram(1);
    /* count>1 uploads are forwarded but not captured. */
    reset_stubs();
    bh_cap_glUniform4fv(l1, 3, fv4);
    bh_cap_glUniform1iv(l2, 2, iv2);
    CHECK(g_fwd_4fv == 1 && g_fwd_1iv == 1);
    CHECK(g_last_4fv_count == 3);
    /* The table is unchanged by the skipped uploads. */
    v = bhsp_table_find(t, "u_spin");
    CHECK(v && v->n == 3 && v->f[0] == 1.0f);

    /* A sampler is a glUniform1i to a sampler uniform: recorded as int. */
    reset_stubs();
    bh_cap_glUniform1i(l1, 3);
    v = bhsp_table_find(t, "u_spin");
    CHECK(v && v->kind == BHSP_I32 && v->f[0] == 3.0f);

    /* Capture off again stores nothing more. */
    bhsp_table_init(t); /* empty */
    reset_stubs();
    /* The sink is still on (arm); simulate off by re-init. */
    setenv("NCZ_BH_CAPTURE_FRAMES", "0", 1);
    bh_cap_init();
    CHECK(!bh_cap_enabled());
    bh_cap_glUniform1f(l1, 99.f);
    CHECK(g_fwd_1f == 1);
    CHECK(t->n == 0);
    bhsp_table_free(t);
    bh_cap_map_reset();
}

int main(void) {
    test_map();
    test_map_drop_program();
    test_sink();
    test_dump_format();
    test_wrappers();
    if (fails) { fprintf(stderr, "%d FAILURES\n", fails); return 1; }
    printf("bh_capture: all tests pass\n");
    return 0;
}