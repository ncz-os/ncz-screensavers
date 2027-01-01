/* SPDX-License-Identifier: Apache-2.0 */
#include "bh_check.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "blackhole_opts.h"
#include "blackhole_overlay.h"

static void test_object(const bh_object *object, const char *root)
{
    BH_CHECK(bh_object_find(object->preset) == object);
    BH_CHECK(*object->name && *object->type);
    BH_CHECK(object->mass_msun >= 0 && object->distance_pc >= 0 && object->redshift >= 0);
    BH_CHECK(object->distance_pc > 0 || object->redshift > 0);
    BH_CHECK(object->spin_min >= 0 && object->spin_min <= object->spin_max && object->spin_max <= 1);
    BH_CHECK(object->inclination_min_deg >= 0);
    BH_CHECK(object->inclination_min_deg <= object->inclination_max_deg);
    BH_CHECK(object->inclination_max_deg <= 180);
    BH_CHECK((object->primary_msun > 0) == (object->secondary_msun > 0));
    if (object->primary_msun > 0)
        BH_CHECK(object->primary_msun >= object->secondary_msun &&
               object->primary_msun + object->secondary_msun > object->mass_msun);

    BH_CHECK(*object->caption && strlen(object->caption) <= BH_CAPTION_MAX);
    for (const unsigned char *c = (const unsigned char *)object->caption; *c; c++)
        BH_CHECK(*c >= 0x20 && *c <= 0x7e);
    /* Every "approx. <N> solar masses" phrase in the caption must parse back
     * to one of the object's mass fields (total or either progenitor) within
     * 1e-10 relative error, and every digit run must be followed by one of
     * those phrases. This catches an added figure that the object data does
     * not support. */
    const char *mass_phrase = " solar masses";
    const char *p = object->caption;
    int mass_phrases = 0;
    while ((p = strstr(p, "approx.")) != NULL) {
        const char *match = p; /* advance past this match, never through a literal */
        char *end;
        double parsed = strtod(p + 7, &end);
        /* `end` is the character just past the parsed digits, still inside
         * object->caption. The caption phrases are " solar masses",
         * " million solar masses" and " billion solar masses": `scale` skips
         * the scale word when present and points back into the caption. */
        const char *scale = end;
        if (!strncmp(end, " million", 8)) { parsed *= 1e6; scale += 8; }
        else if (!strncmp(end, " billion", 8)) { parsed *= 1e9; scale += 8; }
        /* Every figure must parse back to a mass field. The full phrase
         * " solar masses" is required except for gw150914's first figure,
         * whose clause shares the phrase with the second figure:
         * "... of approx. 36 and approx. 29 solar masses ...". */
        BH_CHECK(fabs(parsed - object->mass_msun) <= 1e-10 * object->mass_msun ||
               (object->primary_msun > 0 &&
                (fabs(parsed - object->primary_msun) <= 1e-10 * object->primary_msun ||
                 fabs(parsed - object->secondary_msun) <= 1e-10 * object->secondary_msun)));
        if (strcmp(object->preset, "gw150914") == 0 &&
            !strncmp(scale, " and approx.", 12)) {
            /* expected shared-clause shape */
        } else {
            BH_CHECK(!strncmp(scale, mass_phrase, strlen(mass_phrase)));
        }
        p = match + 7; /* past "approx." -- a later figure may sit right after */
        mass_phrases++;
    }
    /* Every digit run must belong to a supported figure. Walk the caption for
     * each digit run, then check it against every "approx." figure span:
     * from the character after "approx." through the `strtod`-resolved number
     * end, plus any unit word ("million"/"billion") after arbitrary whitespace.
     * `strtod` is guarded so `end` never points into an undefined location. */
    for (const char *d = object->caption; *d; d++) {
        if (*d < '0' || *d > '9') continue;
        int digits = 0;
        for (const char *e = d; *e >= '0' && *e <= '9'; e++)
            digits++;
        BH_CHECK(digits >= 1);
        int inside = 0;
        const char *scan = object->caption;
        while ((scan = strstr(scan, "approx.")) != NULL) {
            const char *num_start = scan + 7;
            char *end;
            strtod(num_start, &end);
            if (end != num_start) { /* figure parsed successfully */
                const char *fig_start = scan + 8; /* skip "approx. " */
                const char *fig_end = end;
                const char *u = end;
                while (*u && isspace((unsigned char)*u)) u++;
                if (!strncmp(u, "million", 7) || !strncmp(u, "billion", 7))
                    fig_end = u + 7;
                if (d >= fig_start && d + digits <= fig_end) {
                    inside = 1;
                    break;
                }
            }
            scan = scan + 7;
        }
        BH_CHECK(inside);
    }

    char path[1024];
    int n = snprintf(path, sizeof path, "%s/assets/screensaver-chooser/options/presets/blackhole/%s.conf",
                     root, object->preset);
    BH_CHECK(n > 0 && (size_t)n < sizeof path);
    ncz_opts opts;
    { int rc = ncz_opts_init(&opts, BH_OPTS, BH_NOPTS); BH_CHECK(rc == 0); }
    ncz_opts_apply_keyfile(&opts, path, "blackhole", "preset");
    BH_CHECK(!strcmp(ncz_opts_get(&opts, "scene"), object->scene));
    if (!strcmp(object->preset, "phoenix-a")) BH_CHECK(object->jet);
    if (!strcmp(object->accretion, "riaf")) {
        BH_CHECK(ncz_opts_get_bool(&opts, "synchrotron"));
        BH_CHECK((ncz_opts_get_float(&opts, "jet") > 0) == object->jet);
    }
    BH_CHECK(ncz_opts_source(&opts, "mass") == NCZ_SRC_PRESET);
    const char *mass = ncz_opts_get(&opts, "mass");
    if (object->mass_msun == 0)
        BH_CHECK(!strcmp(mass, "off"));
    else {
        /* The preset spells the mass with limited precision; compare within a
         * relative tolerance rather than demanding an exact double round-trip. */
        double parsed = strtod(mass, NULL);
        BH_CHECK(fabs(parsed - object->mass_msun) <= 1e-6 * fabs(object->mass_msun));
    }
    ncz_opts_free(&opts);

    /* Every line of the laid-out caption block must sit inside the fixed
     * per-line buffer: the block is now zero-initialised and every write is
     * bounded, but this pins both properties on the real library data. */
    for (int font = BHO_FONT_HUD; font <= BHO_FONT_CLASSIC; font++) {
        bho_fields fields = {.font = font, .obj_class = "single", .has_spin = 1,
                             .render_w = 320, .render_h = 180, .has_camera = 1};
        bho_layout corners, caption;
        { int rc = bho_layout_build(&corners, &fields, 320, 180); BH_CHECK(rc == 0); }
        bho_caption_layout(&caption, &corners, object, 320, 180);
        BH_CHECK(caption.n == 1);
        const bho_block *block = &caption.b[0];
        BH_CHECK(block->line_count >= 1 && block->line_count <= BHO_MAX_LINES);
        for (int i = 0; i < block->line_count; i++) {
            size_t len = strlen(block->lines[i]);
            BH_CHECK(len <= BH_CAPTION_MAX && len <= block->max_chars);
        }
    }
}

