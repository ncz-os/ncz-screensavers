/* SPDX-License-Identifier: Apache-2.0 */
/* Invariants of every generated catalog object (src/blackhole_objects_gen.h):
 * lookup, unique preset ids across both tables, a conf file for each, caption
 * text and layout, ranges, and conf/table agreement on the mass. */
#include "bh_check.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "blackhole_opts.h"
#include "blackhole_overlay.h"

#define NGEN ((int)BH_OBJECTS_GEN_COUNT)
#define NHAND ((int)(sizeof bh_objects / sizeof bh_objects[0]))

static void test_unique_ids(void)
{
    for (int i = 0; i < NGEN; i++) {
        const bh_object *o = &bh_objects_gen[i];
        BH_CHECK(o->preset && *o->preset);
        BH_CHECK(bh_object_find(o->preset) == o);
        for (int j = 0; j < NHAND; j++)
            BH_CHECK(strcmp(o->preset, bh_objects[j].preset) != 0);
        for (int j = i + 1; j < NGEN; j++)
            BH_CHECK(strcmp(o->preset, bh_objects_gen[j].preset) != 0);
    }
    for (int j = 0; j < NHAND; j++)
        BH_CHECK(bh_object_find(bh_objects[j].preset) == &bh_objects[j]);
    BH_CHECK(!bh_object_find("no-such-object"));
}

static void test_fields(const bh_object *o)
{
    BH_CHECK(*o->name && *o->type);
    BH_CHECK(o->mass_msun >= 0 && o->distance_pc >= 0 && o->redshift >= 0);
    BH_CHECK(o->mass_msun <= 1e11);
    BH_CHECK(o->spin_min >= 0 && o->spin_min <= o->spin_max && o->spin_max <= 0.998);
    BH_CHECK(o->inclination_min_deg >= 0);
    BH_CHECK(o->inclination_min_deg <= o->inclination_max_deg);
    BH_CHECK(o->inclination_max_deg <= 180);
    BH_CHECK((o->primary_msun > 0) == (o->secondary_msun > 0));
    if (o->primary_msun > 0)
        BH_CHECK(o->primary_msun >= o->secondary_msun &&
               o->primary_msun + o->secondary_msun > o->mass_msun);
    size_t len = strlen(o->caption);
    BH_CHECK(len > 0 && len <= BH_CAPTION_MAX);
    for (const unsigned char *c = (const unsigned char *)o->caption; *c; c++)
        BH_CHECK(*c >= 0x20 && *c <= 0x7e);
    for (const unsigned char *c = (const unsigned char *)o->name; *c; c++)
        BH_CHECK(*c >= 0x20 && *c <= 0x7e);
}

static void test_conf(const bh_object *o, const char *root)
{
    char path[1024];
    int n = snprintf(path, sizeof path,
                     "%s/assets/screensaver-chooser/options/presets/blackhole/%s.conf",
                     root, o->preset);
    BH_CHECK(n > 0 && (size_t)n < sizeof path);
    ncz_opts opts;
    { int rc = ncz_opts_init(&opts, BH_OPTS, BH_NOPTS); BH_CHECK(rc == 0); }
    ncz_opts_apply_keyfile(&opts, path, "blackhole", "preset");
    BH_CHECK(ncz_opts_source(&opts, "mass") == NCZ_SRC_PRESET);
    const char *mass = ncz_opts_get(&opts, "mass");
    if (o->mass_msun == 0)
        BH_CHECK(!strcmp(mass, "off"));
    else if (o->mass_msun < 5)
        BH_CHECK(!strcmp(mass, "auto"));
    else
        BH_CHECK(fabs(strtod(mass, NULL) - o->mass_msun) <= 1e-6 * o->mass_msun);
    ncz_opts_free(&opts);
}

/* Returns 1 when the caption laid out, 0 when it did not fit. */
static int caption_fits(const bh_object *o, int font, int w, int h)
{
    bho_fields fields = {.font = font, .obj_class = "single", .has_spin = 1,
                         .render_w = w, .render_h = h, .has_camera = 1};
    bho_layout corners, caption;
    { int rc = bho_layout_build(&corners, &fields, w, h); BH_CHECK(rc == 0); }
    bho_caption_layout(&caption, &corners, o, w, h);
    if (caption.n == 0)
        return 0;
    const bho_block *block = &caption.b[0];
    BH_CHECK(block->line_count >= 1 && block->line_count <= BHO_MAX_LINES);
    for (int i = 0; i < block->line_count; i++)
        BH_CHECK(strlen(block->lines[i]) <= (size_t)block->max_chars);
    return 1;
}

int main(int argc, char **argv)
{
    BH_CHECK(argc == 2);
    BH_CHECK(NGEN == 188);
    BH_CHECK(NGEN + NHAND == 194);
    test_unique_ids();
    BH_CHECK(bh_object_find("lb-1") && bh_object_find("gaia-bh27"));
    int seen[NGEN];
    memset(seen, 0, sizeof seen);
    for (unsigned seed = 0; seed < 8192; seed++) {
        const bh_object *o = bh_object_for_scene("single", seed);
        BH_CHECK(o && !strcmp(o->scene, "single"));
        for (int j = 0; j < NGEN; j++) if (o == &bh_objects_gen[j]) seen[j] = 1;
    }
    for (int j = 0; j < NGEN; j++) {
        const bh_object *o = &bh_objects_gen[j];
        BH_CHECK(seen[j] == (!strcmp(o->scene, "single") && strcmp(o->catalog_id, "lb-1")));
    }
    static const int sizes[][2] = {{1920, 1080}, {1280, 720}};
    int misfit[2] = {0, 0};
    for (int i = 0; i < NGEN; i++) {
        const bh_object *o = &bh_objects_gen[i];
        test_fields(o);
        test_conf(o, argv[1]);
        for (int s = 0; s < 2; s++)
            for (int font = BHO_FONT_HUD; font <= BHO_FONT_CLASSIC; font++)
                if (!caption_fits(o, font, sizes[s][0], sizes[s][1])) {
                    misfit[s]++;
                    printf("no fit: %s font %d at %dx%d\n", o->preset, font,
                           sizes[s][0], sizes[s][1]);
                }
    }
    BH_CHECK(misfit[0] == 0 && misfit[1] == 0);
    printf("blackhole generated objects: %d entries checked, all captions fit "
           "1920x1080 and 1280x720\n", NGEN);
    return 0;
}
