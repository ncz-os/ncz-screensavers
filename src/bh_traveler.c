/* SPDX-License-Identifier: Apache-2.0 */
/* The pass of "The Traveler" (bh_traveler.h) over the engine's picture, in
 * plain OpenGL ES 3: framing, grade and dissolve, a field of stars passing,
 * and the "sextant", an open ribbon of sail on struts with its light at the
 * focus, drawn as facets and thin lines. */
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bh_traveler.h"

enum { N = 20, STARS = 700, MAX_VERTS = 6000 };
typedef struct { float x, y, u, v, r, g, b, a; } Vert; /* position in pixels, y down */

static struct {
    GLuint composite, shape, scene, ramp, old, vbo, vao, fbo;
    int w, h, old_w, old_h;
    unsigned old_serial;
    int ramp_old, ramp_new, failed;
    Vert verts[MAX_VERTS];
    int count;
} G;

static const char *const VS_FULL =
    "#version 300 es\n"
    "out vec2 v_uv;\n" /* screen fractions, y down */
    "void main(){vec2 p=vec2(gl_VertexID==1?3.:-1.,gl_VertexID==2?3.:-1.);\n"
    " v_uv=vec2(p.x*.5+.5,.5-p.y*.5);gl_Position=vec4(p,0.,1.);}\n";

static const char *const FS_COMPOSITE =
    "#version 300 es\n"
    "precision highp float;\n"
    "uniform sampler2D u_scene,u_old,u_ramp;\n"
    "uniform vec4 u_frame;\n"  /* zoom, shift x, shift y, dissolve */
    "uniform vec4 u_grade;\n"  /* amount now, amount of the old scene, old zoom, unused */
    "uniform vec4 u_text;\n"   /* aside, portrait, fade, unused */
    "in vec2 v_uv;out vec4 o;\n"
    "vec3 grade(vec3 c,float row,float amount){\n"
    " float l=dot(c,vec3(.299,.587,.114));\n"
    " return mix(c,texture(u_ramp,vec2((l*255.+.5)/256.,row)).rgb,amount);}\n"
    "vec3 pick(sampler2D s,float zoom){\n"
    " vec2 p=(v_uv-u_frame.yz-.5)/zoom+.5;\n"
    " vec2 e=smoothstep(vec2(0.),vec2(.04),p)*smoothstep(vec2(0.),vec2(.04),1.-p);\n"
    " return texture(s,vec2(p.x,1.-p.y)).rgb*e.x*e.y;}\n"
    "void main(){\n"
    " vec3 c=grade(pick(u_scene,u_frame.x),.75,u_grade.x);\n"
    " if(u_frame.w<1.){\n" /* the old scene, one frozen frame easing toward the eye */
    "  vec3 b=grade(pick(u_old,u_grade.z*(1.+.3*u_frame.w)),.25,u_grade.y);\n"
    "  c=mix(b,c,u_frame.w);}\n"
    " float dark=u_text.y>.5?smoothstep(.34,.50,v_uv.y)*.86:(1.-smoothstep(.25,.64,v_uv.x))*.92;\n"
    " o=vec4(c*(1.-dark*u_text.x),1.);}\n";

/* Lines, facets, stars and glows. v_uv.x is the distance across (-1..1), v_uv.y
 * along the round end; color is premultiplied. */
static const char *const VS_SHAPE =
    "#version 300 es\n"
    "uniform vec2 u_size;uniform sampler2D u_scene;uniform vec4 u_tint;\n" /* craft middle (fractions), amount */
    "layout(location=0) in vec2 a_pos;layout(location=1) in vec2 a_uv;layout(location=2) in vec4 a_col;\n"
    "out vec2 v_uv;out vec4 v_col;\n"
    "void main(){\n"
    " v_uv=a_uv;v_col=a_col;\n"
    " if(u_tint.z>0.){\n" /* the craft takes on the color of the gas around it */
    "  vec2 c=vec2(u_tint.x,1.-u_tint.y);vec3 g=vec3(0.);\n"
    "  for(int i=0;i<16;i++){float a=float(i)*2.4;g+=textureLod(u_scene,c+vec2(cos(a),sin(a))*(.01+.004*float(i)),0.).rgb;}\n"
    "  float top=max(max(g.r,g.g),max(g.b,.3));\n"
    "  v_col.rgb*=mix(vec3(1.),vec3(.45)*vec3(.91,.94,1.)+.55*g/top,u_tint.z*clamp(top,0.,1.));}\n"
    " gl_Position=vec4(a_pos.x/u_size.x*2.-1.,1.-a_pos.y/u_size.y*2.,0.,1.);}\n";