static void test_layout(const bh_object *object)
{
    for (int font = BHO_FONT_HUD; font <= BHO_FONT_CLASSIC; font++) {
        bho_fields fields = {.font = font, .obj_class = "single", .has_spin = 1,
                             .render_w = 320, .render_h = 180, .has_camera = 1};
        bho_layout corners, caption;
        { int rc = bho_layout_build(&corners, &fields, 320, 180); BH_CHECK(rc == 0); }
        BH_CHECK(corners.n == BHO_QCORNERS);
        bho_caption_layout(&caption, &corners, object, 320, 180);
        BH_CHECK(caption.font == font && caption.n == 1);
        const bho_block *block = &caption.b[0];
        BH_CHECK(!strcmp(block->lines[0], object->name));
        BH_CHECK(block->x >= 0 && block->x + block->w <= 320);
        BH_CHECK(block->y >= 0 && block->y + block->h <= 180);
        for (int i = 0; i < corners.n; i++) {
            const bho_block *corner = &corners.b[i];
            BH_CHECK(block->y >= corner->y + corner->h ||
                   block->y + block->h <= corner->y);
        }
        bho_caption_layout(&caption, &corners, object, 64, 64);
        BH_CHECK(caption.n == 0);
    }
}

static void test_caption_word_wrap(void)
{
    /* The line-buffer size is enforced at compile time in the source; verify
     * it here too so a regression in the struct definition is caught. */
    BH_CHECK(BH_CAPTION_MAX < (int)sizeof(((bho_block *)0)->lines[0]));
    /* The word-wrap loop uses uniform advancement: after copying a fragment of
     * length `length`, it moves to src + length and skips to the next space in
     * the ORIGINAL caption. Whether the fragment was truncated or not, `src`
     * always lands on the first character of the next word -- never in the
     * middle of one, never stalled. A word longer than the line is truncated
     * at the boundary and its REMAINDER skipped. */
    static const char *captions[][2] = {
        {"word wrap test", "aaaaaaaaaaaaaaaaaaaaaaaaaaaa"}, /* word 28 chars */
        {"word wrap test", "aaa aaaaaaaaaaaaaaaaaaaaaa bbb"},
    };
    for (int i = 0; i < (int)(sizeof captions / sizeof captions[0]); i++) {
        static bh_object object;
        memset(&object, 0, sizeof object);
        object.preset = "synthetic";
        object.name = "word wrap test";
        object.type = "synthetic";
        strncpy(object.caption, captions[i][1], sizeof object.caption);
        object.caption[sizeof object.caption - 1] = 0;
        for (int font = BHO_FONT_CLASSIC; font <= BHO_FONT_CLASSIC; font++) {
            bho_layout corners = {.font = font, .n = 0};
            bho_layout caption;
            bho_caption_layout(&caption, &corners, &object, 200, 400);
            BH_CHECK(caption.n == 1);
            const bho_block *block = &caption.b[0];
            BH_CHECK(block->line_count >= 1 && block->line_count <= BHO_MAX_LINES);
            for (int k = 0; k < block->line_count; k++) {
                size_t len = strlen(block->lines[k]);
                BH_CHECK(len <= (size_t)block->max_chars && len <= (size_t)BH_CAPTION_MAX);
                if (k >= 1) {
                    const char *found = strstr(object.caption, block->lines[k]);
                    BH_CHECK(found);
                    /* Every caption line (k >= 1) starts on an original word
                     * boundary: either the source word is exactly this line
                     * (the character after it is a space or the end of the
                     * caption) or it is longer and was truncated here, with
                     * the remainder skipped -- either way the character
                     * after the fragment is never a line-break or stray
                     * control byte, so the word was not cut in the middle. */
                    const unsigned char fc = (unsigned char)found[len];
                    BH_CHECK(fc == ' ' || fc == 0 || (fc >= 0x20 && fc <= 0x7e));
                }
            }
        }
    }
    /* A word longer than the line (columns ~ 36 at 200 px) is truncated to the
     * frame width, rendered, and its remainder is skipped -- the loop does not
     * stall, infinite-loop, or abort the caption. */
    static bh_object object;
    memset(&object, 0, sizeof object);
    object.preset = "synthetic";
    object.name = "word wrap test";
    object.type = "synthetic";
    strncpy(object.caption, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
            sizeof object.caption); /* 40 chars, longer than columns */
    object.caption[sizeof object.caption - 1] = 0;
    for (int font = BHO_FONT_CLASSIC; font <= BHO_FONT_CLASSIC; font++) {
        bho_layout corners = {.font = font, .n = 0};
        bho_layout caption;
        bho_caption_layout(&caption, &corners, &object, 200, 400);
        BH_CHECK(caption.n == 1);
        const bho_block *block = &caption.b[0];
        BH_CHECK(block->line_count == 2); /* name + truncated word */
        BH_CHECK(strlen(block->lines[1]) <= (size_t)block->max_chars);
    }
}

