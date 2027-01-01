/* test_magmasimplex_opts.c - the refraction optics options (2026-10-10).
 *
 * The maintainer asked for the hardcoded "oil lenses bend the bands" refraction
 * to be exposed as two real, seeded options. This headless gate checks:
 *   - the schema/source exposes "refraction" (bool, default true) and
 *     "ior" (float, default 1.5, range 1.0..1.9);
 *   - an out-of-range ior (e.g. 2.5) is rejected exactly like any other
 *     out-of-range float: a warning and a fallback to the default, so the
 *     parsed value never leaves the option's range;
 *   - the resolved configuration clamps an ior into the option's range;
 *   - the "clear-glass" preset file exists and parses;
 *   - the shader actually consumes u_optic for the refraction terms.
 *
 * Pure C, no GL, no GPU: the hack's GL/harness symbols are stubbed below so the
 * real MS_OPTS table (src/gles3_magmasimplex.c) can be exercised headless.
 */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ncz_options.h"
#include "magmasimplex_goo_cfg.h"
#include "magmasimplex_goo_sim.h"

/* ---- Stubs for the hack's GL / harness dependencies (never called) ------ */
void ncz_harness_die(int rc) { exit(rc); }
const ncz_opts *ncz_harness_opts(void) { return NULL; }
int ms_goo_create(uint32_t seed, const MsGooConfig *cfg, int palette_fixed) { (void)seed; (void)cfg; (void)palette_fixed; return 0; }
void ms_goo_destroy(void) {}
void ms_goo_draw(void *g, int w, int h) { (void)g; (void)w; (void)h; }

/* The hack's fluid engine references these GLES functions; we never draw, so
 * they are no-op stubs. Signatures match GLES3/gl32.h; returning GL_TRUE
 * (1) means every program/FBO/shader reports success. */
void glActiveTexture(unsigned int t) { (void)t; }
void glAttachShader(unsigned int p, unsigned int s) { (void)p; (void)s; }
void glBindAttribLocation(unsigned int p, unsigned int i, const char *n) { (void)p; (void)i; (void)n; }
void glBindBuffer(unsigned int t, unsigned int b) { (void)t; (void)b; }
void glBindFramebuffer(unsigned int t, unsigned int f) { (void)t; (void)f; }
void glGetIntegerv(unsigned int e, int *v) { (void)e; *v = 0; }
void glBindTexture(unsigned int t, unsigned int x) { (void)t; (void)x; }
void glBufferData(unsigned int t, long size, const void *d, unsigned int u) { (void)t; (void)size; (void)d; (void)u; }
unsigned int glCheckFramebufferStatus(unsigned int t) { (void)t; return 0x8CD5; }
void glClear(unsigned int m) { (void)m; }
void glClearColor(float r, float g, float b, float a) { (void)r; (void)g; (void)b; (void)a; }
void glCompileShader(unsigned int s) { (void)s; }
unsigned int glCreateProgram(void) { return 1; }
unsigned int glCreateShader(unsigned int t) { (void)t; return 1; }
void glDeleteBuffers(int n, const unsigned int *b) { (void)n; (void)b; }
void glDeleteFramebuffers(int n, const unsigned int *f) { (void)n; (void)f; }
void glDeleteProgram(unsigned int p) { (void)p; }
void glDeleteShader(unsigned int s) { (void)s; }
void glDeleteTextures(int n, const unsigned int *t) { (void)n; (void)t; }
void glDisable(unsigned int c) { (void)c; }
void glDisableVertexAttribArray(unsigned int i) { (void)i; }
void glDrawArrays(unsigned int m, long f, long c) { (void)m; (void)f; (void)c; }
void glEnableVertexAttribArray(unsigned int i) { (void)i; }
void glFramebufferTexture2D(unsigned int t, unsigned int a, unsigned int tt, unsigned int x, int l) { (void)t; (void)a; (void)tt; (void)x; (void)l; }
void glGenBuffers(int n, unsigned int *b) { (void)n; (void)b; }
void glGenFramebuffers(int n, unsigned int *f) { (void)n; (void)f; }
void glGenTextures(int n, unsigned int *t) { (void)n; (void)t; }
unsigned int glGetError(void) { return 0; }
void glGetProgramInfoLog(unsigned int p, int l, int *ll, char *lo) { (void)p; (void)l; if (ll) *ll = 0; if (lo) lo[0] = 0; }
void glGetProgramiv(unsigned int p, unsigned int q, int *d) { (void)p; (void)q; if (d) *d = 1; }
void glGetShaderInfoLog(unsigned int s, int l, int *ll, char *lo) { (void)s; (void)l; if (ll) *ll = 0; if (lo) lo[0] = 0; }
void glGetShaderiv(unsigned int s, unsigned int q, int *d) { (void)s; (void)q; if (d) *d = 1; }
const char *glGetString(unsigned int n) { (void)n; return "headless"; }
int glGetUniformLocation(unsigned int p, const char *n) { (void)p; (void)n; return 0; }
void glLinkProgram(unsigned int p) { (void)p; }
void glReadPixels(int x, int y, int w, int h, unsigned int f, unsigned int t, void *d) { (void)x; (void)y; (void)w; (void)h; (void)f; (void)t; (void)d; }
void glShaderSource(unsigned int s, int c, const char **srt, const int **len) { (void)s; (void)c; (void)srt; (void)len; }
void glTexImage2D(unsigned int t, int l, int ifmt, int w, int h, int b, unsigned int f, unsigned int ty, const void *d) { (void)t; (void)l; (void)ifmt; (void)w; (void)h; (void)b; (void)f; (void)ty; (void)d; }
void glTexParameteri(unsigned int t, unsigned int p, int v) { (void)t; (void)p; (void)v; }
void glUniform1f(int l, float v) { (void)l; (void)v; }
void glUniform1i(int l, int v) { (void)l; (void)v; }
void glUniform2f(int l, float x, float y) { (void)l; (void)x; (void)y; }
void glUniform3f(int l, float x, float y, float z) { (void)l; (void)x; (void)y; (void)z; }
void glUniform4f(int l, float x, float y, float z, float w) { (void)l; (void)x; (void)y; (void)z; (void)w; }
void glUseProgram(unsigned int p) { (void)p; }
void glVertexAttribPointer(unsigned int i, int s, unsigned int t, unsigned int n, unsigned int s2, const void *p) { (void)i; (void)s; (void)t; (void)n; (void)s2; (void)p; }
void glViewport(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; }