static const char *const FS_SHAPE =
    "#version 300 es\n"
    "precision highp float;\n"
    "uniform sampler2D u_scene;uniform vec2 u_size;uniform float u_behind;\n"
    "in vec2 v_uv;in vec4 v_col;out vec4 o;\n"
    "void main(){\n"
    " float k=1.-smoothstep(.35,1.,length(v_uv));\n"
    " if(u_behind>0.){\n"
    "  float l=dot(texture(u_scene,gl_FragCoord.xy/u_size).rgb,vec3(.299,.587,.114));\n"
    "  k*=1.-u_behind*clamp((l-.12)*2.2,0.,1.);}\n"
    " o=v_col*k;}\n";

static GLuint shader(GLenum kind, const char *source) {
    GLuint s = glCreateShader(kind);
    GLint ok = 0;
    glShaderSource(s, 1, &source, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = "";
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "bh_film: %s\n", log);
    }
    return s;
}

static GLuint program(const char *vs, const char *fs) {
    GLuint p = glCreateProgram(), v = shader(GL_VERTEX_SHADER, vs), f = shader(GL_FRAGMENT_SHADER, fs);
    GLint ok = 0;
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { glDeleteProgram(p); return 0; }
    return p;
}

static GLuint texture(int unit, GLint filter) {
    GLuint t;
    glGenTextures(1, &t);
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

int bh_film_prepare(void) {
    if (G.failed) return 0;
    if (!G.composite) G.composite = program(VS_FULL, FS_COMPOSITE);
    if (!G.shape) G.shape = program(VS_SHAPE, FS_SHAPE);
    if (!G.composite || !G.shape) G.failed = 1;
    return !G.failed;
}

static int prepare(void) {
    if (!bh_film_prepare()) return 0;
    if (G.vbo) return 1;
    glGenBuffers(1, &G.vbo);
    glGenVertexArrays(1, &G.vao);
    G.scene = texture(0, GL_LINEAR);
    G.old = texture(1, GL_LINEAR);
    glGenFramebuffers(1, &G.fbo);
    G.ramp = texture(2, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    G.ramp_old = G.ramp_new = -1;
    return 1;
}

/* Row 0 the old scene's grade, row 1 the new one's. */
static void ramp(int row, int grade, int *held) {
    if (*held == grade) return;
    *held = grade;
    unsigned char rgba[256 * 4];
    const BhtGrade *g = bht_grade(grade);
    for (int v = 0; v < 256; ++v) {
        int i = v * 4 / 255;
        if (i > 3) i = 3;
        float u = v * 4.f / 255.f - i;
        for (int c = 0; c < 3; ++c) rgba[4 * v + c] = (unsigned char)(g->stop[i][c] + (g->stop[i + 1][c] - g->stop[i][c]) * u + .5f);
        rgba[4 * v + 3] = 255;
    }
    glActiveTexture(GL_TEXTURE2);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, row, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
}

static void vert(float x, float y, float u, float v, const float *c) {
    if (G.count < MAX_VERTS) G.verts[G.count++] = (Vert){x, y, u, v, c[0], c[1], c[2], c[3]};
}

static void quad(const float p[4][2], const float uv[4][2], const float *c) {
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; ++i) vert(p[order[i]][0], p[order[i]][1], uv[order[i]][0], uv[order[i]][1], c);
}

/* A line with soft edges and ends. */
static void line(const float *a, const float *b, float width, const float *c) {
    float dx = b[0] - a[0], dy = b[1] - a[1], l = sqrtf(dx * dx + dy * dy);
    if (l < 1e-3f) return;
    float h = width * .5f + .75f, tx = dx / l * h * .5f, ty = dy / l * h * .5f, nx = -dy / l * h, ny = dx / l * h;
    const float p[4][2] = {{a[0] - tx + nx, a[1] - ty + ny}, {b[0] + tx + nx, b[1] + ty + ny},
                           {b[0] + tx - nx, b[1] + ty - ny}, {a[0] - tx - nx, a[1] - ty - ny}};
    static const float uv[4][2] = {{0, 1}, {0, 1}, {0, -1}, {0, -1}};
    quad(p, uv, c);
}

/* A round soft spot of radius r. */
static void spot(float x, float y, float r, const float *c) {
    const float p[4][2] = {{x - r, y - r}, {x + r, y - r}, {x + r, y + r}, {x - r, y + r}};
    static const float uv[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    quad(p, uv, c);
}

static void flush(float behind, const float *tint) {
    if (!G.count) return;
    glUniform1f(glGetUniformLocation(G.shape, "u_behind"), behind);
    glUniform4fv(glGetUniformLocation(G.shape, "u_tint"), 1, tint);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(G.count * sizeof(Vert)), G.verts, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, G.count);
    G.count = 0;
}

static float draw01(unsigned *state) {
    *state = *state * 1664525u + 1013904223u;
    return (float)(*state >> 8) / 16777216.f;
}

/* Stars passing: gold over the star at first, white later, few behind words. */
static void stars(double t, int w, int h) {
    unsigned s = 7u;
    float warm = 1.f - (float)bht_ease((t - 14.) / 30.), share = 1.f - .9f * (float)bht_ease((t - 62.) / 20.);
    float unit = (w < h ? w : h) / 720.f, focal = 420.f * (w > h ? w : h) / 1280.f;
    for (int i = 0; i < STARS; ++i) {
        float x = draw01(&s) * 2.f - 1.f, y = draw01(&s) * 2.f - 1.f, z0 = draw01(&s), m = draw01(&s);
        float keep = draw01(&s);
        m *= m * m * m;
        if (keep > share) continue;
        float z = .08f + (float)fmod(z0 - t * .006 + 8., 1.0);
        float px = w * .5f + x * focal / z, py = h * .5f + y * focal / z;
        if (px < 0 || px >= w || py < 0 || py >= h) continue;
        float k = fminf(1.f, (1.08f - z) * 2.5f) * (.3f + .7f * m) * bht_fade(t);
        float r = fminf(3.2f, (.3f + .9f * m) / powf(z, .7f)) * unit;
        const float c[4] = {(215 + 40 * warm) / 255.f * k, (228 - 32 * warm) / 255.f * k, (255 - 159 * warm) / 255.f * k, 0};
        spot(px, py, fmaxf(1.f, r * 1.8f), c);
    }
}

typedef struct { float x, y, z; } P3;
typedef struct { float s[2], z; } P2;

static P3 rail(int i, int side) {
    float a = -1.25f + 2.5f * i / N, s = (float)side;
    return (P3){.3f * cosf(a) * (1.f - .12f * fabsf(s)) - .22f - .05f * fabsf(s), .44f * sinf(a), .13f * s};
}

typedef struct { float x, y, length, cy, sy, cp, sp, cr, sr; } Pose;

static P2 project(const Pose *o, P3 p) {
    float py = p.y * o->cr - p.z * o->sr, pz = p.y * o->sr + p.z * o->cr, px = p.x;
    float x2 = px * o->cy + pz * o->sy;
    pz = -px * o->sy + pz * o->cy;
    px = x2 * o->cp - py * o->sp;
    py = x2 * o->sp + py * o->cp;
    float f = 2.f / (2.f + pz) * o->length;
    return (P2){{o->x + px * f, o->y - py * f}, pz};
}

/* Every strut and edge: halo pass (dark surround) or light pass. */
static void frame_lines(const Pose *o, float width, float alpha, int halo, const float *color) {
    static const P3 focus = {.36f, 0, 0}, tail = {-.52f, 0, 0};
    P3 seg[120][2];
    float k[120], wk[120];
    int n = 0;
#define SEG(a, b, shade, wide) (seg[n][0] = (a), seg[n][1] = (b), k[n] = (shade), wk[n] = (wide), ++n)
    for (int i = 0; i <= N; i += 2)
        for (int s = -1; s < 1; ++s) SEG(rail(i, s), rail(i, s + 1), .7f, .6f); /* ribs */
    for (int s = -1; s <= 1; s += 2) {
        SEG(focus, rail(0, s), .85f, .7f);
        SEG(focus, rail(N, s), .85f, .7f);
    }
    SEG(tail, rail(N / 2, 0), .85f, .7f);
    SEG(rail(N / 2, 0), focus, .85f, .7f);
    for (int s = -1; s <= 1; s += 2)
        for (int i = 0; i < N; ++i) SEG(rail(i, s), rail(i + 1, s), 1.15f, 1.3f); /* edges */
#undef SEG
    for (int i = 0; i < n; ++i) {
        P2 a = project(o, seg[i][0]), b = project(o, seg[i][1]);
        float near = 1.f - .7f * (a.z + b.z) * .5f, w = fmaxf(1.f, width * wk[i] * near);
        if (halo) {
            const float c[4] = {0, 0, 0, .22f * alpha};
            line(a.s, b.s, w * 3.f + o->length * .025f, c);
        } else {
            /* A wide faint line under a crisp one: the glow. */
            float g = k[i] * near * alpha;
            const float soft[4] = {color[0] * g * .16f, color[1] * g * .16f, color[2] * g * .16f, 0};
            const float c[4] = {fminf(1.f, color[0] * g), fminf(1.f, color[1] * g), fminf(1.f, color[2] * g), 0};
            line(a.s, b.s, w * 5.f, soft);
            line(a.s, b.s, w, c);
        }
    }
}

static void craft(const BhtShip *s, int w, int h) {
    float unit = w < h ? w : h, length = s->length * unit;
    if (s->alpha <= 0.f || length < 4.f) return;
    Pose o = {s->x * w, s->y * h, length, cosf(s->yaw), sinf(s->yaw), cosf(s->pitch), sinf(s->pitch),
              cosf(s->roll), sinf(s->roll)};
    static const float gold[3] = {1.f, .81f, .47f};
    const float plain[4] = {s->x, s->y, 0, 0}, tinted[4] = {s->x, s->y, .8f, 0};
    float px = unit / 720.f, width = fmaxf(2.f * px, fminf(5.f * px, length / 110.f));
    /* A dark surround keeps it readable over bright gas on a small screen. */
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    frame_lines(&o, width, s->alpha, 1, gold);
    flush(s->behind, plain);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_COLOR); /* screen */
    for (int side = -1; side < 1; ++side)
        for (int i = 0; i < N; ++i) {
            P2 a = project(&o, rail(i, side)), b = project(&o, rail(i + 1, side));
            P2 c = project(&o, rail(i + 1, side + 1)), d = project(&o, rail(i, side + 1));
            float area = .5f * fabsf((c.s[0] - a.s[0]) * (d.s[1] - b.s[1]) - (d.s[0] - b.s[0]) * (c.s[1] - a.s[1]));
            float shade = (.12f + .26f * fminf(1.f, area / (length * length * .004f))) * s->alpha;
            const float col[4] = {gold[0] * shade, gold[1] * shade, gold[2] * shade, 0};
            const float p[4][2] = {{a.s[0], a.s[1]}, {b.s[0], b.s[1]}, {c.s[0], c.s[1]}, {d.s[0], d.s[1]}};
            static const float uv[4][2] = {{0}};
            quad(p, uv, col);
        }
    frame_lines(&o, width, s->alpha, 0, gold);
    P2 lamp = project(&o, (P3){.36f, 0, 0});
    float r = fmaxf(3.f * px, length / 45.f);
    const float wide[4] = {.45f * s->alpha, .38f * s->alpha, .24f * s->alpha, 0};
    const float core[4] = {s->alpha, .98f * s->alpha, .93f * s->alpha, 0};
    spot(lamp.s[0], lamp.s[1], r * 6.f, wide);
    spot(lamp.s[0], lamp.s[1], r * 1.6f, core);
    flush(s->behind, tinted);
}