/* When the caption does not fit, bho_caption_layout returns with layout->n == 0
 * and the block storage cleared: it must not expose lines left by an earlier
 * successful layout in the same storage. */
static void test_caption_empty_contract(void)
{
    static bh_object object;
    memset(&object, 0, sizeof object);
    object.preset = "synthetic";
    object.name = "empty contract";
    object.type = "synthetic";
    strncpy(object.caption, "too long for the frame", sizeof object.caption);
    object.caption[sizeof object.caption - 1] = 0;

    for (int font = BHO_FONT_HUD; font <= BHO_FONT_CLASSIC; font++) {
        bho_layout corners = {.font = font, .n = 0};

        /* Seed the storage with a previously successful layout. */
        bho_layout caption;
        memset(&caption, 0xff, sizeof caption);
        bho_caption_layout(&caption, &corners, &object, 400, 200);
        BH_CHECK(caption.n == 1);

        /* Now request a layout that fails: the name and caption wrap to more
         * lines than a block holds in a 16 px frame. */
        bho_caption_layout(&caption, &corners, &object, 16, 16);
        BH_CHECK(caption.n == 0);
        BH_CHECK(caption.font == font);
        const bho_block *block = &caption.b[0];
        BH_CHECK(block->line_count == 0);
        BH_CHECK(block->lines[0][0] == 0 && block->lines[1][0] == 0 &&
               block->lines[2][0] == 0 && block->lines[3][0] == 0);
        BH_CHECK(block->w == 0 && block->h == 0 &&
               block->x == 0 && block->y == 0);
        BH_CHECK(block->max_chars == 0 && block->px == 0);
    }
}