/* The hack's public option table (src/gles3_magmasimplex.c). */
extern const ncz_opt_def *ncz_hack_options(size_t *n, const char **prefix, const char **group);

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static const ncz_opt_def *find_opt(const ncz_opt_def *opts, size_t n, const char *name, size_t *idx) {
    for (size_t i = 0; i < n; i++)
        if (!strcmp(opts[i].name, name)) { if (idx) *idx = i; return &opts[i]; }
    return NULL;
}

static char *write_conf(const char *body) {
    static char path[4096];
    static int made;
    if (!made) {
        const char *dir = getenv("TMPDIR");
        if (!dir || !*dir) dir = ".";
        int n = snprintf(path, sizeof path, "%s/ncz_ms_opts_test_XXXXXX", dir);
        if (n < 0 || (size_t)n >= sizeof path) {
            fprintf(stderr, "cannot form Magmasimplex test fixture path\n");
            exit(EXIT_FAILURE);
        }
        int fd = mkstemp(path);
        if (fd < 0) {
            perror("cannot create Magmasimplex test fixture");
            exit(EXIT_FAILURE);
        }
        (void)close(fd);
        made = 1;
    }
    FILE *f = fopen(path, "w");
    if (!f) {
        perror("cannot open Magmasimplex test fixture");
        exit(EXIT_FAILURE);
    }
    int failed = fputs(body, f) == EOF;
    if (fclose(f) != 0) failed = 1;
    if (failed) {
        fprintf(stderr, "cannot write Magmasimplex test fixture\n");
        exit(EXIT_FAILURE);
    }
    return path;
}

/* Read the first N bytes of a file into a NUL-terminated buffer (or 0). */
static char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "r");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    char *b = n > 0 ? malloc((size_t)n + 1) : NULL;
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    if (b) { b[n] = 0; *len = (size_t)n; }
    return b;
}

