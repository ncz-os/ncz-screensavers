/* Tidal disruption prototype: a star as particles on ballistic orbits around a black hole.
 * Units: GM_bh = 1, tidal radius = 1. The star is R = 0.01 with mass m = 1e-6 (so Gm/R^3 = 1: one dynamical time = 1).
 * Draw styles: 1 glowing points, 2 wireframe lattice over faint points, 3 voxel blocks.
 * Build: see build.sh. Controls: 1 2 3 style, B/b beta up/down, S star preset, space restart, Esc quit. */
#include <SDL3/SDL.h>
#include <errno.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef unsigned int GLuint; typedef int GLint; typedef unsigned int GLenum; typedef int GLsizei; typedef float GLfloat;
typedef char GLchar; typedef ptrdiff_t GLsizeiptr; typedef unsigned char GLboolean; typedef unsigned int GLbitfield;
#define GL_FALSE 0
#define GL_TRUE 1
#define GL_FLOAT 0x1406
#define GL_UNSIGNED_INT 0x1405
#define GL_POINTS 0
#define GL_TRIANGLES 4
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE0 0x84C0
#define GL_LINEAR 0x2601
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_REPEAT 0x2901
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_TRIANGLE_FAN 6
#define GL_LINES 1
#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_STATIC_DRAW 0x88E4
#define GL_DYNAMIC_DRAW 0x88E8
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_BLEND 0x0BE2
#define GL_DEPTH_TEST 0x0B71
#define GL_SRC_ALPHA 0x0302
#define GL_ONE 1
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_DEPTH_BUFFER_BIT 0x100
#define GL_RGBA 0x1908
#define GL_UNSIGNED_BYTE 0x1401
#define GL_RENDERER 0x1F01
#define GL_LESS 0x0201

#define GLF(ret, name, args) static ret (*name) args;
GLF(GLuint, glCreateShader, (GLenum)) GLF(void, glShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *))
GLF(void, glCompileShader, (GLuint)) GLF(void, glGetShaderiv, (GLuint, GLenum, GLint *))
GLF(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) GLF(GLuint, glCreateProgram, (void))
GLF(void, glAttachShader, (GLuint, GLuint)) GLF(void, glLinkProgram, (GLuint)) GLF(void, glGetProgramiv, (GLuint, GLenum, GLint *))
GLF(void, glUseProgram, (GLuint)) GLF(GLint, glGetUniformLocation, (GLuint, const GLchar *))
GLF(void, glUniform1f, (GLint, GLfloat)) GLF(void, glUniform2f, (GLint, GLfloat, GLfloat)) GLF(void, glUniform3f, (GLint, GLfloat, GLfloat, GLfloat))
GLF(void, glUniformMatrix3fv, (GLint, GLsizei, GLboolean, const GLfloat *))
GLF(void, glGenBuffers, (GLsizei, GLuint *)) GLF(void, glBindBuffer, (GLenum, GLuint))
GLF(void, glBufferData, (GLenum, GLsizeiptr, const void *, GLenum)) GLF(void, glBufferSubData, (GLenum, GLsizeiptr, GLsizeiptr, const void *))
GLF(void, glGenVertexArrays, (GLsizei, GLuint *)) GLF(void, glBindVertexArray, (GLuint))
GLF(void, glEnableVertexAttribArray, (GLuint)) GLF(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *))
GLF(void, glDrawArrays, (GLenum, GLint, GLsizei)) GLF(void, glDrawElements, (GLenum, GLsizei, GLenum, const void *))
GLF(void, glEnable, (GLenum)) GLF(void, glDisable, (GLenum)) GLF(void, glBlendFunc, (GLenum, GLenum))
GLF(void, glClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) GLF(void, glClear, (GLbitfield)) GLF(void, glViewport, (GLint, GLint, GLsizei, GLsizei))
GLF(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *)) GLF(void, glFinish, (void))
GLF(const unsigned char *, glGetString, (GLenum)) GLF(void, glBindAttribLocation, (GLuint, GLuint, const GLchar *))
GLF(void, glDepthFunc, (GLenum))
GLF(void, glGenTextures, (GLsizei, GLuint *)) GLF(void, glBindTexture, (GLenum, GLuint)) GLF(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *))
GLF(void, glTexParameteri, (GLenum, GLenum, GLint)) GLF(void, glActiveTexture, (GLenum)) GLF(void, glGenerateMipmap, (GLenum)) GLF(void, glUniform1i, (GLint, GLint))
#define LOAD(n) do { n = (void *)SDL_GL_GetProcAddress(#n); if (!n) { fprintf(stderr, "missing %s\n", #n); return 1; } } while (0)

/* ---- star model --------------------------------------------------------------------------------------------- */
#define MAXN 200000
static int N = 30000;
static double RS = 0.0435;          /* Schwarzschild radius in tidal radii (1 Msun star, 1e6 Msun hole) */
static double R_STAR = 0.01, M_STAR = 1e-6;
static float *pos, *vel, *rho0, *r0s;      /* pos/vel: xyz per particle */
static unsigned char *alive;
static double lane_xi[4000], lane_f[4000], lane_rho[4000]; static int lane_n; static double xi1;
static int ncore = 300;