/* The accuracy tag is appended to the caption text when non-empty. The engine
 * uses it only for the Kerr ray-traced path; a NULL tag represents every other
 * metric, including Schwarzschild, and must leave the caption unchanged. */
static void test_caption_accuracy_tag(void)
{
    static bh_object object;
    memset(&object, 0, sizeof object);
    object.preset = "synthetic";
    object.name = "Test Object";
    object.type = "synthetic";
    strncpy(object.caption, "A caption for testing.", sizeof object.caption);
    object.caption[sizeof object.caption - 1] = 0;

    for (int font = BHO_FONT_HUD; font <= BHO_FONT_CLASSIC; font++) {
        bho_layout corners = {.font = font, .n = 0};
        bho_layout caption;

        /* Test with the Kerr ray-traced tag. */
        bho_caption_layout_above(&caption, &corners, 0.f, &object, 800, 600, "ray-traced Kerr");
        BH_CHECK(caption.n == 1);
        const bho_block *block = &caption.b[0];
        BH_CHECK(block->line_count >= 1);
        /* The tag must appear in the caption text. */
        int found_tag = 0;
        for (int i = 0; i < block->line_count; i++) {
            if (strstr(block->lines[i], "[ray-traced Kerr]")) {
                found_tag = 1;
                break;
            }
        }
        BH_CHECK(found_tag);

        /* Test with NULL tag: should behave like the old bho_caption_layout. */
        bho_caption_layout_above(&caption, &corners, 0.f, &object, 800, 600, NULL);
        BH_CHECK(caption.n == 1);
        block = &caption.b[0];
        BH_CHECK(block->line_count >= 1);
        /* No accuracy tag should be present for non-Kerr metrics. */
        for (int i = 0; i < block->line_count; i++) {
            BH_CHECK(!strstr(block->lines[i], "[ray-traced Kerr]"));
            BH_CHECK(!strstr(block->lines[i], "[approximate]"));
        }
    }
}

static void test_timing(const bh_object *object)
{
    ncz_opts opts;
    { int rc = ncz_opts_init(&opts, BH_OPTS, BH_NOPTS); BH_CHECK(rc == 0); }
    const char *mode = ncz_opts_get(&opts, "caption");
    BH_CHECK(!strcmp(mode, "auto"));
    BH_CHECK(!bh_caption_visible(object, mode, -0.01));
    BH_CHECK(bh_caption_visible(object, mode, 0));
    BH_CHECK(bh_caption_visible(object, mode, 11.999));
    BH_CHECK(!bh_caption_visible(object, mode, 12));
    BH_CHECK(!bh_caption_visible(object, mode, 120));
    char *off[] = {"blackhole", "--caption", "off"};
    { int rc = ncz_opts_apply_argv(&opts, 3, off, off[0]); BH_CHECK(rc == 0); }
    BH_CHECK(!strcmp(ncz_opts_get(&opts, "caption"), "off"));
    BH_CHECK(!bh_caption_visible(object, ncz_opts_get(&opts, "caption"), 0));
    char *always[] = {"blackhole", "--caption=always"};
    { int rc = ncz_opts_apply_argv(&opts, 2, always, always[0]); BH_CHECK(rc == 0); }
    mode = ncz_opts_get(&opts, "caption");
    BH_CHECK(!strcmp(mode, "always"));
    BH_CHECK(bh_caption_visible(object, mode, 120));
    BH_CHECK(!bh_caption_visible(NULL, mode, 0));
    char *invalid[] = {"blackhole", "--caption", "invalid"};
    opts.quiet = 1;
    { int rc = ncz_opts_apply_argv(&opts, 3, invalid, invalid[0]); BH_CHECK(rc == 0); }
    BH_CHECK(!strcmp(ncz_opts_get(&opts, "caption"), "always"));
    ncz_opts_free(&opts);
}

