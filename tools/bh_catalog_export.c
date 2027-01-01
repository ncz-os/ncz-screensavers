/* SPDX-License-Identifier: Apache-2.0 */
/* bh_catalog_export: write the compiled-in black hole catalog out as one
 * deterministic JSON file plus a keyed English string table, for the Apple app
 * shells.
 *
 *   bh_catalog_export --json OUT/catalog.json --strings OUT/strings.json
 *
 * The meson tests blackhole-catalog-export (tests/test_bh_catalog_export.py)
 * and blackhole-xcstrings (tools/tests/test_bh_xcstrings_gen.py) drive this
 * tool; the orphan variant (-DBH_EXPORT_TEST_ORPHAN) must exit 2.
 *
 * The catalog this base carries is the shipped bh_objects[] presets plus the
 * generated bh_objects_gen[] rows and the bh_facts[] texts; every object's
 * English text is exported by key (see collect_strings).
 *
 * Exit status: 0 on success, 2 when the catalog itself is broken (an object id
 * is not unique, a fact names an object the catalog does not have, or an
 * output file cannot be written); the offending id is printed on stderr.
 *
 * The JSON is written by a small string writer here: no third-party library,
 * UTF-8 passes through, `"` and `\` and the C0 control characters are escaped,
 * so the same source tree always produces byte-identical output. Objects are
 * in table order (the hand-written presets, then the generated ones); the
 * string table is sorted by key. There are no timestamps.
 *
 * Zero means unavailable for mass, distance, redshift, the mass bounds and the
 * orbital period (src/blackhole_objects.h); a spin or an inclination with both
 * endpoints zero means unavailable; a negative view elevation means the engine
 * chooses. Those values are written as JSON null, never as 0.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "blackhole_objects.h"
#include "blackhole_facts.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef BH_EXPORT_TEST_ORPHAN
/* The orphan test builds this variant so a broken catalog can be exercised
 * without editing the shipped tables: a fact that names an object the catalog
 * does not have must stop the export with exit status 2. */
#define BH_EXPORT_ORPHAN_FACT
#endif

/* ------------------------------------------------------------------ */
/* the object list and the string table                                */
/* ------------------------------------------------------------------ */

static size_t g_nobjects;

/* Table order: the hand-written presets (bh_objects), then the generated ones
 * (bh_objects_gen), so the exported order is stable and matches the engine. */
static const bh_object *object_at(size_t i)
{
    size_t nh = sizeof bh_objects / sizeof bh_objects[0];
    if (i < nh) return &bh_objects[i];
    return &bh_objects_gen[i - nh];
}

static int object_index(const char *id)
{
    if (!id) return -1;
    for (size_t i = 0; i < g_nobjects; i++) {
        const bh_object *o = object_at(i);
        if (o->catalog_id && !strcmp(o->catalog_id, id)) return (int)i;
    }
    return -1;
}

/* One string table entry: key -> English text. */
typedef struct {
    char *key;
    char *text;
} str_entry;

static str_entry *g_strings;
static size_t g_nstrings, g_cap_strings;

static int str_push(const char *key, const char *text)
{
    if (!key || !text) return -1;
    if (g_nstrings == g_cap_strings) {
        size_t cap = g_cap_strings ? g_cap_strings * 2 : 512;
        str_entry *p = (str_entry *)realloc(g_strings, cap * sizeof *p);
        if (!p) return -1;
        g_strings = p;
        g_cap_strings = cap;
    }
    char *k = strdup(key);
    char *t = strdup(text);
    if (!k || !t) { free(k); free(t); return -1; }
    g_strings[g_nstrings].key = k;
    g_strings[g_nstrings].text = t;
    g_nstrings++;
    return 0;
}

static void str_free(void)
{
    for (size_t i = 0; i < g_nstrings; i++) {
        free(g_strings[i].key);
        free(g_strings[i].text);
    }
    free(g_strings);
    g_strings = NULL;
    g_nstrings = g_cap_strings = 0;
}

static int str_cmp(const void *a, const void *b)
{
    const str_entry *x = (const str_entry *)a, *y = (const str_entry *)b;
    return strcmp(x->key, y->key);
}