typedef struct { const char *name; double n, q, rs, fcore, beta, gain; float lo[3], hi[3]; } Obj;
/* q = m/M_bh (sets size in tidal radii: R = q^(1/3)); rs = horizon radius in tidal radii (2GM/c^2 over the object's tidal radius) */
static const Obj OBJ[] = {
 {"red dwarf (M, 0.3 Msun)",      1.5, 3e-7,  0.094,  0.00, 1.0, 0.55, {0.60f,0.10f,0.03f}, {1.00f,0.50f,0.22f}},
 {"sun-like (G, 1 Msun)",         3.0, 1e-6,  0.042,  0.00, 1.4, 1.00, {0.90f,0.50f,0.12f}, {1.00f,0.95f,0.75f}},
 {"blue star (B, 5 Msun)",        3.0, 5e-6,  0.029,  0.00, 1.2, 1.60, {0.10f,0.28f,1.00f}, {0.80f,0.90f,1.00f}},
 {"red giant (1.2 Msun, core)",   1.5, 1.2e-6,0.0009, 0.30, 1.0, 1.20, {0.50f,0.07f,0.02f}, {1.00f,0.45f,0.18f}},
 {"white dwarf (0.6 Msun)",       1.5, 6e-5,  0.137,  0.00, 1.0, 0.90, {0.30f,0.50f,1.00f}, {0.90f,0.95f,1.00f}},
 {"neutron star (1.4 Msun)",      1.0, 0.25,  0.86,   0.00, 0.9, 1.40, {0.45f,0.65f,1.00f}, {1.00f,1.00f,1.00f}},
 {"gas giant planet",             1.0, 1e-9,  0.042,  0.00, 1.0, 0.80, {0.40f,0.22f,0.10f}, {0.90f,0.70f,0.45f}},
 {"comet / icy rubble",           0.0, 1e-11, 0.042,  0.00, 1.0, 0.80, {0.25f,0.45f,0.70f}, {0.90f,0.97f,1.00f}},
 {"asteroid (rocky rubble)",      0.0, 3e-11, 0.042,  0.00, 1.0, 0.70, {0.18f,0.14f,0.11f}, {0.80f,0.62f,0.45f}},
 {"rocky planet",                 0.5, 3e-9,  0.042,  0.00, 1.0, 0.75, {0.20f,0.12f,0.08f}, {1.00f,0.60f,0.28f}},
};
/* shape mode per object: 0 smooth (hydrostatic), 1 potato (stretched, fractal lumps), 2 angular rock (ridged + craters) */
static const int OBJ_SHAPE[] = {0,0,0,0,0,0,0,1,1,2};
static unsigned body_counter = 0, body_seed_user = 0;
static double close_k = 0, alpha_k = 1.;
static double SHP_A[3];
#define NOBJ ((int)(sizeof OBJ / sizeof OBJ[0]))
static int obj_kind = 1, obj_cycle = 1, rho_dirty = 1; static double fcore = 0;
static void lane_emden(double n) {
    double xi = 1e-4, th = 1., dth = 0., h = 1e-3, m = 0.; lane_n = 0;
    double rho_tab[4000], mt[4000], xt[4000]; int k = 0;
    while (th > 0. && k < 4000) {
        xt[k] = xi; rho_tab[k] = pow(th, n); mt[k] = m; k++;
        /* RK4 on y=(th,dth) */
        #define F(x, t, d, dt_out, dd_out) do { dt_out = d; dd_out = -pow(fmax(t, 0.), n) - 2. / (x) * d; } while (0)
        double k1t, k1d, k2t, k2d, k3t, k3d, k4t, k4d;
        F(xi, th, dth, k1t, k1d); F(xi + h / 2, th + h / 2 * k1t, dth + h / 2 * k1d, k2t, k2d);
        F(xi + h / 2, th + h / 2 * k2t, dth + h / 2 * k2d, k3t, k3d); F(xi + h, th + h * k3t, dth + h * k3d, k4t, k4d);
        m += xi * xi * pow(fmax(th, 0.), n) * h;
        th += h / 6 * (k1t + 2 * k2t + 2 * k3t + k4t); dth += h / 6 * (k1d + 2 * k2d + 2 * k3d + k4d); xi += h;
        /* Stop at the first zero of theta (surface); the k < 4000 bound is the safety net. */
        h = 1e-3 + (xi > 1 ? 4e-3 : 0);
    }
    lane_n = k; xi1 = xt[k - 1];
    double mtot = mt[k - 1] > 0 ? mt[k - 1] : 1.;
    for (int i = 0; i < k; i++) { lane_xi[i] = xt[i]; lane_f[i] = mt[i] / mtot; lane_rho[i] = rho_tab[i]; }
}
static double lane_lookup_f(double u, double *rho_out) {            /* radius fraction for mass fraction u */
    int lo = 0, hi = lane_n - 1;
    while (hi - lo > 1) { int mid = (lo + hi) / 2; if (lane_f[mid] < u) lo = mid; else hi = mid; }
    *rho_out = lane_rho[hi]; return lane_xi[hi] / xi1;
}
static double enclosed(double r) {                                  /* M(<r) in star masses */
    double x = r / R_STAR; if (x >= 1.) return 1.;
    double xi = x * xi1; int lo = 0, hi = lane_n - 1;
    while (hi - lo > 1) { int mid = (lo + hi) / 2; if (lane_xi[mid] < xi) lo = mid; else hi = mid; }
    return fcore + (1. - fcore) * lane_f[hi];
}
#define ETAB 512
static float etab[ETAB + 1];
static void build_etab(void) { for (int i = 0; i <= ETAB; i++) etab[i] = (float)enclosed(R_STAR * i / (double)ETAB); }
static inline double enclosed_fast(double d) { double x = d / R_STAR * ETAB; if (x >= ETAB) return 1.; int i = (int)x; double f = x - i; return etab[i] * (1 - f) + etab[i + 1] * f; }
static uint64_t rs_state = 88172645463325252ull;
static double rnd(void) { rs_state ^= rs_state << 13; rs_state ^= rs_state >> 7; rs_state ^= rs_state << 17; return (rs_state >> 11) * (1. / 9007199254740992.); }
static double gauss(void) { return sqrt(-2. * log(fmax(rnd(), 1e-12))) * cos(6.283185307 * rnd()); }