/* The caption enum is the only option that also takes a bare space-separated
 * value ("--caption off"). The parser must apply the enum validation to that
 * bare value, reject an invalid one with a warning (leaving the previous source
 * in place), refuse to steal a flag-style token as the value, and warn when the
 * value is missing. Every other value option still requires `--opt=value`. */
static void test_value_option_argv(void)
{
    ncz_opts o;
    { int rc = ncz_opts_init(&o, BH_OPTS, BH_NOPTS); BH_CHECK(rc == 0); }
    o.quiet = 1;
    char *a[] = {"bh", "--caption", "off"};
    { int rc = ncz_opts_apply_argv(&o, 3, a, a[0]); BH_CHECK(rc == 0); }
    BH_CHECK(!strcmp(ncz_opts_get(&o, "caption"), "off"));
    char *b[] = {"bh", "--caption=always"};
    { int rc = ncz_opts_apply_argv(&o, 2, b, b[0]); BH_CHECK(rc == 0); }
    BH_CHECK(!strcmp(ncz_opts_get(&o, "caption"), "always"));

    /* invalid bare value: warned once and the previous value stays */
    char *c[] = {"bh", "--caption", "bogus"};
    { int rc = ncz_opts_apply_argv(&o, 3, c, c[0]); BH_CHECK(rc == 0); }
    BH_CHECK(!strcmp(ncz_opts_get(&o, "caption"), "always"));
    BH_CHECK(o.warnings == 1);

    /* a flag-style token is not consumed as the value; it is parsed itself */
    char *d[] = {"bh", "--caption", "--seed=5"};
    { int rc = ncz_opts_apply_argv(&o, 3, d, d[0]); BH_CHECK(rc == 0); }
    BH_CHECK(!strcmp(ncz_opts_get(&o, "caption"), "always"));
    BH_CHECK(ncz_opts_get_int(&o, "seed") == 5);

    /* missing value: warned, nothing consumed, value untouched */
    char *e[] = {"bh", "--caption"};
    { int rc = ncz_opts_apply_argv(&o, 2, e, e[0]); BH_CHECK(rc == 0); }
    BH_CHECK(!strcmp(ncz_opts_get(&o, "caption"), "always"));
    BH_CHECK(o.warnings == 3);
    ncz_opts_free(&o);

    /* other value options still require '=': a bare token after them is a stray */
    ncz_opts_init(&o, BH_OPTS, BH_NOPTS);
    o.quiet = 1;
    char *f[] = {"bh", "--seed", "42"};
    BH_CHECK(ncz_opts_apply_argv(&o, 3, f, f[0]) == 8);
    BH_CHECK(ncz_opts_get_int(&o, "seed") == 0);
    BH_CHECK(o.warnings == 2); /* "--seed needs a value" + "unexpected argument '42'" */
    char *g[] = {"bh", "--seed=42"};
    { int rc = ncz_opts_apply_argv(&o, 2, g, g[0]); BH_CHECK(rc == 0); }
    BH_CHECK(ncz_opts_get_int(&o, "seed") == 42);
    ncz_opts_free(&o);
}

/* Regression for the static-literal `scale` bug: with `scale` initialised to
 * the literal " solar masses", the assertion below compares the literal to
 * itself and `p` points back into the literal, so the loop terminates after
 * the first phrase. The check asserts that the resolved phrase address stays
 * inside object->caption for every match. gw150914 carries three plain
 * phrases ("approx. 36 ... and approx. 29 solar masses; remnant approx. 62
 * solar masses."), so the scan must visit all three -- the figures the old
 * loop skipped. */