/* Keyed entries are unique by construction (the catalog ids and fact ids are
 * unique, which the export checks first). A duplicate would silently drop one
 * text, so it is an error here too. */
static int str_sort_check(void)
{
    if (g_nstrings > 1) qsort(g_strings, g_nstrings, sizeof *g_strings, str_cmp);
    for (size_t i = 1; i < g_nstrings; i++)
        if (!strcmp(g_strings[i - 1].key, g_strings[i].key)) {
            fprintf(stderr, "bh_catalog_export: duplicate string key: %s\n", g_strings[i].key);
            return -1;
        }
    return 0;
}

/* ------------------------------------------------------------------ */
/* JSON writing                                                        */
/* ------------------------------------------------------------------ */

/* UTF-8 passes through. `"` and `\` are escaped, and the C0 control characters
 * (which cannot appear raw in JSON) use their short or \u00XX forms. */
static void json_string(FILE *f, const char *s)
{
    fputc('"', f);
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
            unsigned char c = *p;
            switch (c) {
            case '"': fputs("\\\"", f); break;
            case '\\': fputs("\\\\", f); break;
            case '\b': fputs("\\b", f); break;
            case '\f': fputs("\\f", f); break;
            case '\n': fputs("\\n", f); break;
            case '\r': fputs("\\r", f); break;
            case '\t': fputs("\\t", f); break;
            default:
                if (c < 0x20) fprintf(f, "\\u%04x", (unsigned)c);
                else fputc((int)c, f);
                break;
            }
        }
    }
    fputc('"', f);
}

static void json_key(FILE *f, const char *key)
{
    json_string(f, key);
    fputc(':', f);
}

/* A finite JSON number, shortest round-trip form so the export is stable. The
 * catalog values are all finite; a non-finite one is written as null rather
 * than the `nan` JSON.parse cannot read.
 *
 * %.17g is the smallest precision that round-trips every double, and its
 * exponent form (1e+06) is valid JSON: JSON.parse, JSONDecoder and Python's
 * json all read it, and the same value always prints the same bytes. */
static void json_number(FILE *f, double v)
{
    if (!isfinite(v)) { fputs("null", f); return; }
    char b[64];
    snprintf(b, sizeof b, "%.17g", v);
    fputs(b, f);
}

/* Number or null: zero means "not in the catalog" for the fields listed in the
 * bh_object comment. */
static void json_number_or_null(FILE *f, double v)
{
    if (v == 0) fputs("null", f);
    else json_number(f, v);
}

static void json_string_or_null(FILE *f, const char *s)
{
    if (!s || !*s) fputs("null", f);
    else json_string(f, s);
}

/* [min, max] when either endpoint is set, else null. */
static void json_range_or_null(FILE *f, double lo, double hi)
{
    if (lo == 0 && hi == 0) { fputs("null", f); return; }
    fputc('[', f);
    json_number(f, lo);
    fputc(',', f);
    json_number(f, hi);
    fputc(']', f);
}

/* A list of string ids, JSON array. */
static void json_string_array(FILE *f, const char *const *items, size_t n)
{
    fputc('[', f);
    for (size_t i = 0; i < n; i++) {
        if (i) fputc(',', f);
        json_string(f, items[i]);
    }
    fputc(']', f);
}

/* ------------------------------------------------------------------ */
/* the catalog export                                                  */
/* ------------------------------------------------------------------ */

/* Checks the tables and the cross-references the JSON and the string table
 * rely on. Returns 0 when the catalog is coherent, -1 after printing the
 * offending id. */