static int cmp_r0(const void *a, const void *b) { float x = r0s[*(const int *)a], y = r0s[*(const int *)b]; return (x > y) - (x < y); }
static double beta_param = 1.0, beta_user = 0; static int star_kind = 0; static double sim_t; static double cx, cy, cz, cvx, cvy, cvz;
/* ---- fractal body shapes: 3D value noise in the body's own frame, no axis-aligned lattice lines ------------------ */
static inline unsigned hash3u(int x, int y, int z, unsigned sd) {
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)z * 2147483647u + sd * 1274126177u;
    h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16);
}
static inline double q5(double t) { return t * t * t * (t * (t * 6. - 15.) + 10.); }
static double vnoise3(double x, double y, double z, unsigned sd) {
    int xi = (int)floor(x), yi = (int)floor(y), zi = (int)floor(z); double fx = q5(x - xi), fy = q5(y - yi), fz = q5(z - zi);
    #define H(a, b, c) (hash3u(xi + (a), yi + (b), zi + (c), sd) * (1. / 4294967295.))
    double c00 = H(0,0,0) + (H(1,0,0) - H(0,0,0)) * fx, c10 = H(0,1,0) + (H(1,1,0) - H(0,1,0)) * fx;
    double c01 = H(0,0,1) + (H(1,0,1) - H(0,0,1)) * fx, c11 = H(0,1,1) + (H(1,1,1) - H(0,1,1)) * fx;
    #undef H
    double c0 = c00 + (c10 - c00) * fy, c1 = c01 + (c11 - c01) * fy; return c0 + (c1 - c0) * fz;
}
static double fbm3(double x, double y, double z, unsigned sd, int oct, double gain, int ridged) {
    double a = 1., f = 1., sum = 0., norm = 0.;
    for (int i = 0; i < oct; i++) {
        double n = vnoise3(x * f + 17.3 * i, y * f - 9.1 * i, z * f + 5.7 * i, sd + 131u * i);
        if (ridged) n = 1. - fabs(2. * n - 1.);                 /* sharp creases, rounded valleys */
        sum += a * n; norm += a; a *= gain; f *= 2.03;
    }
    return sum / norm;
}
#define MAXCR 12
static double cr_c[MAXCR][3], cr_w[MAXCR], cr_d[MAXCR]; static int n_cr;
/* Radius scale at unit direction u for the current body (1 = the smooth sphere). */
static double shape_scale(const double *u, int mode, unsigned sd) {
    double x = u[0] * SHP_A[0], y = u[1] * SHP_A[1], z = u[2] * SHP_A[2];  /* stretched: random elongation */
    if (mode == 1) return 1. + 0.55 * (fbm3(x * 1.4, y * 1.4, z * 1.4, sd, 4, 0.52, 0) - 0.5) * 2.;
    double r = 1. + 0.40 * (fbm3(x * 1.7, y * 1.7, z * 1.7, sd, 5, 0.50, 1) - 0.5) * 2.;
    for (int k = 0; k < n_cr; k++) {                                       /* craters: smooth dents with a raised rim */
        double dt = u[0] * cr_c[k][0] + u[1] * cr_c[k][1] + u[2] * cr_c[k][2]; double ang = acos(fmax(-1., fmin(1., dt)));
        double t = ang / cr_w[k]; if (t < 1.) r -= cr_d[k] * (1. - t * t) * (1. - t * t); else if (t < 1.5) r += 0.25 * cr_d[k] * sin((t - 1.) * 6.283185 );
    }
    return r;
}
static void shape_setup(int mode) {
    unsigned h = hash3u((int)body_counter, 7, (int)body_seed_user, 99u); body_counter++;
    for (int i = 0; i < 3; i++) { h = hash3u((int)h, i, 3, 5u); SHP_A[i] = 0.72 + 0.62 * (h * (1. / 4294967295.)); }
    double m = (SHP_A[0] * SHP_A[1] * SHP_A[2]); m = cbrt(m); for (int i = 0; i < 3; i++) SHP_A[i] /= m;    /* keep the volume */
    n_cr = 0; if (mode == 2) { n_cr = 5 + (int)(hash3u((int)h, 11, 0, 1u) % 6);
        for (int k = 0; k < n_cr; k++) { double zc = 2 * (hash3u((int)h, k, 1, 2u) * (1. / 4294967295.)) - 1, ac = 6.283185 * (hash3u((int)h, k, 2, 3u) * (1. / 4294967295.)), sc = sqrt(1 - zc * zc);
            cr_c[k][0] = sc * cos(ac); cr_c[k][1] = sc * sin(ac); cr_c[k][2] = zc;
            cr_w[k] = 0.25 + 0.35 * (hash3u((int)h, k, 3, 4u) * (1. / 4294967295.)); cr_d[k] = 0.10 + 0.22 * (hash3u((int)h, k, 4, 5u) * (1. / 4294967295.)); } }
}
static void init_star(void) {
    /* star kind 0: low-mass convective, n=1.5, fully disrupts at beta~1; kind 1: sun-like, n=3, centrally concentrated */
    { const Obj *o = &OBJ[obj_kind]; R_STAR = cbrt(o->q); M_STAR = o->q; RS = o->rs; fcore = o->fcore; if (beta_user <= 0) beta_param = o->beta; rho_dirty = 1;
      lane_emden(o->n); build_etab(); }
    double rp = 1. / beta_param, r_start = 4.0;
    double cosv = 2. * rp / r_start - 1.; double nu = -acos(fmax(-1., fmin(1., cosv)));
    double h = sqrt(2. * rp);
    double rr = 2. * rp / (1. + cos(nu));
    double sx = rr * cos(nu), sy = rr * sin(nu);
    double vr = sin(nu) / h, vt = (1. + cos(nu)) / h;
    double svx = vr * cos(nu) - vt * sin(nu), svy = vr * sin(nu) + vt * cos(nu);
    int shp_mode = OBJ_SHAPE[obj_kind]; unsigned shp_sd = 0; if (shp_mode) { shape_setup(shp_mode); shp_sd = hash3u((int)body_counter, 3, (int)body_seed_user, 41u); }
    /* generate particles, sorted so the innermost come first */
    for (int i = 0; i < N; i++) {
        double rhoc; double rf = lane_lookup_f(rnd(), &rhoc) * R_STAR;
        if (fcore > 0 && i < (int)(0.06 * N)) { rf *= 0.03; rhoc = 1.5; }
        double z = 2 * rnd() - 1, a = 6.283185307 * rnd(), s = sqrt(1 - z * z);
        r0s[i] = (float)rf; rho0[i] = (float)rhoc;
        double rr_ = rf;
        if (shp_mode) { double u3[3] = { s * cos(a), s * sin(a), z }; double fr = rf / R_STAR, w = pow(fr, 1.6);
            rr_ = rf * (1. + (shape_scale(u3, shp_mode, shp_sd) - 1.) * w); }
        pos[3 * i] = (float)(rr_ * s * cos(a)); pos[3 * i + 1] = (float)(rr_ * s * sin(a)); pos[3 * i + 2] = (float)(rr_ * z);
    }
    /* sort by radius (simple counting by selection into order via index sort) */
    int *ord = malloc(sizeof(int) * N); for (int i = 0; i < N; i++) ord[i] = i;
    /* radix-ish: qsort with r0s */
    qsort(ord, N, sizeof(int), cmp_r0);
    float *tp = malloc(sizeof(float) * 3 * N), *tr = malloc(sizeof(float) * N), *tq = malloc(sizeof(float) * N);
    for (int i = 0; i < N; i++) { memcpy(&tp[3 * i], &pos[3 * ord[i]], 12); tr[i] = r0s[ord[i]]; tq[i] = rho0[ord[i]]; }
    memcpy(pos, tp, sizeof(float) * 3 * N); memcpy(r0s, tr, sizeof(float) * N); memcpy(rho0, tq, sizeof(float) * N);
    free(tp); free(tr); free(tq); free(ord);
    for (int i = 0; i < N; i++) {
        double r = fmax(r0s[i], 0.05 * R_STAR);
        double sig = 0.42 * sqrt(M_STAR * enclosed(r) / r);
        vel[3 * i] = (float)(svx + sig * gauss()); vel[3 * i + 1] = (float)(svy + sig * gauss()); vel[3 * i + 2] = (float)(sig * gauss());
        pos[3 * i] += (float)sx; pos[3 * i + 1] += (float)sy; alive[i] = 1;
    }
    sim_t = 0.; cx = sx; cy = sy; cz = 0; cvx = svx; cvy = svy; cvz = 0;
    rs_state = 88172645463325252ull;
}
static void accel(const float *p, double *ax, double *ay, double *az, double ccx, double ccy, double ccz) {
    /* Gravity toward the hole (horizon-shifted 1/r^2) plus, within 10 R_STAR of the core
     * centroid, the analytic enclosed-mass pull of the star. The core particles do not pull on
     * each other; ncore only locates the centroid. */
    double x = p[0], y = p[1], z = p[2], r2 = x * x + y * y + z * z, r = sqrt(r2);
    double d = r - RS; if (d < 0.02) d = 0.02;
    double g = -1. / (d * d * r);
    double dx = x - ccx, dy = y - ccy, dz = z - ccz, d2 = dx * dx + dy * dy + dz * dz;
    if (d2 > 4. * R_STAR * R_STAR * 25.) { *ax = g * x; *ay = g * y; *az = g * z; return; }
    double dd = sqrt(d2), eps = 0.12 * R_STAR;
    double gs = -M_STAR * enclosed_fast(dd) / ((d2 + eps * eps) * sqrt(d2 + eps * eps));
    *ax = g * x + gs * dx; *ay = g * y + gs * dy; *az = g * z + gs * dz;
}
static void step(double dt) {
    /* The 300 innermost particles (sorted first by init_star) only locate the core centroid and
     * its velocity; the star's pull on every particle is the analytic enclosed-mass profile in
     * accel(). There is no core-core pair interaction. */
    double ccx = 0, ccy = 0, ccz = 0, cvx_ = 0, cvy_ = 0, cvz_ = 0; int nc = 0;
    for (int k = 0; k < ncore; k++) { if (!alive[k]) continue; ccx += pos[3 * k]; ccy += pos[3 * k + 1]; ccz += pos[3 * k + 2];
        cvx_ += vel[3 * k]; cvy_ += vel[3 * k + 1]; cvz_ += vel[3 * k + 2]; nc++; }
    if (nc) { ccx /= nc; ccy /= nc; ccz /= nc; cvx_ /= nc; cvy_ /= nc; cvz_ /= nc; cx = ccx; cy = ccy; cz = ccz; cvx = cvx_; cvy = cvy_; cvz = cvz_; }
    for (int i = 0; i < N; i++) {
        if (!alive[i]) continue;
        float *p = &pos[3 * i], *v = &vel[3 * i]; double ax, ay, az;
        accel(p, &ax, &ay, &az, ccx, ccy, ccz);
        v[0] += (float)(0.5 * dt * ax); v[1] += (float)(0.5 * dt * ay); v[2] += (float)(0.5 * dt * az);
        p[0] += (float)(dt * v[0]); p[1] += (float)(dt * v[1]); p[2] += (float)(dt * v[2]);
        accel(p, &ax, &ay, &az, ccx + dt * cvx, ccy + dt * cvy, ccz + dt * cvz);
        v[0] += (float)(0.5 * dt * ax); v[1] += (float)(0.5 * dt * ay); v[2] += (float)(0.5 * dt * az);
        if (p[0] * p[0] + p[1] * p[1] + p[2] * p[2] < (RS * 1.02) * (RS * 1.02)) alive[i] = 0;
    }
    sim_t += dt;
}

