/* SPDX-License-Identifier: Apache-2.0 */
/* Every shipped hyprsaver shader compiles and links, prepared as the savers
 * prepare it. usage: test_hyprsaver_shaders SHADER_DIR NAME[:audio]... */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <stdio.h>
#include "hyprsaver_prepare.h"

static GLuint compile(GLenum type, const char *src, const char *name) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[8192];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "FAIL %s: compile\n%s\n", name, log);
    }
    return ok ? s : 0;
}

static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *s = n >= 0 ? calloc((size_t)n + 1, 1) : NULL;
    if (s && fread(s, 1, (size_t)n, f) != (size_t)n) { free(s); s = NULL; }
    fclose(f);
    return s;
}

/* The declaration check itself: comments and uses are not declarations. */
static int check_declares(void) {
    static const struct { const char *src; int want; } t[] = {
        { "// uniform float u_x;\n", 0 },
        { "/* uniform float u_x; */", 0 },
        { "// guarded by u_x\nfloat f = u_x;", 0 },
        { "uniform float u_xy;", 0 },
        { "uniform float u_x;", 1 },
        { "uniform highp float u_a, u_x;", 1 },
        { "uniform float u_x[64]; // samples", 1 },
    };
    int bad = 0;
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
        char *code = strip_comments(t[i].src);
        if (!code || declares(code, "uniform", "u_x") != t[i].want) {
            fprintf(stderr, "FAIL declares: %s\n", t[i].src);
            bad = 1;
        }
        free(code);
    }
    return bad;
}

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    int bad = check_declares();
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (!eglInitialize(d, NULL, NULL)) return bad ? 1 : 77;
    static const EGLint attrs[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE };
    static const EGLint ca[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE };
    EGLConfig cfg;
    EGLint n;
    eglBindAPI(EGL_OPENGL_ES_API);
    if (!eglChooseConfig(d, attrs, &cfg, 1, &n) || !n) return bad ? 1 : 77;
    EGLContext ctx = eglCreateContext(d, cfg, EGL_NO_CONTEXT, ca);
    if (!eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) return bad ? 1 : 77;

    GLuint vs = compile(GL_VERTEX_SHADER, vert_src, "vertex");
    if (!vs) return 1;
    for (int i = 2; i < argc; i++) {
        char name[64], path[1024];
        snprintf(name, sizeof name, "%s", argv[i]);
        char *audio = strchr(name, ':');
        if (audio) *audio = 0;
        snprintf(path, sizeof path, "%s/%s.frag", argv[1], name);
        char *raw = slurp(path), *src = prepare_shader(raw);
        GLuint fs = src ? compile(GL_FRAGMENT_SHADER, src, name) : 0;
        GLint ok = 0;
        if (fs) {
            GLuint prog = glCreateProgram();
            glAttachShader(prog, vs);
            glAttachShader(prog, fs);
            glLinkProgram(prog);
            glGetProgramiv(prog, GL_LINK_STATUS, &ok);
            if (!ok) fprintf(stderr, "FAIL %s: link\n", name);
            else if (audio && glGetUniformLocation(prog, "u_ncz_audio_on") < 0) {
                fprintf(stderr, "FAIL %s: no audio uniform left in the program\n", name);
                ok = 0;
            }
            glDeleteProgram(prog);
            glDeleteShader(fs);
        } else if (!src) {
            fprintf(stderr, "FAIL %s: cannot read %s\n", name, path);
        }
        if (!ok) bad = 1;
        free(src);
        free(raw);
    }
    printf("%d shaders: %s\n", argc - 2, bad ? "FAILED" : "ok");
    return bad;
}
