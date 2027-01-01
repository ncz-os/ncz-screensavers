/* SPDX-License-Identifier: Apache-2.0 */
/* The ray renderer's jets, measured from the shader itself: its own jet
 * functions are compiled with a main() of ours that reads each one along the
 * jet axis, one pixel per height, for both jets.
 *
 *   - the knots move outward at 30 and 60 frames a second, also after a day;
 *   - the pattern does not repeat within a minute;
 *   - the two jets differ;
 *   - neither the view angle nor the camera distance moves them.
 *
 * Argument: the path of blackhole.frag. Skips (77) without EGL, GLES3 or a
 * float target. */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { N = 512 };
static const double H0 = 6., DH = .075; /* 6 to 44 r_s */

typedef struct {
    const char *name;
    int scene, path;
} Path;
static const Path paths[] = {
    {"single scene, bent-path jet", 0, 0},
    {"quasar scene, bent-path jet", 6, 0},
    {"quasar scene, feeding beams", 6, 1},
    {"straight-ray lobes", 5, 2},
    {"birth and burst beams", 15, 3},
};

static const char tail[] =
    "\n#undef main\n"
    "uniform float t_h0,t_dh,t_view,t_reach,t_dist;\n"
    "void main(){\n"
    " float h=t_h0+t_dh*floor(gl_FragCoord.x),s=gl_FragCoord.y<1.?1.:-1.;\n"
    " vec3 v=vec3(0.),z=vec3(0.,0.,1.);\n"
    "#if T_PATH==0\n"
    " g_jetReach=t_reach;\n"
    " v=jet_emission(vec3(.01,0.,s*h),z,vec3(0.,sqrt(1.-t_view*t_view),t_view));\n"
    "#elif T_PATH==1\n"
    " g_jetFrame=t_reach;\n"
    " v=quasarJetLight(0.,h,1.,s,0.);\n"
    "#elif T_PATH==2\n"
    " v=jet_lobes(vec3(0.,-t_dist,0.),normalize(vec3(0.,t_dist,s*h)),z);\n"
    "#else\n"
    " v=bbJet(vec3(0.,-50.,s*h),vec3(0.,1.,0.),100.);\n"
    "#endif\n"
    " fragColor=vec4(dot(v,vec3(1.)),0.,0.,1.);\n"
    "}\n";

static GLuint shader(GLenum kind, const char *source)
{
    GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &source, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2000];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "%s\n", log);
        return 0;
    }
    return s;
}

static GLuint program(const char *frag, const Path *p)
{
    char def[200];
    snprintf(def, sizeof def,
             "#version 300 es\n#define BH_SCENE %d\n#define BH_LIGHT 0\n#define BH_THERMAL 1\n"
             "#define T_PATH %d\n#define main bh_unused_main\n",
             p->scene, p->path);
    const char *body = strchr(frag, '\n') + 1;
    char *all = malloc(strlen(def) + strlen(body) + sizeof tail);
    strcpy(all, def);
    strcat(all, body);
    strcat(all, tail);
    GLuint v = shader(GL_VERTEX_SHADER,
                      "#version 300 es\nvoid main(){gl_Position=vec4(vec2((gl_VertexID<<1)&2,"
                      "gl_VertexID&2)*2.-1.,0.,1.);}");
    GLuint f = shader(GL_FRAGMENT_SHADER, all);
    free(all);
    if (!v || !f) return 0;
    GLuint out = glCreateProgram();
    glAttachShader(out, v);
    glAttachShader(out, f);
    glLinkProgram(out);
    GLint ok = 0;
    glGetProgramiv(out, GL_LINK_STATUS, &ok);
    return ok ? out : 0;
}

static GLuint current;
static float view, reach = 140.f, dist = 60.f;

static void set(const char *name, float v)
{
    glUniform1f(glGetUniformLocation(current, name), v);
}