/* Locate a source-tree-relative file. The test may run from the build dir
 * (meson), the source dir (direct), or a build dir outside the checkout, so
 * try NCZ_SOURCE_ROOT first (meson passes it), then the path as-is, then with
 * one, two, three leading "../" — the same pattern the hack uses in
 * load_text to find its shaders. Returns a path (static buffer), or NULL. */
static const char *find_src(const char *rel) {
    static const char *prefixes[4] = { "", "../", "../../", "../../../" };
    static char found[2400];
    const char *root = getenv("NCZ_SOURCE_ROOT");
    if (root && *root) {
        char candidate[2400];
        snprintf(candidate, sizeof candidate, "%s/%s", root, rel);
        if (access(candidate, R_OK) == 0) {
            snprintf(found, sizeof found, "%s", candidate);
            return found;
        }
    }
    for (int i = 0; i < 4; i++) {
        char candidate[2400];
        snprintf(candidate, sizeof candidate, "%s%s", prefixes[i], rel);
        if (access(candidate, R_OK) == 0) {
            snprintf(found, sizeof found, "%s", candidate);
            return found;
        }
    }
    return NULL;
}

int main(void) {
    FILE *keep = stderr;
    stderr = fopen("/dev/null", "w"); /* the option warnings we trigger go here */

    const ncz_opt_def *opts;
    size_t n;
    const char *prefix, *group;
    opts = ncz_hack_options(&n, &prefix, &group);
    CHECK(opts != NULL);
    CHECK(n > 0);
    CHECK(strcmp(group, "magmasimplex") == 0);
    (void)prefix;

    /* --- schema: refraction is a bool, default true ----------------------- */
    const ncz_opt_def *refr = find_opt(opts, n, "refraction", NULL);
    CHECK(refr != NULL);
    if (refr) {
        CHECK(refr->type == NCZ_OPT_BOOL);
        CHECK(refr->def && !strcmp(refr->def, "true"));
        CHECK(refr->label && refr->label[0]);
        CHECK(refr->desc && refr->desc[0]);
        CHECK(refr->group && refr->group[0]);
    }

    /* --- schema: ior is a float, default 1.5, range 1.0..1.9 -------------- */
    const ncz_opt_def *ior = find_opt(opts, n, "ior", NULL);
    CHECK(ior != NULL);
    if (ior) {
        CHECK(ior->type == NCZ_OPT_FLOAT);
        CHECK(ior->def && !strcmp(ior->def, "1.5"));
        CHECK(ior->min == 1.0 && ior->max == 1.9);
        CHECK(ior->label && ior->label[0]);
        CHECK(ior->desc && ior->desc[0]);
        CHECK(refr && ior->group && !strcmp(ior->group, refr->group)); /* both "Look" */
        /* the table's own default passes the shared validator */
        char out[NCZ_OPT_VALMAX];
        CHECK(ncz_opt_validate(ior, ior->def, out, sizeof out, NULL, 0) == 0);
        CHECK(atof(out) == 1.5);
        /* in-range values validate */
        CHECK(ncz_opt_validate(ior, "1.0", out, sizeof out, NULL, 0) == 0);
        CHECK(ncz_opt_validate(ior, "1.9", out, sizeof out, NULL, 0) == 0);
        CHECK(ncz_opt_validate(ior, "1.55", out, sizeof out, NULL, 0) == 0);
        /* an out-of-range value is rejected by the validator */
        CHECK(ncz_opt_validate(ior, "2.5", out, sizeof out, NULL, 0) == -1);
        CHECK(ncz_opt_validate(ior, "0.9", out, sizeof out, NULL, 0) == -1);
    }

    /* --- resolve: the defaults apply ------------------------------------- */
    ncz_opts o;
    ncz_opts_init(&o, opts, n);
    CHECK(ncz_opts_get_bool(&o, "refraction") == 1);          /* default true */
    CHECK(fabs(ncz_opts_get_float(&o, "ior") - 1.5) < 1e-9);
    ncz_opts_free(&o);

    /* --- an out-of-range ior is rejected the same way others are --------- */
    ncz_opts_init(&o, opts, n);
    char *conf = write_conf("[magmasimplex]\nior=2.5\n");
    ncz_opts_apply_keyfile(&o, conf, "magmasimplex", "config");
    CHECK(o.warnings == 1);                                   /* one warning for the bad value */
    CHECK(fabs(ncz_opts_get_float(&o, "ior") - 1.5) < 1e-9);  /* falls back to the default */
    ncz_opts_free(&o);

    /* --- a valid ior is accepted ----------------------------------------- */
    ncz_opts_init(&o, opts, n);
    char *conf2 = write_conf("[magmasimplex]\nior=1.8\nrefraction=false\n");
    ncz_opts_apply_keyfile(&o, conf2, "magmasimplex", "config");
    CHECK(o.warnings == 0);
    CHECK(fabs(ncz_opts_get_float(&o, "ior") - 1.8) < 1e-9);
    CHECK(ncz_opts_get_bool(&o, "refraction") == 0);
    ncz_opts_free(&o);

    /* --- resolved configuration clamps ior into the option range --------- */
    MsGooConfig c;
    ms_goo_cfg_unset(&c);
    c.ior = 2.5f;                 /* what a sloppy setter might hand in */
    c.refraction = 1;
    ms_goo_cfg_resolve(&c, 12345u);
    CHECK(c.ior >= 1.0f - 1e-6f && c.ior <= 1.9f + 1e-6f);    /* clamped down */
    ms_goo_cfg_unset(&c);
    c.ior = 0.5f;
    ms_goo_cfg_resolve(&c, 12345u);
    CHECK(c.ior >= 1.0f - 1e-6f && c.ior <= 1.9f + 1e-6f);    /* clamped up */

    /* --- the clear-glass preset exists and parses ------------------------ */
    const char *preset = find_src("assets/screensaver-chooser/options/presets/magmasimplex/clear-glass.conf");
    size_t plen = 0;
    char *pbody = preset ? read_file(preset, &plen) : NULL;
    CHECK(pbody != NULL);
    if (pbody) {
        ncz_opts_init(&o, opts, n);
        ncz_opts_apply_keyfile(&o, preset, "magmasimplex", "preset");
        CHECK(o.warnings == 0);
        CHECK(ncz_opts_get_bool(&o, "refraction") == 1);       /* preset sets true */
        CHECK(fabs(ncz_opts_get_float(&o, "ior") - 1.55) < 1e-9); /* preset sets 1.55 */
        CHECK(!strcmp(ncz_opts_get(&o, "material"), "translucent"));
        CHECK(fabs(ncz_opts_get_float(&o, "glass") - 1.4) < 1e-9);
        /* the [preset] metadata is present in the file */
        CHECK(strstr(pbody, "[preset]") != NULL);
        CHECK(strstr(pbody, "name=Clear glass") != NULL);
        CHECK(strstr(pbody, "accuracy=artistic") != NULL);
        CHECK(strstr(pbody, "[magmasimplex]") != NULL);
        ncz_opts_free(&o);
        free(pbody);
    } else {
        ncz_opts_init(&o, opts, n); ncz_opts_free(&o);
    }

    /* --- the shader consumes u_optic for the refraction terms ------------ */
    const char *shadpath = find_src("vendor/magmasimplex/goo.frag");
    size_t slen = 0;
    char *sbody = shadpath ? read_file(shadpath, &slen) : NULL;
    CHECK(sbody != NULL);
    if (sbody) {
        CHECK(strstr(sbody, "u_optic") != NULL);
        CHECK(strstr(sbody, "u_optic.x") != NULL);
        CHECK(strstr(sbody, "u_optic.y") != NULL);
        /* the exact strength formula from the brief */
        CHECK(strstr(sbody, "float refr = u_optic.x * (0.6 + 0.8 * clamp((u_optic.y - 1.0) / 0.9, 0.0, 1.0));") != NULL);
        /* both refraction terms scaled by refr */
        CHECK(strstr(sbody, "v += refr * (0.06 * cover * (1.0 - smoothstep(ISO, ISO + 0.25, F)) - 0.03 * cover);") != NULL);
        CHECK(strstr(sbody, "v += refr * (0.11 * (d1 * lens1 + d2 * lens2));") != NULL);
        free(sbody);
    }

    (void)unlink(conf);
    (void)unlink(conf2);
    stderr = keep;

    if (fails) { fprintf(stderr, "%d check(s) failed\n", fails); return 1; }
    printf("magmasimplex opts: all checks passed (refraction=bool/true, ior=float/1.5/1.0..1.9, clear-glass preset, u_optic in shader)\n");
    return 0;
}