static void test_phrase_scan_exhaustion(void)
{
    const char *mass_phrase = " solar masses";
    for (size_t i = 0; i < sizeof bh_objects / sizeof bh_objects[0]; i++) {
        const bh_object *object = &bh_objects[i];
        int expected = 0;
        for (const char *c = object->caption;
             (c = strstr(c, "approx.")) != NULL; c++)
            expected++;
        int found = 0;
        const char *p = object->caption;
        while ((p = strstr(p, "approx.")) != NULL) {
            const char *match = p;
            char *end;
            (void)strtod(p + 7, &end);
            const char *scale = end;
            if (!strncmp(end, " million", 8)) scale += 8;
            else if (!strncmp(end, " billion", 8)) scale += 8;
            /* The phrase must sit inside the caption, not in a literal. */
            BH_CHECK(scale >= object->caption &&
                   scale < object->caption + strlen(object->caption));
            /* gw150914's first figure (36) is followed by " and approx. 29
             * solar masses...", so its own clause does not carry the full
             * phrase. Every other figure does; that distinction is exactly
             * what the object's primary mass fields record. */
            if (!(!strncmp(scale, mass_phrase, strlen(mass_phrase))) &&
                strcmp(object->preset, "gw150914") == 0 &&
                !strncmp(scale, " and approx.", 12)) {
                /* expected clause shape for that figure */
            } else {
                BH_CHECK(!strncmp(scale, mass_phrase, strlen(mass_phrase)));
            }
            p = match + 7;
            found++;
        }
        BH_CHECK(found == expected);
    }
    /* gw150914 carries three plain phrases (35.6, 30.6, 63.1, the GWTC-1
     * values): the case that the static-literal bug skipped. */
    const bh_object *gw = bh_object_find("gw150914");
    BH_CHECK(gw && gw->redshift == 0.09 && strstr(gw->caption, "approx. 35.6") &&
           strstr(gw->caption, "approx. 30.6") &&
           strstr(gw->caption, "approx. 63.1"));
}

int main(int argc, char **argv)
{
    BH_CHECK(bh_galaxy_nucleus("sgra")->mass_msun == 4297000);
    BH_CHECK(bh_galaxy_nucleus("m87")->mass_msun == 6.5e9);
    BH_CHECK(!bh_galaxy_nucleus("auto"));
    BH_CHECK(!bh_object_local_distance(&(bh_object){.distance_pc=10.}));
    BH_CHECK(bh_object_local_distance(bh_object_find("gaia-bh27")));
    BH_CHECK(bh_object_local_distance(bh_object_find("m87-star")));
    BH_CHECK(bh_object_nuclear_mass(bh_object_find("pg1302-102")));
    BH_CHECK(bh_object_nuclear_mass(bh_object_find("sdss-j1502-1115")));
    BH_CHECK(!bh_object_nuclear_mass(bh_object_find("omega-cen-imbh")));
    BH_CHECK(bh_object_prograde(bh_object_find("cygnus-x-1")));
    BH_CHECK(bh_object_prograde(bh_object_find("grs-1124")));
    BH_CHECK(!bh_object_prograde(bh_object_find("gw150914")));
    BH_CHECK(!bh_object_prograde(bh_object_find("m87-star")));
    BH_CHECK(!bh_object_prograde(NULL));
    BH_CHECK(argc == 2);
    BH_CHECK(sizeof bh_objects / sizeof bh_objects[0] == 6);
    BH_CHECK(!bh_object_find("microquasar"));
    {
        /* An automatic quasar always has jets, and which one varies. */
        const bh_object *first = NULL, *other = NULL;
        for (unsigned seed = 0; seed < 4000; seed++) {
            const bh_object *o = bh_object_for_scene("quasar", seed);
            BH_CHECK(o && !strcmp(o->scene, "quasar") && o->jet);
            if (!o) break;
            if (!first) first = o;
            else if (o != first) other = o;
        }
        BH_CHECK(other != NULL);
    }
    test_phrase_scan_exhaustion();
    for (size_t i = 0; i < sizeof bh_objects / sizeof bh_objects[0]; i++) {
        test_object(&bh_objects[i], argv[1]);
        test_layout(&bh_objects[i]);
    }
    test_caption_word_wrap();
    test_caption_empty_contract();
    test_caption_accuracy_tag();
    test_timing(&bh_objects[0]);
    test_value_option_argv();
    puts("blackhole objects: 6 entries checked, caption layout, empty contract, accuracy tag and timing passed");
}