/* Both jets' light by height at one time. */
static void read_jets(double t, double up[N], double down[N])
{
    static float px[N * 2 * 4];
    set("u_time", (float)t);
    set("t_view", view);
    set("t_reach", reach);
    set("t_dist", dist);
    glUniform4f(glGetUniformLocation(current, "u_feed"), 1.f, (float)t, 0.f, 30.f);
    glUniform4f(glGetUniformLocation(current, "u_gw2"), (float)t, 0.f, 0.f, 0.f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glReadPixels(0, 0, N, 2, GL_RGBA, GL_FLOAT, px);
    for (int i = 0; i < N; ++i) {
        up[i] = px[4 * i];
        if (down) down[i] = px[4 * (N + i)];
    }
}

static void use(GLuint p)
{
    current = p;
    glUseProgram(p);
    set("t_h0", (float)H0);
    set("t_dh", (float)DH);
    set("u_seed", 7.f);
    set("u_jet", 1.f);
    set("u_jet_duty", 1.f);
    set("u_jet_len", 70.f);
    set("u_jet_width", 1.f);
    set("u_jet_opening", 4.f);
    set("u_jet_end", -2.f);
    glUniform4f(glGetUniformLocation(p, "u_tde2"), 0.f, 1.f, 60.f, 0.f);
}

/* Knots only: the profile over its running mean over 12 r_s, less one. */
static void knots(const double *in, double *out)
{
    for (int i = 0; i < N; ++i) {
        double sum = 0.;
        int n = 0;
        for (int j = i - 80; j <= i + 80; ++j)
            if (j >= 0 && j < N) sum += in[j], ++n;
        out[i] = sum > 0. ? in[i] * n / sum - 1. : 0.;
    }
}

static double match(const double *a, const double *b, int shift)
{
    double ab = 0., aa = 0., bb = 0.;
    for (int i = 0; i < N; ++i) {
        int j = i + shift;
        if (j < 0 || j >= N) continue;
        ab += a[i] * b[j];
        aa += a[i] * a[i];
        bb += b[j] * b[j];
    }
    return aa > 1e-12 && bb > 1e-12 ? ab / sqrt(aa * bb) : 0.;
}

/* How far the pattern moved from a to b, in r_s; positive is outward. */
static double moved(const double *a, const double *b)
{
    int best = 0;
    double top = -2.;
    for (int s = -24; s <= 24; ++s) {
        double m = match(a, b, s);
        if (m > top) top = m, best = s;
    }
    double l = match(a, b, best - 1), r = match(a, b, best + 1), bend = l - 2. * top + r;
    return (best + (bend < 0. ? .5 * (l - r) / bend : 0.)) * DH;
}

static int failures;

static void expect(int ok, const char *what, double value)
{
    fprintf(stderr, "  %s %s: %.3f\n", ok ? "ok  " : "FAIL", what, value);
    if (!ok) ++failures;
}

static void measure(void)
{
    static double up[N], down[N], a[N], b[N];
    view = 0.f;
    double light = 0.;
    read_jets(30., up, down);
    for (int i = 0; i < N; ++i) light += up[i] + down[i];
    expect(light > 1e-3, "the jets are there to measure (summed light)", light);
    const double starts[3] = {30., 3600., 90000.};
    for (int fps = 30; fps <= 60; fps += 30)
        for (int s = 0; s < 3; ++s) {
            int inward = 0, still = 0, n = 2 * fps;
            double sum = 0.;
            for (int k = 0; k <= n; ++k) {
                read_jets(starts[s] + (double)k / fps, up, NULL);
                knots(up, b);
                if (k) {
                    double m = moved(a, b);
                    sum += m;
                    inward += m < -.01;
                    still += fabs(m) <= .01;
                }
                memcpy(a, b, sizeof a);
            }
            fprintf(stderr, "  %d fps t=%.0f: inward %d, still %d of %d, %.2f r_s/s\n", fps,
                    starts[s], inward, still, n, sum / n * fps);
            expect(inward <= n / 50 && still <= n / 5 && sum > 0., "knots move outward", sum / n * fps);
        }

    enum { LAGS = 600 };
    static double seen[LAGS + 1][N];
    double mean[N] = {0};
    for (int k = 0; k <= LAGS; ++k) {
        read_jets(k ? 104. + .1 * (k - 1) : 100., up, NULL);
        knots(up, seen[k]);
        for (int i = 0; i < N; ++i) mean[i] += seen[k][i] / (LAGS + 1);
    }
    double worst = -1.;
    for (int k = 0; k <= LAGS; ++k)
        for (int i = 0; i < N; ++i) seen[k][i] -= mean[i];
    for (int k = 1; k <= LAGS; ++k) {
        double m = match(seen[0], seen[k], 0);
        if (m > worst) worst = m;
    }
    expect(worst < .9, "closest repeat within a minute", worst);

    double alike = 0.;
    for (int k = 0; k < 8; ++k) {
        read_jets(20. + 7. * k, up, down);
        knots(up, a);
        knots(down, b);
        alike += match(a, b, 0) / 8.;
    }
    expect(alike < .7, "the two jets alike (correlation)", alike);
}

static void camera(const Path *p)
{
    static double a[N], b[N], up[N];
    if (p->path == 0) { /* the view tilts from side on to 50 degrees off */
        view = 0.f;
        read_jets(30., up, NULL);
        knots(up, a);
        view = .64f;
        read_jets(30., up, NULL);
        knots(up, b);
        expect(match(a, b, 0) > .9, "same knots from another angle (correlation)", match(a, b, 0));
        view = 0.f;
    }
    if (p->path == 1) { /* the frame limit follows the eye */
        reach = 140.f;
        read_jets(30., up, NULL);
        knots(up, a);
        reach = 20.f;
        read_jets(30., up, NULL);
        knots(up, b);
        expect(match(a, b, 0) > .99, "same knots as the frame limit shrinks", match(a, b, 0));
        reach = 140.f;
    }
}

int main(int argc, char **argv)
{
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, NULL, NULL);
    if (argc < 2 || !eglInitialize(d, NULL, NULL)) return 77;
    EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    eglBindAPI(EGL_OPENGL_ES_API);
    if (!eglChooseConfig(d, attrs, &cfg, 1, &n) || !n) return 77;
    EGLint ca[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, ca);
    EGLint sa[] = {EGL_WIDTH, 4, EGL_HEIGHT, 4, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(d, cfg, sa);
    if (surface == EGL_NO_SURFACE || !eglMakeCurrent(d, surface, surface, c)) return 77;

    GLuint tex, fb, vao;
    glGenTextures(1, &tex);
    glActiveTexture(GL_TEXTURE15);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32F, N, 2);
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return 77;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glViewport(0, 0, N, 2);

    FILE *f = fopen(argv[1], "rb");
    if (!f) return 1;
    static char frag[1 << 20];
    size_t got = fread(frag, 1, sizeof frag - 1, f);
    fclose(f);
    if (!got) return 1;

    for (size_t i = 0; i < sizeof paths / sizeof *paths; ++i) {
        GLuint p = program(frag, &paths[i]);
        fprintf(stderr, "%s:\n", paths[i].name);
        if (!p) return 1;
        use(p);
        measure();
        camera(&paths[i]);
        GLenum err = glGetError();
        if (err) {
            fprintf(stderr, "GL error 0x%x\n", err);
            return 1;
        }
    }
    return failures ? 1 : 0;
}