unsigned char *bh_film_grab(int w, int h) {
    unsigned char *p = w > 0 && h > 0 ? malloc((size_t)w * h * 4) : NULL;
    if (!p) return NULL;
    while (glGetError() != GL_NO_ERROR) {}
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, p);
    if (glGetError() != GL_NO_ERROR) { free(p); return NULL; }
    return p;
}

void bh_film_draw(double t, int w, int h, const BhtSnapshot *old) {
    GLint program_was, unit_was, vao_was, buffer_was, view[4], tex_was[3];
    GLboolean blend = glIsEnabled(GL_BLEND), scissor = glIsEnabled(GL_SCISSOR_TEST), depth = glIsEnabled(GL_DEPTH_TEST);
    GLint src_rgb, dst_rgb, src_a, dst_a;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program_was);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &unit_was);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao_was);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer_was);
    glGetIntegerv(GL_VIEWPORT, view);
    glGetIntegerv(GL_BLEND_SRC_RGB, &src_rgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &dst_rgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &src_a);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &dst_a);
    for (int i = 0; i < 3; ++i) {
        glActiveTexture(GL_TEXTURE0 + i);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex_was[i]);
    }
    if (!prepare()) goto restore;

    int cue = bht_cue_at(t), portrait = h > w;
    float mix = (float)bht_dissolve(t), sx, sy;
    int have_old = old && old->rgba && old->width > 0 && old->height > 0;
    bht_shift(t, portrait, &sx, &sy);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, G.scene);
    if (G.w != w || G.h != h) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        G.w = w;
        G.h = h;
    }
    GLint read_was, draw_was;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_was);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_was);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, G.fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, G.scene, 0);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)draw_was);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read_was);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw_was);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, G.old);
    if (have_old && (old->serial != G.old_serial || old->width != G.old_w || old->height != G.old_h)) {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, old->width, old->height, 0, GL_RGBA, GL_UNSIGNED_BYTE, old->rgba);
        G.old_serial = old->serial;
        G.old_w = old->width;
        G.old_h = old->height;
    }
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, G.ramp);
    ramp(1, bht_cue(cue)->grade, &G.ramp_new);
    ramp(0, bht_cue(cue - 1)->grade, &G.ramp_old);

    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBindVertexArray(G.vao);
    glUseProgram(G.composite);
