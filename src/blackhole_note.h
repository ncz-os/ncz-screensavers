/* SPDX-License-Identifier: Apache-2.0 */
/* A two-line notice over the picture, for when another scene stands in for the
 * one that was asked for. Drawn with scissored clears from the built-in bitmap
 * font: no shader, no texture, so it works with whatever failed. */
#ifndef BLACKHOLE_NOTE_H
#define BLACKHOLE_NOTE_H
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define BH_NOTE_SECONDS 20.

static struct { char line[2][96]; double since; } g_note;

static void bh_note_clear(void) { memset(&g_note, 0, sizeof g_note); }

/* scene is the option's id ("supernova-remnant"); why and instead are short. */
static void bh_note_set(const char *scene, const char *why, const char *instead) {
    char name[40];
    snprintf(name, sizeof name, "%s", scene);
    for (char *c = name; *c; c++) if (*c == '-') *c = ' ';
    name[0] = (char)toupper((unsigned char)name[0]);
    bh_note_clear();
    snprintf(g_note.line[0], sizeof g_note.line[0], "%s %s.", name, why);
    snprintf(g_note.line[1], sizeof g_note.line[1], "Showing %s instead.", instead);
}

static void bh_note_draw(int w, int h, double t) {
    if (!g_note.line[0][0]) return;
    if (g_note.since <= 0.) g_note.since = t;
    if (t - g_note.since > BH_NOTE_SECONDS) { bh_note_clear(); return; }
    const int fw = bho_font_width(BHO_FONT_CLASSIC), fh = bho_font_height(BHO_FONT_CLASSIC);
    size_t a = strlen(g_note.line[0]), b = strlen(g_note.line[1]), n = a > b ? a : b;
    int px = (w < h ? w : h) / 360;
    if (px < 1) px = 1;
    while (px > 1 && (int)n * (fw + 1) * px > w - 8 * px) px--;
    const int lh = (fh + 3) * px, bw = (int)n * (fw + 1) * px + 8 * px, bh = 2 * lh + 5 * px;
    const int x0 = (w - bw) / 2, y0 = h / 7; /* from the bottom */

    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLint box[4];
    GLfloat clear[4];
    glGetIntegerv(GL_SCISSOR_BOX, box);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    glEnable(GL_SCISSOR_TEST);
    glClearColor(0.f, 0.f, 0.f, 1.f);
    glScissor(x0, y0, bw, bh);
    glClear(GL_COLOR_BUFFER_BIT);
    glClearColor(1.f, .78f, .35f, 1.f);
    for (int l = 0; l < 2; l++) {
        const char *s = g_note.line[l];
        const int top = y0 + bh - 4 * px - l * lh;
        for (int i = 0; s[i]; i++) {
            const int g = (unsigned char)s[i] - 0x20;
            if (g <= 0 || g >= 96) continue;
            for (int row = 0; row < fh; row++)
                for (int col = 0; col < fw; col++)
                    if (bho_font_texel(BHO_FONT_CLASSIC, g, col, row)) {
                        glScissor(x0 + 4 * px + (i * (fw + 1) + col) * px, top - (row + 1) * px, px, px);
                        glClear(GL_COLOR_BUFFER_BIT);
                    }
        }
    }
    glClearColor(clear[0], clear[1], clear[2], clear[3]);
    glScissor(box[0], box[1], box[2], box[3]);
    if (!scissor) glDisable(GL_SCISSOR_TEST);
}
#endif
