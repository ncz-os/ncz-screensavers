/* SPDX-License-Identifier: Apache-2.0 */
/* bh_capture.c - the pure half of the capture layer: the location->name map
 * and the table sink. No GL: unit-tested with a stub GL in
 * tests/test_bh_capture.c (the GL half is src/bh_capture_gl.c). */
#include "bh_capture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- the location->name map -------------------------------------------------- */

BhcEntry bh_cap_map[BHC_MAP_MAX];

void bh_cap_map_init(void) {
    for (int i = 0; i < BHC_MAP_MAX; i++) bh_cap_map[i].used = 0;
}

int bh_cap_map_set(BhcGLuint program, BhcGLint loc, const char *name) {
    if (loc < 0 || !name || !name[0]) return 0;
    if (strlen(name) >= sizeof bh_cap_map[0].name) return 0;
    for (int i = 0; i < BHC_MAP_MAX; i++) {
        BhcEntry *e = &bh_cap_map[i];
        if (e->used && e->program == program && e->loc == loc) {
            /* Same slot, maybe a re-queried name: refresh it. */
            snprintf(e->name, sizeof e->name, "%s", name);
            return 1;
        }
        if (!e->used) {
            e->used = 1;
            e->program = program;
            e->loc = loc;
            snprintf(e->name, sizeof e->name, "%s", name);
            return 1;
        }
    }
    return 0; /* map full: the uniform simply goes uncaptured */
}

const char *bh_cap_map_name(BhcGLuint program, BhcGLint loc) {
    if (loc < 0) return NULL;
    for (int i = 0; i < BHC_MAP_MAX; i++) {
        const BhcEntry *e = &bh_cap_map[i];
        if (e->used && e->program == program && e->loc == loc) return e->name;
    }
    return NULL;
}

void bh_cap_map_reset(void) {
    for (int i = 0; i < BHC_MAP_MAX; i++) bh_cap_map[i].used = 0;
}

void bh_cap_map_drop_program(BhcGLuint program) {
    for (int i = 0; i < BHC_MAP_MAX; i++)
        if (bh_cap_map[i].used && bh_cap_map[i].program == program) bh_cap_map[i].used = 0;
}

/* ---- the sink ---------------------------------------------------------------- */

void bhc_sink_init(BhcSink *s) {
    memset(s, 0, sizeof *s);
    bhsp_table_init(&s->table);
}

void bhc_sink_free(BhcSink *s) { bhsp_table_free(&s->table); }

int bhc_sink_enabled(const BhcSink *s) { return s && s->on; }

void bhc_sink_enable(BhcSink *s, int on) { if (s) s->on = on; }

void bhc_sink_disable(BhcSink *s) { if (s) s->on = 0; }

int bhc_sink_store(BhcSink *s, const char *name, BhspKind kind, const float v[4], int n) {
    if (!s || !s->on || !name || !name[0] || !v || n < 1 || n > 4) return 0;
    /* Array names (anything with a '[') are never baked and never captured:
     * the rewrite leaves array declarations alone, and the engine uploads
     * array elements through the base location only. */
    if (strchr(name, '[')) return 0;
    return bhsp_table_set(&s->table, name, kind, v, n);
}

int bhc_dump_reference(const BhspTable *t, FILE *fp) {
    if (!t || !fp) return -1;
    for (size_t i = 0; i < t->n; i++) {
        const BhspValue *v = &t->v[i];
        /* The GL enum of the upload the reference dumps recorded: float and
         * float vectors, int scalars/vectors. Sampler-binding int uploads
         * are captured as int (the rewrite never bakes sampler declarations,
         * so this is harmless). */
        unsigned type;
        if (v->kind == BHSP_I32) type = 0x1404u;               /* int */
        else if (v->n == 1) type = 0x1406u;                   /* float */
        else if (v->n == 2) type = 0x8b50u;                   /* vec2 */
        else if (v->n == 3) type = 0x8b51u;                   /* vec3 */
        else type = 0x8b52u;                                  /* vec4 */
        if (fprintf(fp, "%s 0x%x %d", v->name, type, v->n) < 0) return -1;
        for (int c = 0; c < v->n; c++) {
            if (v->kind == BHSP_I32) {
                if (fprintf(fp, " %d", v->i[c]) < 0) return -1;
            } else {
                char lit[32];
                if (!bhsp_fmt_float(v->f[c], lit)) return -1;
                if (fprintf(fp, " %s", lit) < 0) return -1;
            }
        }
        if (fputc('\n', fp) == EOF) return -1;
    }
    return (int)t->n;
}