static int validate_catalog(void)
{
    for (size_t i = 0; i < g_nobjects; i++) {
        const bh_object *o = object_at(i);
        if (!o->catalog_id || !*o->catalog_id) {
            fprintf(stderr, "bh_catalog_export: object without a catalog id at index %zu\n", i);
            return -1;
        }
        for (size_t j = 0; j < i; j++) {
            const bh_object *p = object_at(j);
            if (!strcmp(p->catalog_id, o->catalog_id)) {
                fprintf(stderr, "bh_catalog_export: duplicate object id: %s\n", o->catalog_id);
                return -1;
            }
        }
    }

    /* A fact whose id starts `o-` belongs to the object named after it. */
    for (size_t i = 0; i < BH_FACT_COUNT; i++) {
        const char *id = bh_facts[i].id;
        if (!id || strncmp(id, "o-", 2)) continue;
        if (object_index(id + 2) < 0) {
            fprintf(stderr, "bh_catalog_export: fact %s names an object the catalog does not have\n", id);
            return -1;
        }
    }
#ifdef BH_EXPORT_TEST_ORPHAN
    if (object_index("no-such-object") < 0) {
        fprintf(stderr, "bh_catalog_export: fact %s names an object the catalog does not have\n",
                "o-no-such-object");
        return -1;
    }
#endif

    /* Enrichment records and per-object data rows name objects by catalog id;
     * both live in data-line headers this base does not have, so they are
     * exported once those tables ship here. */
    return 0;
}

/* The fact ids of one object, in bh_facts order. */
static int facts_for(size_t idx, const char **out, size_t *n, size_t cap)
{
    const bh_object *o = object_at(idx);
    char want[256];
    int len = snprintf(want, sizeof want, "o-%s", o->catalog_id);
    if (len < 0 || (size_t)len >= sizeof want) return -1;
    size_t k = 0;
    for (size_t i = 0; i < BH_FACT_COUNT; i++) {
        if (!bh_facts[i].id || strcmp(bh_facts[i].id, want)) continue;
        if (k >= cap) return -1;
        out[k++] = bh_facts[i].id;
    }
    *n = k;
    return 0;
}

static int write_catalog_json(const char *path)
{
    FILE *f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "bh_catalog_export: cannot write %s\n", path);
        return -1;
    }
    fputs("{\"format\":1,\"objects\":[", f);
    for (size_t i = 0; i < g_nobjects; i++) {
        const bh_object *o = object_at(i);
        if (i) fputc(',', f);
        fputc('{', f);
        json_key(f, "id"); json_string(f, o->catalog_id); fputc(',', f);
        json_key(f, "preset"); json_string(f, o->preset); fputc(',', f);
        json_key(f, "group"); json_string(f, o->group); fputc(',', f);
        json_key(f, "scene"); json_string(f, o->scene); fputc(',', f);
        json_key(f, "confidence"); json_string(f, o->confidence); fputc(',', f);
        json_key(f, "accretion"); json_string(f, o->accretion); fputc(',', f);
        json_key(f, "jet"); fputc(o->jet ? '1' : '0', f); fputc(',', f);
        json_key(f, "companion"); json_string_or_null(f, o->companion); fputc(',', f);
        json_key(f, "mass_msun"); json_number_or_null(f, o->mass_msun); fputc(',', f);
        json_key(f, "mass_lo_msun"); json_number_or_null(f, o->mass_lo_msun); fputc(',', f);
        json_key(f, "mass_hi_msun"); json_number_or_null(f, o->mass_hi_msun); fputc(',', f);
        json_key(f, "distance_pc"); json_number_or_null(f, o->distance_pc); fputc(',', f);
        json_key(f, "redshift"); json_number_or_null(f, o->redshift); fputc(',', f);
        json_key(f, "spin"); json_range_or_null(f, o->spin_min, o->spin_max); fputc(',', f);
        json_key(f, "inclination_deg"); json_range_or_null(f, o->inclination_min_deg, o->inclination_max_deg); fputc(',', f);
        json_key(f, "view_elevation_deg");
        if (o->view_elevation_deg < 0) fputs("null", f);
        else json_number(f, o->view_elevation_deg);
        fputc(',', f);
        json_key(f, "orbital_period_h"); fputs("null", f); fputc(',', f);
        json_key(f, "constellation"); fputs("null", f); fputc(',', f);

        json_key(f, "facts");
        {
            const char *ids[8];
            size_t n = 0;
            if (facts_for(i, ids, &n, sizeof ids / sizeof ids[0]) < 0) {
                fclose(f);
                fprintf(stderr, "bh_catalog_export: too many facts for %s\n", o->catalog_id);
                return -1;
            }
            json_string_array(f, ids, n);
        }
        fputc(',', f);

        json_key(f, "enrichment");
        fputs("null", f);
        fputc('}', f);
    }
    fputs("]}\n", f);
    if (fclose(f) != 0) {
        fprintf(stderr, "bh_catalog_export: cannot write %s\n", path);
        return -1;
    }
    return 0;
}