/* ---- rendering ---------------------------------------------------------------------------------------------- */
static const char *VS =
 "#version 300 es\nprecision highp float;\n"
 "layout(location=0) in vec3 aPos; layout(location=1) in float aRho;\n"
 "uniform mat3 uRot; uniform vec2 uCenter; uniform float uInvW; uniform float uAspect; uniform float uSize; uniform float uPx; uniform float uMode;\n"
 "uniform float uScreen; uniform vec2 uBH; uniform float uEin; uniform float uLens;\n"
 "out float vRho; out float vDepth;\n"
 "void main(){ vRho=aRho;\n"
 " if(uScreen>.5){ gl_Position=vec4(aPos.xy,0.,1.); gl_PointSize=uSize; vDepth=0.; return; }\n"
 " vec3 q=uRot*(aPos-vec3(uCenter,0.));\n"
 " if(uLens>.5){ vec2 b=q.xy-uBH; float r=max(length(b),1e-5); float e2=uEin*max(q.z,0.); float rp=.5*(r+sqrt(r*r+4.*e2)); q.xy=uBH+b/r*rp; }\n"
 " gl_Position=vec4(q.x*uInvW/uAspect,q.y*uInvW,q.z*uInvW*.25,1.);\n"
 " gl_PointSize=uSize; vDepth=q.z; }\n";
static const char *FS =
 "#version 300 es\nprecision highp float;\n"
 "in float vRho; in float vDepth; uniform float uMode; uniform float uAlpha; uniform vec3 uLo; uniform vec3 uHi; uniform float uTint; out vec4 o;\n"
 "vec3 ramp(float r){ r=clamp(r,0.,1.); vec3 a=vec3(.10,.22,.95),b=vec3(.1,.8,.95),c=vec3(1.,.85,.2),d=vec3(1.,.97,.9);\n"
 " return r<.4?mix(a,b,r/.4):(r<.75?mix(b,c,(r-.4)/.35):mix(c,d,(r-.75)/.25)); }\n"
 "void main(){ vec3 col=ramp(pow(vRho,.45)); if(uTint>.5){ float t=pow(clamp(vRho,0.,1.),.6); col=mix(uLo,uHi,t)+vec3(.5)*smoothstep(.9,1.4,vRho); }\n"
 " if(uMode<.5){ vec2 d=gl_PointCoord-.5; float r=length(d)*2.; if(r>1.)discard; float f=(1.-r*r); o=vec4(col*f*uAlpha*(1.-.7*clamp(vRho,0.,1.)),1.);} \n"
 " else if(uMode<1.5){ o=vec4(col*uAlpha,1.); }\n"
 " else if(uMode>4.5){ o=vec4(0.,0.,0.,1.); }\n else if(uMode>2.5){ if(length(gl_PointCoord-.5)>.5)discard; o=vec4(0.,0.,0.,1.); }\n"
 " else { vec2 d=abs(gl_PointCoord-.5)*2.; float e=max(d.x,d.y); float bevel=smoothstep(.72,1.,e); vec3 c=col*(.55+.45*(1.-bevel))*(1.-.35*bevel); o=vec4(c,1.);} }\n";

static GLuint mkprog2(const char *VS, const char *FS) {
    GLuint v = glCreateShader(GL_VERTEX_SHADER), f = glCreateShader(GL_FRAGMENT_SHADER), p = glCreateProgram(); GLint ok; char log[2048];
    glShaderSource(v, 1, &VS, NULL); glCompileShader(v); glGetShaderiv(v, GL_COMPILE_STATUS, &ok); if (!ok) { glGetShaderInfoLog(v, 2048, NULL, log); fprintf(stderr, "vs: %s\n", log); exit(1); }
    glShaderSource(f, 1, &FS, NULL); glCompileShader(f); glGetShaderiv(f, GL_COMPILE_STATUS, &ok); if (!ok) { glGetShaderInfoLog(f, 2048, NULL, log); fprintf(stderr, "fs: %s\n", log); exit(1); }
    glAttachShader(p, v); glAttachShader(p, f); glLinkProgram(p); glGetProgramiv(p, GL_LINK_STATUS, &ok); if (!ok) { fprintf(stderr, "link failed\n"); exit(1); }
    return p;
}
static const char *BGVS = "#version 300 es\nprecision highp float;\nout vec2 vN; void main(){ vec2 p=vec2((gl_VertexID<<1)&2, gl_VertexID&2); vN=p*2.-1.; gl_Position=vec4(vN,0.,1.); }\n";
static const char *BGFS =
 "#version 300 es\nprecision highp float;\nin vec2 vN; uniform sampler2D uTex; uniform vec2 uBH; uniform float uTE; uniform float uAsp; uniform vec2 uView; uniform float uFov; uniform float uExp; out vec4 o;\n"
 "void main(){ vec2 a=vec2(vN.x*uAsp,vN.y); vec2 b=vec2(uBH.x*uAsp,uBH.y); vec2 p=a-b; float r2=max(dot(p,p),1e-5); vec2 q=b+p-uTE*uTE*p/r2;\n"
 " vec3 d=normalize(vec3(q.x*uFov,q.y*uFov,-1.)); float cy=cos(uView.x),sy=sin(uView.x),cp=cos(uView.y),sp=sin(uView.y);\n"
 " d=vec3(d.x,cp*d.y-sp*d.z,sp*d.y+cp*d.z); d=vec3(cy*d.x+sy*d.z,d.y,-sy*d.x+cy*d.z);\n"
 " float lon=atan(d.x,-d.z), lat=asin(clamp(d.y,-1.,1.)); vec2 uv=vec2(lon/6.2831853+.5,.5-lat/3.1415927);\n"
 " o=vec4(texture(uTex,uv).rgb*uExp,1.); }\n";
