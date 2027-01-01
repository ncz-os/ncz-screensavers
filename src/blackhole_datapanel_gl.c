/* SPDX-License-Identifier: Apache-2.0 */
/* blackhole_datapanel_gl.c - presents the CPU-rendered data panel: one texture,
 * one full-screen triangle, nearest filtering, no depth, no blend. The panel is
 * a w x h RGBA image (row 0 = top) that bhd_render made; the surface is an
 * integer multiple of it (bhd_logical_scale). */
#include "blackhole_datapanel.h"
#ifdef NCZ_SDL
#include "ncz_compat.h"
#endif
#ifdef NCZ_GLES3_BUILD
#include <GLES3/gl32.h>

static GLuint tex, prog, vao;
static int tw, th, state; /* state: 0 unknown, 1 ready, -1 failed */

static GLuint shader(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    if (!s) return 0;
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { glDeleteShader(s); return 0; }
    return s;
}

static int init(void)
{
    if (state) return state > 0;
    state = -1;
    static const char *vs = "#version 300 es\n"
        "out vec2 uv;\n"
        "void main(){vec2 p=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2));"
        "uv=vec2(p.x,1.0-p.y);gl_Position=vec4(2.0*p-1.0,0.0,1.0);}\n";
    static const char *fs = "#version 300 es\n"
        "precision mediump float;\n"
        "in vec2 uv;uniform sampler2D img;out vec4 o;\n"
        "void main(){o=texture(img,uv);}\n";
    GLuint v = shader(GL_VERTEX_SHADER, vs), f = shader(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) return 0;
    prog = glCreateProgram();
    glAttachShader(prog, v);
    glAttachShader(prog, f);
    glLinkProgram(prog);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) return 0;
    glGenVertexArrays(1, &vao);
    glGenTextures(1, &tex);
    state = 1;
    return 1;
}

static void present(const unsigned char *rgba, int w, int h, int x, int y, int vp_w, int vp_h, int upload, int blend)
{
    if (!init() || !rgba || w < 1 || h < 1) return;
    glViewport(x, y, vp_w, vp_h);
    if (blend) { /* premultiplied alpha */
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    } else glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    if (upload || w != tw || h != th) {
        GLint unpack_buf = 0;
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack_buf);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        if (w != tw || h != th) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            tw = w; th = h;
        } else {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        }
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)unpack_buf);
    }
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "img"), 0);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glDisable(GL_BLEND);
}

void bhdg_present(const unsigned char *rgba, int w, int h, int vp_w, int vp_h, int upload)
{
    present(rgba, w, h, 0, 0, vp_w, vp_h, upload, 0);
}

void bhdg_present_at(const unsigned char *rgba, int w, int h, int x, int y, int out_h, int upload, int blend)
{
    present(rgba, w, h, x, out_h - y - h, w, h, upload, blend);
}

void bhdg_release(void)
{
    if (state > 0) {
        glDeleteTextures(1, &tex);
        glDeleteProgram(prog);
        glDeleteVertexArrays(1, &vao);
    }
    tex = prog = vao = 0;
    tw = th = state = 0;
}
#else
void bhdg_present(const unsigned char *rgba, int w, int h, int vp_w, int vp_h, int upload)
{ (void)rgba; (void)w; (void)h; (void)vp_w; (void)vp_h; (void)upload; }
void bhdg_present_at(const unsigned char *rgba, int w, int h, int x, int y, int out_h, int upload, int blend)
{ (void)rgba; (void)w; (void)h; (void)x; (void)y; (void)out_h; (void)upload; (void)blend; }
void bhdg_release(void) {}
#endif