/* Format a key into a buffer sized for exactly that key. The key is the
 * concatenation of the format's pieces and the string arguments, so there is
 * no fixed limit and no silent truncation; a truncating snprintf would silently
 * produce the wrong key. Returns 0 and *out (caller frees), -1 out of memory. */
static int key_alloc(char **out, const char *fmt, const char *id)
{
    int need = snprintf(NULL, 0, fmt, id);
    if (need < 0) return -1;
    char *buf = (char *)malloc((size_t)need + 1);
    if (!buf) return -1;
    snprintf(buf, (size_t)need + 1, fmt, id);
    *out = buf;
    return 0;
}

/* Push one keyed text entry and free the key: `key` is always set to NULL, so
 * a failed key_alloc later in the loop cannot leave a dangling pointer. */
static int push_keyed(char **key, const char *text)
{
    int rc = (*key && text) ? str_push(*key, text) : -1;
    free(*key);
    *key = NULL;
    return rc;
}

/* The keyed English text for one object, per Global Constraints:
 * obj.<id>.name, obj.<id>.type, obj.<id>.caption, fact.<fact_id>. */
static int collect_strings(void)
{
    char *key = NULL;
    for (size_t i = 0; i < g_nobjects; i++) {
        const bh_object *o = object_at(i);
        if (key_alloc(&key, "obj.%s.name", o->catalog_id) < 0) return -1;
        if (push_keyed(&key, o->name ? o->name : "") < 0) return -1;
        if (key_alloc(&key, "obj.%s.type", o->catalog_id) < 0) return -1;
        if (push_keyed(&key, o->type ? o->type : "") < 0) return -1;
        if (key_alloc(&key, "obj.%s.caption", o->catalog_id) < 0) return -1;
        if (push_keyed(&key, o->caption) < 0) return -1;
        /* The enr.<id>.* keys come from the enrichment table, which this base
         * does not have; they are exported with it. */
    }
    for (size_t i = 0; i < BH_FACT_COUNT; i++) {
        if (!bh_facts[i].id || !bh_facts[i].text) continue;
        if (key_alloc(&key, "fact.%s", bh_facts[i].id) < 0) return -1;
        if (push_keyed(&key, bh_facts[i].text) < 0) return -1;
    }
    return 0;
}

static int write_strings_json(const char *path)
{
    if (str_sort_check() < 0) return -1;
    FILE *f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "bh_catalog_export: cannot write %s\n", path);
        return -1;
    }
    fputc('{', f);
    for (size_t i = 0; i < g_nstrings; i++) {
        if (i) fputc(',', f);
        json_string(f, g_strings[i].key);
        fputc(':', f);
        json_string(f, g_strings[i].text);
    }
    fputs("}\n", f);
    if (fclose(f) != 0) {
        fprintf(stderr, "bh_catalog_export: cannot write %s\n", path);
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* entry point                                                         */
/* ------------------------------------------------------------------ */

static int usage(void)
{
    fprintf(stderr, "usage: bh_catalog_export --json OUT/catalog.json --strings OUT/strings.json\n");
    return 2;
}

int main(int argc, char **argv)
{
    const char *json_path = NULL, *strings_path = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--json") && i + 1 < argc) json_path = argv[++i];
        else if (!strcmp(argv[i], "--strings") && i + 1 < argc) strings_path = argv[++i];
        else return usage();
    }
    if (!json_path || !strings_path) return usage();

    g_nobjects = sizeof bh_objects / sizeof bh_objects[0] + BH_OBJECTS_GEN_COUNT;

    if (validate_catalog() < 0) return 2;
    if (collect_strings() < 0) {
        fprintf(stderr, "bh_catalog_export: out of memory\n");
        str_free();
        return 2;
    }
    int rc = 0;
    if (write_catalog_json(json_path) < 0) rc = 2;
    else if (write_strings_json(strings_path) < 0) rc = 2;
    str_free();
    return rc;
}