#define U(p, name) glGetUniformLocation(p, name)
    glUniform1i(U(G.composite, "u_scene"), 0);
    glUniform1i(U(G.composite, "u_old"), 1);
    glUniform1i(U(G.composite, "u_ramp"), 2);
    glUniform4f(U(G.composite, "u_frame"), bht_zoom(cue, t), sx, sy, have_old ? mix : 1.f);
    glUniform4f(U(G.composite, "u_grade"), bht_grade(bht_cue(cue)->grade)->amount,
                bht_grade(bht_cue(cue - 1)->grade)->amount, cue ? bht_zoom(cue - 1, bht_cue_start(cue)) : 1.f, 0.f);
    glUniform4f(U(G.composite, "u_text"), bht_aside(t), (float)portrait, bht_fade(t), 0.f);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glUseProgram(G.shape);
    glUniform1i(U(G.shape, "u_scene"), 0);
    glUniform2f(U(G.shape, "u_size"), (float)w, (float)h);
#undef U
    glBindBuffer(GL_ARRAY_BUFFER, G.vbo);
    for (int i = 0; i < 3; ++i) glEnableVertexAttribArray((GLuint)i);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vert), (const void *)0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vert), (const void *)(2 * sizeof(float)));
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vert), (const void *)(4 * sizeof(float)));
    glEnable(GL_BLEND);
    static const float none[4] = {0};
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_COLOR);
    stars(t, w, h);
    flush(0.f, none);
    BhtShip ship;
    if (bht_ship(t, portrait, &ship)) {
        ship.alpha *= bht_fade(t);
        craft(&ship, w, h);
    }
    /* Both ends fade through black. */
    float fade = bht_fade(t);
    if (fade < 1.f) {
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        const float black[4] = {0, 0, 0, 1.f - fade};
        const float p[4][2] = {{0, 0}, {(float)w, 0}, {(float)w, (float)h}, {0, (float)h}};
        static const float uv[4][2] = {{0}};
        quad(p, uv, black);
        flush(0.f, none);
    }

restore:
    for (int i = 0; i < 3; ++i) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, (GLuint)tex_was[i]);
    }
    glActiveTexture((GLenum)unit_was);
    glBindVertexArray((GLuint)vao_was);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)buffer_was);
    glUseProgram((GLuint)program_was);
    glViewport(view[0], view[1], view[2], view[3]);
    glBlendFuncSeparate((GLenum)src_rgb, (GLenum)dst_rgb, (GLenum)src_a, (GLenum)dst_a);
    if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    if (depth) glEnable(GL_DEPTH_TEST);
}

void bh_film_free(void) {
    if (G.composite) glDeleteProgram(G.composite);
    if (G.shape) glDeleteProgram(G.shape);
    GLuint t[3] = {G.scene, G.old, G.ramp};
    if (G.scene) glDeleteTextures(3, t);
    if (G.vbo) glDeleteBuffers(1, &G.vbo);
    if (G.vao) glDeleteVertexArrays(1, &G.vao);
    if (G.fbo) glDeleteFramebuffers(1, &G.fbo);
    memset(&G, 0, sizeof G);
}