static GLuint mkprog(void) { return mkprog2(VS, FS); }

int main(int argc, char **argv) {
    const char *bg_path = NULL; float bg_exp = 1.f;
    int style = 1, bench_s = 0, shot_frame = -1; const char *shot_path = "shot.ppm"; int fullscreen = 0; int win_w = 1280, win_h = 800;
    /* Strict int parse: rejects non-numeric input that atoi silently turns into 0. */
    #define PARSE_INT(arg, out) do { const char *_s = (argv)[++i], *_e; long _v = strtol(_s, (char **)&_e, 10); \
        if (_e == _s || *_e) { fprintf(stderr, "invalid number: %s\n", _s); return 1; } (out) = (int)_v; } while (0)
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--n") && i + 1 < argc) PARSE_INT(argv, N);
        else if (!strcmp(argv[i], "--style") && i + 1 < argc) PARSE_INT(argv, style);
        else if (!strcmp(argv[i], "--beta") && i + 1 < argc) { beta_param = atof(argv[++i]); beta_user = beta_param; }
        else if (!strcmp(argv[i], "--alpha") && i + 1 < argc) { alpha_k = atof(argv[++i]); }
        else if (!strcmp(argv[i], "--close") && i + 1 < argc) { close_k = atof(argv[++i]); }
        else if (!strcmp(argv[i], "--bodyseed") && i + 1 < argc) { body_seed_user = (unsigned)atoi(argv[++i]); }
        /* Wrap into [0, NOBJ) so negative indices cannot read before OBJ[]. */
        else if (!strcmp(argv[i], "--star") && i + 1 < argc) { long v; PARSE_INT(argv, v); obj_kind = (int)(((v % NOBJ) + NOBJ) % NOBJ); obj_cycle = 0; }
        else if (!strcmp(argv[i], "--bench") && i + 1 < argc) PARSE_INT(argv, bench_s);
        else if (!strcmp(argv[i], "--shot") && i + 2 < argc) { PARSE_INT(argv, shot_frame); shot_path = argv[++i]; }
        else if (!strcmp(argv[i], "--fullscreen")) fullscreen = 1;
        else if (!strcmp(argv[i], "--bg") && i + 1 < argc) bg_path = argv[++i];
        else if (!strcmp(argv[i], "--bgexp") && i + 1 < argc) bg_exp = (float)atof(argv[++i]);
    }
    /* Clamp N into [1, MAXN]: 0 would divide by N below, and negatives would reach calloc. */
    if (N < 1) N = 1;
    if (N > MAXN) N = MAXN;
    pos = calloc(3 * N, 4); vel = calloc(3 * N, 4); rho0 = calloc(N, 4); r0s = calloc(N, 4); alive = calloc(N, 1);
    if (!pos || !vel || !rho0 || !r0s || !alive) { fprintf(stderr, "out of memory for N=%d\n", N); return 1; }
    SDL_SetHintWithPriority(SDL_HINT_OPENGL_ES_DRIVER, "1", SDL_HINT_OVERRIDE); SDL_SetHintWithPriority(SDL_HINT_VIDEO_FORCE_EGL, "1", SDL_HINT_OVERRIDE);
    const char *bp = SDL_GetBasePath(); char angle[1200]; snprintf(angle, sizeof angle, "%slibANGLE.dylib", bp ? bp : "");
    const char *envA = getenv("TDE_ANGLE"); if (envA) snprintf(angle, sizeof angle, "%s", envA);
    if (access(angle, R_OK) == 0) { SDL_SetHintWithPriority("SDL_EGL_LIBRARY", angle, SDL_HINT_DEFAULT); SDL_SetHintWithPriority("SDL_OPENGL_LIBRARY", angle, SDL_HINT_DEFAULT); }
    if (!SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "init: %s\n", SDL_GetError()); return 1; }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 16);
    SDL_Window *w = SDL_CreateWindow("tde", win_w, win_h, SDL_WINDOW_OPENGL | SDL_WINDOW_HIGH_PIXEL_DENSITY | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
    if (!w) { fprintf(stderr, "window: %s\n", SDL_GetError()); return 1; }
    SDL_GLContext ctx = SDL_GL_CreateContext(w); if (!ctx) { fprintf(stderr, "ctx: %s\n", SDL_GetError()); return 1; }
    SDL_GL_SetSwapInterval(bench_s ? 0 : 1);
    LOAD(glCreateShader); LOAD(glShaderSource); LOAD(glCompileShader); LOAD(glGetShaderiv); LOAD(glGetShaderInfoLog); LOAD(glCreateProgram); LOAD(glAttachShader);
    LOAD(glLinkProgram); LOAD(glGetProgramiv); LOAD(glUseProgram); LOAD(glGetUniformLocation); LOAD(glUniform1f); LOAD(glUniform2f); LOAD(glUniform3f); LOAD(glUniformMatrix3fv);
    LOAD(glGenBuffers); LOAD(glBindBuffer); LOAD(glBufferData); LOAD(glBufferSubData); LOAD(glGenVertexArrays); LOAD(glBindVertexArray); LOAD(glEnableVertexAttribArray);
    LOAD(glVertexAttribPointer); LOAD(glDrawArrays); LOAD(glDrawElements); LOAD(glEnable); LOAD(glDisable); LOAD(glBlendFunc); LOAD(glClearColor); LOAD(glClear);
    LOAD(glViewport); LOAD(glReadPixels); LOAD(glFinish); LOAD(glGetString); LOAD(glDepthFunc); LOAD(glGenTextures); LOAD(glBindTexture); LOAD(glTexImage2D); LOAD(glTexParameteri); LOAD(glActiveTexture); LOAD(glGenerateMipmap); LOAD(glUniform1i);
    fprintf(stderr, "renderer=%s N=%d\n", glGetString(GL_RENDERER), N);
    GLuint prog = mkprog();
    GLint uRot = glGetUniformLocation(prog, "uRot"), uCenter = glGetUniformLocation(prog, "uCenter"), uInvW = glGetUniformLocation(prog, "uInvW"),
          uAspect = glGetUniformLocation(prog, "uAspect"), uSize = glGetUniformLocation(prog, "uSize"), uMode = glGetUniformLocation(prog, "uMode"), uAlpha = glGetUniformLocation(prog, "uAlpha"), uScreen = glGetUniformLocation(prog, "uScreen"), uBH = glGetUniformLocation(prog, "uBH"), uEin = glGetUniformLocation(prog, "uEin"), uLens = glGetUniformLocation(prog, "uLens"), uLo = glGetUniformLocation(prog, "uLo"), uHi = glGetUniformLocation(prog, "uHi"), uTint = glGetUniformLocation(prog, "uTint");
    GLuint bgprog = 0, bgtex = 0; GLint bgBH = 0, bgTE = 0, bgAsp = 0, bgView = 0, bgFov = 0, bgExp = 0, bgTx = 0;
    if (bg_path) {
        SDL_Surface *sf = SDL_LoadBMP(bg_path); if (!sf) { fprintf(stderr, "bg: %s\n", SDL_GetError()); return 1; }
        SDL_Surface *s2 = SDL_ConvertSurface(sf, SDL_PIXELFORMAT_RGBA32); SDL_DestroySurface(sf); if (!s2) return 1;
        glGenTextures(1, &bgtex); glBindTexture(GL_TEXTURE_2D, bgtex); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, s2->w, s2->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, s2->pixels);
        glGenerateMipmap(GL_TEXTURE_2D); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); fprintf(stderr, "bg %dx%d\n", s2->w, s2->h); SDL_DestroySurface(s2);
        bgprog = mkprog2(BGVS, BGFS); bgBH = glGetUniformLocation(bgprog, "uBH"); bgTE = glGetUniformLocation(bgprog, "uTE"); bgAsp = glGetUniformLocation(bgprog, "uAsp"); bgView = glGetUniformLocation(bgprog, "uView");
        bgFov = glGetUniformLocation(bgprog, "uFov"); bgExp = glGetUniformLocation(bgprog, "uExp"); bgTx = glGetUniformLocation(bgprog, "uTex");
    }
    init_star();
    GLuint vao, vbo_pos, vbo_rho, ebo; glGenVertexArrays(1, &vao); glBindVertexArray(vao); glGenBuffers(1, &vbo_pos); glGenBuffers(1, &vbo_rho); glGenBuffers(1, &ebo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_pos); glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(float) * 3 * N, NULL, GL_DYNAMIC_DRAW); glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, 0);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_rho); glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(float) * N, rho0, GL_STATIC_DRAW); glEnableVertexAttribArray(1); glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 4, 0);
    /* lattice: nearest neighbours among a random subset in the initial configuration */
    int M = N < 4000 ? N : 4000; unsigned int *lines = malloc(sizeof(unsigned) * M * 8); int nl = 0;
    int *sub = malloc(sizeof(int) * M); for (int i = 0; i < M; i++) sub[i] = (int)(rnd() * N) % N;
    for (int a = 0; a < M; a++) {
        float best[3] = {1e30f, 1e30f, 1e30f}; int bi[3] = {-1, -1, -1};
        for (int b = 0; b < M; b++) { if (a == b) continue; float dx = pos[3 * sub[a]] - pos[3 * sub[b]], dy = pos[3 * sub[a] + 1] - pos[3 * sub[b] + 1], dz = pos[3 * sub[a] + 2] - pos[3 * sub[b] + 2]; float d = dx * dx + dy * dy + dz * dz;
            for (int k = 0; k < 3; k++) if (d < best[k]) { for (int m = 2; m > k; m--) { best[m] = best[m - 1]; bi[m] = bi[m - 1]; } best[k] = d; bi[k] = b; break; } }
        for (int k = 0; k < 3; k++) if (bi[k] >= 0) { lines[nl++] = sub[a]; lines[nl++] = sub[bi[k]]; }
    }
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo); glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)sizeof(unsigned) * nl, lines, GL_STATIC_DRAW);
    /* voxel buffers */
    /* One buffer serves both the voxel cells and the fixed 1200-point screen-space block below
     * (240 ring + 960 disc points). Size it for whichever needs more, so neither upload can
     * exceed the buffer and be silently rejected by GL. */
    #define NSCR 1200
    int nvox_cap = N > NSCR ? N : NSCR;
    float *vox = malloc(sizeof(float) * 4 * (size_t)nvox_cap);
    GLuint vbo_vox; glGenBuffers(1, &vbo_vox); glBindBuffer(GL_ARRAY_BUFFER, vbo_vox); glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(float) * 4 * nvox_cap, NULL, GL_DYNAMIC_DRAW);
    int GRID = 56; float *gsum = calloc((size_t)GRID * GRID * GRID, 4), *gcnt = calloc((size_t)GRID * GRID * GRID, 4);

    int NST = 2500; float *st = malloc(sizeof(float) * 4 * NST); for (int i = 0; i < NST; i++) { st[4*i] = (float)(2*rnd()-1); st[4*i+1] = (float)(2*rnd()-1); st[4*i+2] = 0; st[4*i+3] = (float)(0.05 + 0.3 * pow(rnd(), 3.)); }
    GLuint vbo_st; glGenBuffers(1, &vbo_st); glBindBuffer(GL_ARRAY_BUFFER, vbo_st); glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(float) * 4 * NST, st, GL_STATIC_DRAW);
    float *scr = malloc(sizeof(float) * 4 * NSCR);
    double W = 0.05, fx = cx, fy = cy; double yaw = 0.3; double pitch = 1.0;
    Uint64 t0 = SDL_GetTicksNS(), tlast = t0, tstat = t0; int frames = 0, fstat = 0; double sim_ms = 0, draw_ms = 0; int running = 1; double wall = 0;
    while (running) {
        SDL_Event e; while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) running = 0;
            else if (e.type == SDL_EVENT_KEY_DOWN) {
                SDL_Keycode k = e.key.key;
                if (k == SDLK_ESCAPE || k == SDLK_Q) running = 0;
                else if (k == SDLK_1) style = 1; else if (k == SDLK_2) style = 2; else if (k == SDLK_3) style = 3;
                else if (k == SDLK_B) { beta_param = (e.key.mod & SDL_KMOD_SHIFT) ? fmin(3., beta_param + .2) : fmax(.4, beta_param - .2); init_star(); }
                else if (k == SDLK_S) { obj_kind = (obj_kind + 1) % NOBJ; obj_cycle = 0; init_star(); } else if (k == SDLK_SPACE) init_star();
            }
        }
        if (rho_dirty) { glBindBuffer(GL_ARRAY_BUFFER, vbo_rho); glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)sizeof(float) * N, rho0); rho_dirty = 0; }
        Uint64 now = SDL_GetTicksNS(); double dtw = (now - tlast) * 1e-9; tlast = now; wall += dtw;
        double ts = SDL_GetTicksNS();
        /* time warp: smaller steps near the hole */
        double rc = sqrt(cx * cx + cy * cy + cz * cz); double dt = 0.0006 * pow(fmax(fmin(rc, 6.), 0.2), 1.5);
        for (int s = 0; s < 10; s++) step(dt);
        sim_ms += (SDL_GetTicksNS() - ts) * 1e-6;
        if (sim_t > 14.) { if (obj_cycle) obj_kind = (obj_kind + 1) % NOBJ; init_star(); }
        /* camera: focus on the particle cloud */
        double mx = 0, my = 0, n = 0; for (int i = 0; i < N; i += 7) if (alive[i]) { mx += pos[3 * i]; my += pos[3 * i + 1]; n++; }
        if (n > 0) { mx /= n; my /= n; double v2 = 0; for (int i = 0; i < N; i += 7) if (alive[i]) { double dx = pos[3 * i] - mx, dy = pos[3 * i + 1] - my; v2 += dx * dx + dy * dy; } double rms = sqrt(v2 / n);
            double wantW = fmax(3.5 * R_STAR, 2.6 * rms); if (wantW > 6.0) wantW = 6.0; double wantx = mx, wanty = my;
            if (wantW > 0.25) { double mixv = fmin(1., (wantW - .25) / .6); wantx *= (1 - mixv * .6); wanty *= (1 - mixv * .6); }
            double k = 1. - exp(-dtw * 3.0); W += (wantW - W) * k; fx = wantx; fy = wanty; }
        if (close_k > 0) { double sx_ = 0, sy_ = 0; int nn_ = 0; for (int k = 0; k < ncore; k++) { if (!alive[k]) continue; sx_ += pos[3 * k]; sy_ += pos[3 * k + 1]; nn_++; }
            if (nn_) { fx = sx_ / nn_; fy = sy_ / nn_; } W = close_k * R_STAR; }
        yaw += dtw * 0.04;
        int pw, ph; SDL_GetWindowSizeInPixels(w, &pw, &ph); glViewport(0, 0, pw, ph);
        double ts2 = SDL_GetTicksNS();
        glClearColor(0.01f, 0.012f, 0.025f, 1.f); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        float cyaw = cosf((float)yaw), syaw = sinf((float)yaw), cp = cosf((float)pitch), sp = sinf((float)pitch);
        /* rot = Rx(pitch) * Rz(yaw), column-major for GL */
        float Rz[9] = {cyaw, syaw, 0, -syaw, cyaw, 0, 0, 0, 1}, Rx[9] = {1, 0, 0, 0, cp, sp, 0, -sp, cp}, R[9];
        for (int c = 0; c < 3; c++) for (int r = 0; r < 3; r++) { float s = 0; for (int k = 0; k < 3; k++) s += Rx[k * 3 + r] * Rz[c * 3 + k]; R[c * 3 + r] = s; }
        if (bgprog) {
            float bhx0 = -(R[0]*(float)fx + R[3]*(float)fy), bhy0 = -(R[1]*(float)fx + R[4]*(float)fy);
            float bnx = bhx0 * (float)(1. / W) / ((float)pw / ph), bny = bhy0 * (float)(1. / W);
            float te = (float)(RS * 1.5 / W) * 1.35f; if (te > 0.7f) te = 0.7f; if (te < 0.02f) te = 0.02f;
            glUseProgram(bgprog); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, bgtex); glUniform1i(bgTx, 0); glUniform2f(bgBH, bnx, bny); glUniform1f(bgTE, te);
            glUniform1f(bgAsp, (float)pw / ph); glUniform2f(bgView, (float)(wall * 0.01 + 0.5), 0.15f); glUniform1f(bgFov, 0.9f); glUniform1f(bgExp, bg_exp);
            glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glBindVertexArray(vao); glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        glUseProgram(prog); glUniformMatrix3fv(uRot, 1, GL_FALSE, R); glUniform2f(uCenter, (float)fx, (float)fy); glUniform1f(uInvW, (float)(1. / W)); glUniform1f(uAspect, (float)pw / (float)ph);
        glBindVertexArray(vao); glBindBuffer(GL_ARRAY_BUFFER, vbo_pos); glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)sizeof(float) * 3 * N, pos);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, 0); glBindBuffer(GL_ARRAY_BUFFER, vbo_rho); glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 4, 0); glBindBuffer(GL_ARRAY_BUFFER, vbo_pos);
        float ppx = (float)ph / 800.f;
        { /* BH view-plane position and lensing uniforms */
          float bhx = -(R[0]*(float)fx + R[3]*(float)fy), bhy = -(R[1]*(float)fx + R[4]*(float)fy);
          glUniform2f(uBH, bhx, bhy); glUniform1f(uEin, (float)(2. * RS * 2.)); glUniform3f(uLo, .45f, .52f, .75f); glUniform3f(uHi, .9f, .92f, 1.f); glUniform1f(uTint, 1.f); glUniform1f(uScreen, 1.f); glUniform1f(uMode, 1.f); glUniform1f(uAlpha, 1.f); glUniform1f(uSize, 1.f * ppx);
          glBindBuffer(GL_ARRAY_BUFFER, vbo_st); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 16, 0); glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 16, (void *)12);
          if (!bgprog) { glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE); glDrawArrays(GL_POINTS, 0, NST); glDisable(GL_BLEND); } glUniform1f(uScreen, 0.f); glUniform1f(uLens, 1.f);
          glBindBuffer(GL_ARRAY_BUFFER, vbo_pos); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, 0); glBindBuffer(GL_ARRAY_BUFFER, vbo_rho); glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 4, 0); glBindBuffer(GL_ARRAY_BUFFER, vbo_pos); }
        { const Obj *o = &OBJ[obj_kind]; glUniform3f(uLo, o->lo[0], o->lo[1], o->lo[2]); glUniform3f(uHi, o->hi[0], o->hi[1], o->hi[2]); glUniform1f(uTint, 1.f); }
        float gain = (float)OBJ[obj_kind].gain;
        if (style == 1 || style == 2) {
            glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
            if (style == 2) { glUniform1f(uMode, 1.f); glUniform1f(uAlpha, 0.16f); glUniform1f(uSize, 1.f); glBindBuffer(GL_ARRAY_BUFFER, vbo_pos);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo); glDrawElements(GL_LINES, nl, GL_UNSIGNED_INT, 0);
                glUniform1f(uMode, 0.f); glUniform1f(uAlpha, 0.35f); glUniform1f(uSize, 2.f * ppx); glDrawArrays(GL_POINTS, 0, N); }
            else { glUniform1f(uMode, 0.f); glUniform1f(uAlpha, 0.30f * gain * (float)alpha_k); glUniform1f(uSize, 3.f * ppx); glDrawArrays(GL_POINTS, 0, N); }
            glDisable(GL_BLEND);
        } else {
            /* voxel blocks: bin in the rotated frame's world grid (cell = 2W/GRID) around the focus */
            float cell = (float)(2. * W / GRID * 1.0); int G3 = GRID * GRID * GRID; memset(gsum, 0, sizeof(float) * G3); memset(gcnt, 0, sizeof(float) * G3);
            int nv = 0; float ox = (float)fx - GRID * .5f * cell, oy = (float)fy - GRID * .5f * cell, oz = -GRID * .5f * cell;
            for (int i = 0; i < N; i++) { if (!alive[i]) continue; int ix = (int)((pos[3 * i] - ox) / cell), iy = (int)((pos[3 * i + 1] - oy) / cell), iz = (int)((pos[3 * i + 2] - oz) / cell);
                if (ix < 0 || iy < 0 || iz < 0 || ix >= GRID || iy >= GRID || iz >= GRID) continue; int id = (iz * GRID + iy) * GRID + ix; gsum[id] += rho0[i]; gcnt[id] += 1.f; }
            for (int iz = 0; iz < GRID; iz++) for (int iy = 0; iy < GRID; iy++) for (int ix = 0; ix < GRID; ix++) { int id = (iz * GRID + iy) * GRID + ix; if (gcnt[id] < 1.f) continue;
                if (nv >= nvox_cap) break;   /* cannot exceed the buffer: nv <= N <= nvox_cap by construction, this is the belt-and-braces check */
                vox[4 * nv] = ox + (ix + .5f) * cell; vox[4 * nv + 1] = oy + (iy + .5f) * cell; vox[4 * nv + 2] = oz + (iz + .5f) * cell; vox[4 * nv + 3] = gsum[id] / gcnt[id]; nv++; }
            glBindBuffer(GL_ARRAY_BUFFER, vbo_vox); glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)sizeof(float) * 4 * nv, vox);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 16, 0); glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 16, (void *)12);
            glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LESS); glUniform1f(uMode, 2.f); glUniform1f(uAlpha, 1.f); glUniform1f(uSize, (float)(cell / (2. * W) * ph * 1.0 * 1.35));
            glDrawArrays(GL_POINTS, 0, nv); glDisable(GL_DEPTH_TEST);
            glBindBuffer(GL_ARRAY_BUFFER, vbo_pos); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, 0); glBindBuffer(GL_ARRAY_BUFFER, vbo_rho); glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 4, 0);
        }
        { /* black hole: opaque shadow, photon ring, tilted accretion disc, in screen space */
          float bhx = -(R[0]*(float)fx + R[3]*(float)fy), bhy = -(R[1]*(float)fx + R[4]*(float)fy);
          float nx = bhx * (float)(1. / W) / ((float)pw / ph), ny = bhy * (float)(1. / W);
          float rpx = (float)(RS * 1.5 / W * ph * 0.5);                 /* shadow radius in pixels (1.5 Rs) */
          if (nx > -1.5f && nx < 1.5f && ny > -1.5f && ny < 1.5f && rpx > 1.5f) {
              int n = 0; float rn = (float)(RS * 1.5 / W), asp = (float)pw / ph; (void)asp;
              for (int k = 0; k < 240; k++) { float a = 6.2831853f * k / 240.f; scr[4*n] = nx + rn * cosf(a) / asp; scr[4*n+1] = ny + rn * sinf(a); scr[4*n+2] = 0; scr[4*n+3] = 0.85f; n++; }
              for (int k = 0; k < 960; k++) { float a = (float)(6.2831853 * rnd()), rr = (float)(RS * (2.2 + 3.5 * pow(rnd(), 1.5)) / W); float ex = rr * cosf(a), ey = rr * sinf(a) * fabsf(cp);
                  scr[4*n] = nx + ex / asp; scr[4*n+1] = ny + ey; scr[4*n+2] = 0; scr[4*n+3] = 0.45f + 0.3f * (1.f - (rr / (float)(RS * 5.7 / W))); n++; }
              glBindBuffer(GL_ARRAY_BUFFER, vbo_vox); glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)sizeof(float) * 4 * n, scr);
              glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 16, 0); glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 16, (void *)12);
              glUniform1f(uTint, 0.f); glUniform1f(uScreen, 1.f); glUniform1f(uLens, 0.f);
              glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE); glUniform1f(uMode, 1.f); glUniform1f(uAlpha, 0.7f); glUniform1f(uSize, 2.f * ppx); glDrawArrays(GL_POINTS, 0, n); glDisable(GL_BLEND);
              { int m = 0; scr[4*m] = nx; scr[4*m+1] = ny; scr[4*m+2] = 0; scr[4*m+3] = 0; m++;
                for (int k = 0; k <= 64; k++) { float a = 6.2831853f * k / 64.f; scr[4*m] = nx + 0.97f * rn * cosf(a) / asp; scr[4*m+1] = ny + 0.97f * rn * sinf(a); scr[4*m+2] = 0; scr[4*m+3] = 0; m++; }
                glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)sizeof(float) * 4 * m, scr); glUniform1f(uMode, 5.f); glDrawArrays(GL_TRIANGLE_FAN, 0, m); }
              glUniform1f(uScreen, 0.f); glUniform1f(uLens, 1.f);
              glBindBuffer(GL_ARRAY_BUFFER, vbo_pos); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, 0); glBindBuffer(GL_ARRAY_BUFFER, vbo_rho); glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 4, 0); glBindBuffer(GL_ARRAY_BUFFER, vbo_pos);
          } }
        if (shot_frame >= 0 && frames == shot_frame) {
            unsigned char *px = malloc((size_t)pw * ph * 4); glReadPixels(0, 0, pw, ph, GL_RGBA, GL_UNSIGNED_BYTE, px);
            FILE *f = fopen(shot_path, "wb");
            if (!f) { fprintf(stderr, "shot: cannot open %s: %s\n", shot_path, strerror(errno)); free(px); return 1; }
            int shot_ok = 1;
            if (fprintf(f, "P6\n%d %d\n255\n", pw, ph) < 0) shot_ok = 0;
            for (int y = ph - 1; y >= 0 && shot_ok; y--) for (int x = 0; x < pw; x++) if (fwrite(&px[((size_t)y * pw + x) * 4], 1, 3, f) != 3) { shot_ok = 0; break; }
            int shot_err = errno; fclose(f); free(px);
            if (!shot_ok) { fprintf(stderr, "shot: write failed for %s: %s\n", shot_path, strerror(shot_err)); return 1; }
            { int al=0; double sx=0,sy=0; int nan=0; for(int i=0;i<N;i++){ if(alive[i])al++; if(pos[3*i]!=pos[3*i]) nan++; sx+=pos[3*i]; sy+=pos[3*i+1]; } fprintf(stderr,"alive=%d nan=%d meanxy=%.3f,%.3f focus=%.3f,%.3f core=%.3f,%.3f,%.3f\n",al,nan,sx/N,sy/N,fx,fy,cx,cy,cz); }
            fprintf(stderr, "shot saved %s at t=%.2f W=%.3f\n", shot_path, sim_t, W); running = 0;
        }
        SDL_GL_SwapWindow(w);
        draw_ms += (SDL_GetTicksNS() - ts2) * 1e-6; frames++; fstat++;
        if ((now - tstat) > 500000000ull) {
            double secs = (now - tstat) * 1e-9; char title[256];
            snprintf(title, sizeof title, "tde | style %d | beta %.1f | star %s | N %d | t %.2f | sim %.1f ms | draw %.1f ms | %.0f fps", style, beta_param, OBJ[obj_kind].name, N, sim_t, sim_ms / fstat, draw_ms / fstat, fstat / secs);
            SDL_SetWindowTitle(w, title); if (bench_s) fprintf(stderr, "%s\n", title);
            tstat = now; fstat = 0; sim_ms = draw_ms = 0;
        }
        if (bench_s && wall > bench_s) running = 0;
    }
    return 0;
}
