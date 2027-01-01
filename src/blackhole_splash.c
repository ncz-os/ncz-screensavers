/* SPDX-License-Identifier: Apache-2.0 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <stdlib.h>
#include "ncz_gl.h"
#include "blackhole_overlay.h"
#include "blackhole_splash.h"

#define MAXI 48

typedef struct { char t[100]; int mul, gap, prio; } item;

static const char *const FEATURES[] = {
    "KERR SPIN AND GRAVITATIONAL LENSING",
    "ACCRETION DISKS WITH DOPPLER BEAMING AND JETS",
    "TIDAL DISRUPTION OF STARS AND PLANETS",
    "BINARY MERGERS WITH GRAVITATIONAL WAVES",
    "DEBRIS AND INFALL, NAMED OBJECTS, SEASONAL COLOR",
};
static const char *const FACTS[] = {
    "SAGITTARIUS A* WEIGHS ABOUT 4.3 MILLION SUNS. ITS HORIZON IS 25 MILLION KM WIDE.",
    "LIGO HEARD GW150914, TWO BLACK HOLES MERGING, ON 2015-09-14.",
    "THE EVENT HORIZON TELESCOPE PUBLISHED THE FIRST IMAGE OF M87* IN 2019.",
    "TON 618 IS ESTIMATED AT ABOUT 66 BILLION SOLAR MASSES.",
    "LIGHT BENDS SO FAR AROUND A BLACK HOLE THAT YOU CAN SEE THE BACK OF ITS DISK.",
};
static const char *const PROJECTS[] = {
    "NCZ-OS: LINUX FOR ARM AND X86 WITH THE SINGULARITY DESKTOP",
    "ZODER: AGENTIC CODING HARNESS",
    "MNEMOS: AGENT MEMORY SERVER",
    "HIVE: AGENTIC COORDINATION BUS",
};

static void rect(int x, int y, int w, int h, int fh, float r, float g, float b)
{
    glScissor(x, fh - y - h, w, h);
    glClearColor(r, g, b, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);
}

static int adv(int s) { return (bho_font_width(BHO_FONT_HUD) + 2) * s; }

static void put(int x, int y, int s, const char *t, int w, int h)
{
    bho_layout l;
    memset(&l, 0, sizeof l);
    l.font = BHO_FONT_HUD;
    l.n = 1;
    bho_block *b = &l.b[0];
    b->q = BHO_Q_PROMO;
    b->px = bho_font_height(BHO_FONT_HUD) * s;
    b->line_count = 1;
    snprintf(b->lines[0], sizeof b->lines[0], "%s", t);
    b->max_chars = (int)strlen(b->lines[0]);
    b->x = (float)x;
    b->y = (float)y;
    bho_draw(&l, w, h);
}

static int add(item *it, int *n, const char *t, int mul, int gap, int prio)
{
    if (*n >= MAXI) return 0;
    item *d = &it[(*n)++];
    snprintf(d->t, sizeof d->t, "%s", t);
    d->mul = mul;
    d->gap = gap;
    d->prio = prio;
    return 1;
}

void bhs_draw(const bhs_info *in, double el, int w, int h)
{
    item it[MAXI];
    int n = 0;
    char b[100];
    int sec = (int)el;
    /* The Mac App Store edition (sandboxed) is an app, not a system screen saver. */
    int store = getenv("APP_SANDBOX_CONTAINER_ID") != NULL;
    /* One title on every platform and edition, by product decision. */
    add(it, &n, "NCZ BLACK HOLE SCENE COMPILER", 2, 0, 0);
    if (in->phase == 1) {
        add(it, &n, "OPTIMIZING THE RAY TRACER FOR THIS SCENE", 1, 1, 0);
        add(it, &n, "THE ENGINE WATCHES A FEW FRAMES, THEN BUILDS A SHADER WITH THIS SCENE'S FIXED", 1, 1, 0);
        add(it, &n, "VALUES BUILT IN. THE SCENE STARTS AS SOON AS IT IS READY.", 1, 0, 0);
        add(it, &n, "THIS SCREEN SHOWS ONLY THE FIRST TIME A SCENE RUNS ON THIS GPU.", 1, 1, 0);
        add(it, &n, "LATER RUNS OF THIS SCENE START DIRECTLY.", 1, 0, 0);
    } else {
        add(it, &n, "FIRST RUN: BUILDING THE RAY TRACER FOR YOUR GPU", 1, 1, 0);
        add(it, &n, "THIS HAPPENS ONCE. YOUR GRAPHICS DRIVER SAVES THE RESULT, SO LATER STARTS TAKE", 1, 1, 0);
        add(it, &n, store ? "ABOUT TWO SECONDS. YOU CAN LEAVE THIS RUNNING."
                          : "ABOUT TWO SECONDS. YOU CAN LEAVE THIS RUNNING OR PRESS ESC.", 1, 0, 0);
    }
    int bar_at = n;
    add(it, &n, "", 1, 2, 0);
    if (in->est_seconds > 0) {
        double f = el / in->est_seconds;
        if (f >= 1.0)
            snprintf(b, sizeof b, "ELAPSED %d:%02d   TYPICAL %d:%02d   STILL WORKING", sec / 60, sec % 60,
                     (int)in->est_seconds / 60, (int)in->est_seconds % 60);
        else
            snprintf(b, sizeof b, "ELAPSED %d:%02d   TYPICAL %d:%02d   %d%%", sec / 60, sec % 60,
                     (int)in->est_seconds / 60, (int)in->est_seconds % 60, (int)(f * 100));
    } else {
        snprintf(b, sizeof b, "ELAPSED %d:%02d", sec / 60, sec % 60);
    }
    add(it, &n, b, 1, 1, 0);
    snprintf(b, sizeof b, "GPU      %s", in->renderer);
    add(it, &n, b, 1, 2, 0);
    snprintf(b, sizeof b, "DRIVER   %s", in->version);
    add(it, &n, b, 1, 0, 0);
    snprintf(b, sizeof b, "FRAME    %d X %d = %.2f MILLION RAYS", w, h, (double)w * h / 1e6);
    add(it, &n, b, 1, 0, 0);
    if (in->shader_lines > 0)
        snprintf(b, sizeof b, "SHADER   %d LINES   CPU THREADS %d   STATE %s", in->shader_lines, in->cpu_threads, in->state);
    else
        snprintf(b, sizeof b, "CPU THREADS %d   STATE %s", in->cpu_threads, in->state);
    add(it, &n, b, 1, 0, 0);
    add(it, &n, "WHAT YOU WILL SEE", 1, 2, 1);
    for (size_t i = 0; i < sizeof FEATURES / sizeof *FEATURES; i++) add(it, &n, FEATURES[i], 1, 0, 1);
    add(it, &n, FACTS[((int)(el / 8)) % (int)(sizeof FACTS / sizeof *FACTS)], 1, 1, 1);
    add(it, &n, "MORE FROM NCZ-OS", 1, 2, 2);
    for (size_t i = 0; i < sizeof PROJECTS / sizeof *PROJECTS; i++) add(it, &n, PROJECTS[i], 1, 0, 2);

    int shortside = w < h ? w : h;
    int gh = bho_font_height(BHO_FONT_HUD);
    int s0 = (int)(shortside * 18.f / 1080.f / gh + .5f);
    if (s0 < 1) s0 = 1;
    int margin = (int)(shortside * BHO_MARGIN_FRAC);
    int minprio = 3, s = s0, colw = 0, tot = 0;
    for (;;) {
        for (s = s0; s >= 1; s--) {
            colw = tot = 0;
            for (int i = 0; i < n; i++) {
                if (it[i].prio >= minprio) continue;
                int len = (int)strlen(it[i].t), sc = s * it[i].mul;
                int lw = len ? (len - 1) * adv(sc) + bho_font_width(BHO_FONT_HUD) * sc : 0;
                if (lw > colw) colw = lw;
                tot += (gh + BHO_LINE_GAP + 2) * sc + it[i].gap * (gh + BHO_LINE_GAP + 2) * s / 2;
            }
            if (colw + 2 * margin <= w && tot + 3 * margin + 2 * (gh + BHO_LINE_GAP) * s <= h) break;
        }
        if (s >= 1 || minprio == 0) break;
        minprio--;
    }
    if (s < 1) s = 1;

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, w, h);
    glDisable(GL_BLEND);
    glEnable(GL_SCISSOR_TEST);
    rect(0, 0, w, h, h, .0f, .0f, .0f);

    int x0 = (w - colw) / 2, y = (h - 2 * margin - tot) / 2 + margin / 2;
    if (y < margin) y = margin;
    for (int i = 0; i < n; i++) {
        if (it[i].prio >= minprio) continue;
        int sc = s * it[i].mul;
        y += it[i].gap * (gh + BHO_LINE_GAP + 2) * s / 2;
        if (i == bar_at) {
            int bh = gh * s / 2 + 2, bw = colw;
            rect(x0, y, bw, bh, h, .16f, .10f, .03f);
            if (in->est_seconds > 0 && el < in->est_seconds) {
                double f = el / in->est_seconds;
                rect(x0, y, (int)(bw * f), bh, h, .95f, .62f, .15f);
            } else {
                int seg = bw / 5, pos = (int)((bw - seg) * (0.5 + 0.5 * sin(el * 2.0)));
                rect(x0 + pos, y, seg, bh, h, .95f, .62f, .15f);
            }
            y += (gh + BHO_LINE_GAP + 2) * s;
            continue;
        }
        if (it[i].t[0]) put(x0, y, sc, it[i].t, w, h);
        y += (gh + BHO_LINE_GAP + 2) * sc;
    }
    glDisable(GL_SCISSOR_TEST);
    bho_layout pl;
    if (bho_promo_build(&pl, w, h) == 0) bho_draw(&pl, w, h);
}
