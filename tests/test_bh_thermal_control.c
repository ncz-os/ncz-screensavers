/* SPDX-License-Identifier: Apache-2.0 */
#define _POSIX_C_SOURCE 200809L
#include "bh_thermal.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __linux__
#include <sys/stat.h>
#include <unistd.h>
#endif

static BhHeatReading reading(BhHeat level, BhHeat recovery)
{
    BhHeatReading r = {.level = level, .recovery = recovery};
    return r;
}

#ifdef __linux__
static void file(const char *root, const char *name, const char *value)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", root, name);
    FILE *out = fopen(path, "w");
    assert(out && fputs(value, out) >= 0 && fclose(out) == 0);
}

static void directory(const char *root, const char *name)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", root, name);
    assert(mkdir(path, 0700) == 0);
}

static void fixtures(void)
{
    const char *tmp = getenv("TMPDIR");
    char root[512];
    assert(snprintf(root, sizeof root, "%s/bh-sensors-XXXXXX", tmp ? tmp : "/tmp") <
           (int)sizeof root);
    assert(mkdtemp(root));
    assert(setenv("NCZ_BH_HWMON_ROOT", root, 1) == 0);
    assert(setenv("NCZ_BH_THERMAL_ROOT", root, 1) == 0);
    assert(setenv("NCZ_BH_DMI_ROOT", root, 1) == 0);
    assert(bh_heat_read().level == BHT_UNKNOWN && !bh_heat_known_model());
    directory(root, "hwmon1");
    directory(root, "hwmon2");
    directory(root, "hwmon3");
    directory(root, "thermal_zone1");
    file(root, "product_name", "MacBookPro16,1\n");
    file(root, "hwmon1/name", "amdgpu\n");
    file(root, "hwmon1/temp1_input", "87000\n");
    file(root, "hwmon1/temp1_max", "100000\n");
    file(root, "hwmon1/temp1_crit", "110000\n");
    file(root, "hwmon2/name", "t2smc\n");
    file(root, "hwmon2/temp25_input", "79000\n");
    file(root, "hwmon2/temp25_max", "78000\n");
    file(root, "hwmon2/temp25_crit", "93000\n");
    file(root, "hwmon2/temp26_input", "127000\n");
    file(root, "hwmon2/temp26_fault", "1\n");
    file(root, "hwmon3/name", "coretemp\n");
    file(root, "hwmon3/temp1_input", "150000\n");
    file(root, "hwmon3/temp2_input", "96000broken\n");
    file(root, "thermal_zone1/type", "x86_pkg_temp\n");
    file(root, "thermal_zone1/temp", "69000\n");
    file(root, "thermal_zone1/trip_point_0_type", "passive\n");
    file(root, "thermal_zone1/trip_point_0_temp", "86000\n");
    file(root, "thermal_zone1/trip_point_2_type", "critical\n");
    file(root, "thermal_zone1/trip_point_2_temp", "98000\n");
    BhHeatReading sample = bh_heat_read();
    assert(sample.level == BHT_HOT && sample.millicelsius == 79000 &&
           !strcmp(sample.sensor, "t2smc/temp25") && bh_heat_known_model());
    file(root, "thermal_zone1/temp", "99000\n");
    assert(bh_heat_read().level == BHT_CRITICAL);
    file(root, "thermal_zone1/temp", "70000\n");
    file(root, "hwmon2/temp25_input", "76000\n");
    sample = bh_heat_read();
    assert(sample.level == BHT_WARM && sample.recovery == BHT_HOT);

    const char *files[] = {"hwmon1/name", "hwmon1/temp1_input", "hwmon1/temp1_max",
        "hwmon1/temp1_crit", "hwmon2/name", "hwmon2/temp25_input", "hwmon2/temp25_max",
        "hwmon2/temp25_crit", "hwmon2/temp26_input", "hwmon2/temp26_fault",
        "hwmon3/name", "hwmon3/temp1_input", "hwmon3/temp2_input", "thermal_zone1/type",
        "thermal_zone1/temp", "thermal_zone1/trip_point_0_type", "thermal_zone1/trip_point_0_temp",
        "thermal_zone1/trip_point_2_type", "thermal_zone1/trip_point_2_temp", "product_name"};
    char path[600];
    for (size_t i = 0; i < sizeof files / sizeof *files; ++i) {
        snprintf(path, sizeof path, "%s/%s", root, files[i]);
        assert(unlink(path) == 0);
    }
    const char *dirs[] = {"hwmon1", "hwmon2", "hwmon3", "thermal_zone1"};
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; ++i) {
        snprintf(path, sizeof path, "%s/%s", root, dirs[i]);
        assert(rmdir(path) == 0);
    }
    assert(rmdir(root) == 0);
}

/* The CIX Sky1 layout: one SCMI hwmon device whose channels differ only by
 * label, and firmware zones with four-letter names. */
/* The whole tree of a Sky1 board: every firmware zone appears both as a thermal
 * zone and as an unlabelled hwmon device, beside drives, network PHYs and one
 * SCMI device whose first channel is not a processor. */
static void sky1_board(void)
{
    const char *tmp = getenv("TMPDIR");
    char root[512];
    assert(snprintf(root, sizeof root, "%s/bh-board-XXXXXX", tmp ? tmp : "/tmp") <
           (int)sizeof root);
    assert(mkdtemp(root));
    assert(setenv("NCZ_BH_HWMON_ROOT", root, 1) == 0);
    assert(setenv("NCZ_BH_THERMAL_ROOT", root, 1) == 0);
    assert(setenv("NCZ_BH_DMI_ROOT", root, 1) == 0);
    const struct { const char *zone, *temp, *low; } zones[] = {
        {"TZB0", "61000\n", "60000\n"}, {"TZB1", "66000\n", "60000\n"},
        {"TZM0", "66000\n", "60000\n"}, {"TZM1", "59000\n", "60000\n"},
        {"TZGT", "55000\n", "70000\n"}};
    char name[64], value[32];
    for (int i = 0; i < 5; ++i) {
        const char *trips[][2] = {{"critical\n", "98000\n"},
            {"passive\n", "85000\n"}, {"passive\n", zones[i].low}};
        snprintf(value, sizeof value, "%s\n", zones[i].zone);
        snprintf(name, sizeof name, "thermal_zone%d", i);
        directory(root, name);
        snprintf(name, sizeof name, "thermal_zone%d/type", i);
        file(root, name, value);
        snprintf(name, sizeof name, "thermal_zone%d/temp", i);
        file(root, name, zones[i].temp);
        for (int k = 0; k < 3; ++k) {
            snprintf(name, sizeof name, "thermal_zone%d/trip_point_%d_type", i, k);
            file(root, name, trips[k][0]);
            snprintf(name, sizeof name, "thermal_zone%d/trip_point_%d_temp", i, k);
            file(root, name, trips[k][1]);
        }
        snprintf(name, sizeof name, "hwmon%d", i);
        directory(root, name);
        snprintf(name, sizeof name, "hwmon%d/name", i);
        file(root, name, value);
        snprintf(name, sizeof name, "hwmon%d/temp1_input", i);
        file(root, name, zones[i].temp);
    }
    directory(root, "hwmon5");
    file(root, "hwmon5/name", "nvme\n");
    file(root, "hwmon5/temp1_input", "71000\n");
    directory(root, "hwmon7");
    file(root, "hwmon7/name", "r8169_0_100:00\n");
    file(root, "hwmon7/temp1_input", "90000\n");
    directory(root, "hwmon9");
    file(root, "hwmon9/name", "scmi_sensors\n");
    const char *labels[] = {"VPU", "GPU_btm", "PCB_SOC", "CPU_B1"};
    const char *temps[] = {"99000\n", "54000\n", "0\n", "67000\n"};
    for (int i = 0; i < 4; ++i) {
        snprintf(name, sizeof name, "hwmon9/temp%d_label", i + 1);
        snprintf(value, sizeof value, "%s\n", labels[i]);
        file(root, name, value);
        snprintf(name, sizeof name, "hwmon9/temp%d_input", i + 1);
        file(root, name, temps[i]);
    }
    BhHeatReading sample = bh_heat_read();
    assert(sample.level == BHT_NOMINAL && sample.millicelsius == 67000);
    file(root, "hwmon9/temp4_input", "79000\n");
    sample = bh_heat_read();
    assert(sample.level == BHT_WARM &&
           !strcmp(sample.sensor, "scmi_sensors/CPU_B1"));
    file(root, "thermal_zone4/temp", "86000\n");
    sample = bh_heat_read();
    assert(sample.level == BHT_HOT && !strcmp(sample.sensor, "TZGT"));

    for (int i = 0; i < 10; ++i) {
        const char *entries[] = {"name", "type", "temp", "temp1_input",
            "temp2_input", "temp3_input", "temp4_input", "temp1_label",
            "temp2_label", "temp3_label", "temp4_label", "trip_point_0_type",
            "trip_point_0_temp", "trip_point_1_type", "trip_point_1_temp",
            "trip_point_2_type", "trip_point_2_temp"};
        const char *kinds[] = {"hwmon", "thermal_zone"};
        for (int d = 0; d < 2; ++d) {
            char path[600];
            for (int k = 0; k < 17; ++k) {
                snprintf(path, sizeof path, "%s/%s%d/%s", root, kinds[d], i, entries[k]);
                (void)unlink(path);
            }
            snprintf(path, sizeof path, "%s/%s%d", root, kinds[d], i);
            (void)rmdir(path);
        }
    }
    assert(rmdir(root) == 0);
}

static void sky1_fixtures(void)
{
    const char *tmp = getenv("TMPDIR");
    char root[512];
    assert(snprintf(root, sizeof root, "%s/bh-sky1-XXXXXX", tmp ? tmp : "/tmp") <
           (int)sizeof root);
    assert(mkdtemp(root));
    assert(setenv("NCZ_BH_HWMON_ROOT", root, 1) == 0);
    assert(setenv("NCZ_BH_THERMAL_ROOT", root, 1) == 0);
    assert(setenv("NCZ_BH_DMI_ROOT", root, 1) == 0);
    directory(root, "hwmon0");
    file(root, "hwmon0/name", "scmi_sensors\n");
    const char *labels[] = {"PCB_HOT", "DDR_top", "SOC_BRCM", "VPU", "NPU",
                            "CPU_B0", "GPU_AVE"};
    for (int i = 0; i < 7; ++i) {
        char name[64], value[32];
        snprintf(name, sizeof name, "hwmon0/temp%d_label", i + 1);
        snprintf(value, sizeof value, "%s\n", labels[i]);
        file(root, name, value);
        snprintf(name, sizeof name, "hwmon0/temp%d_input", i + 1);
        /* Every rail that is not a processor is far too hot to be ignored. */
        file(root, name, i < 5 ? "120000\n" : "50000\n");
    }
    BhHeatReading sample = bh_heat_read();
    assert(sample.level == BHT_NOMINAL && sample.millicelsius == 50000);
    assert(!strncmp(sample.sensor, "scmi_sensors/", 13));
    file(root, "hwmon0/temp7_input", "84000\n");
    sample = bh_heat_read();
    assert(sample.level == BHT_WARM && !strcmp(sample.sensor, "scmi_sensors/GPU_AVE"));
    file(root, "hwmon0/temp7_input", "50000\n");
    const struct { const char *value; BhHeat level; } steps[] = {
        {"77000\n", BHT_NOMINAL}, {"78000\n", BHT_WARM}, {"84000\n", BHT_WARM},
        {"85000\n", BHT_HOT}, {"98000\n", BHT_CRITICAL}, {"90000\n", BHT_HOT}};
    for (int i = 0; i < 6; ++i) {
        file(root, "hwmon0/temp6_input", steps[i].value);
        assert(bh_heat_read().level == steps[i].level);
    }
    sample = bh_heat_read();
    assert(!strcmp(sample.sensor, "scmi_sensors/CPU_B0"));

    /* Labels are only trusted on that device. */
    file(root, "hwmon0/name", "nct6798\n");
    assert(bh_heat_read().level == BHT_UNKNOWN);

    const char *zones[] = {"TZB0", "TZB1", "TZM0", "TZM1", "TZGT"};
    for (int i = 0; i < 5; ++i) {
        char name[600], value[32];
        directory(root, "thermal_zone0");
        snprintf(value, sizeof value, "%s\n", zones[i]);
        file(root, "thermal_zone0/type", value);
        file(root, "thermal_zone0/temp", "86000\n");
        file(root, "thermal_zone0/trip_point_0_type", "passive\n");
        file(root, "thermal_zone0/trip_point_0_temp", "85000\n");
        file(root, "thermal_zone0/trip_point_1_type", "critical\n");
        file(root, "thermal_zone0/trip_point_1_temp", "100000\n");
        /* The measured layout also has lower passive trips for the fan. */
        file(root, "thermal_zone0/trip_point_2_type", "passive\n");
        file(root, "thermal_zone0/trip_point_2_temp", "60000\n");
        sample = bh_heat_read();
        assert(sample.level == BHT_HOT && !strcmp(sample.sensor, zones[i]));
        file(root, "thermal_zone0/temp", "69000\n");
        assert(bh_heat_read().level == BHT_NOMINAL);
        const char *zone_files[] = {"type", "temp", "trip_point_0_type",
            "trip_point_0_temp", "trip_point_1_type", "trip_point_1_temp",
            "trip_point_2_type", "trip_point_2_temp"};
        for (int k = 0; k < 8; ++k) {
            snprintf(name, sizeof name, "%s/thermal_zone0/%s", root, zone_files[k]);
            assert(unlink(name) == 0);
        }
        snprintf(name, sizeof name, "%s/thermal_zone0", root);
        assert(rmdir(name) == 0);
    }
    /* Other short firmware names stay unclassified. */
    directory(root, "thermal_zone0");
    file(root, "thermal_zone0/type", "TZPC\n");
    file(root, "thermal_zone0/temp", "99000\n");
    assert(bh_heat_read().level == BHT_UNKNOWN);

    char path[600];
    snprintf(path, sizeof path, "%s/thermal_zone0/type", root);
    assert(unlink(path) == 0);
    snprintf(path, sizeof path, "%s/thermal_zone0/temp", root);
    assert(unlink(path) == 0);
    snprintf(path, sizeof path, "%s/thermal_zone0", root);
    assert(rmdir(path) == 0);
    for (int i = 1; i <= 7; ++i) {
        snprintf(path, sizeof path, "%s/hwmon0/temp%d_label", root, i);
        assert(unlink(path) == 0);
        snprintf(path, sizeof path, "%s/hwmon0/temp%d_input", root, i);
        assert(unlink(path) == 0);
    }
    snprintf(path, sizeof path, "%s/hwmon0/name", root);
    assert(unlink(path) == 0);
    snprintf(path, sizeof path, "%s/hwmon0", root);
    assert(rmdir(path) == 0);
    assert(rmdir(root) == 0);
}
#endif

static void sensor_loss(void)
{
    BhHeatControl c = {0};
    const BhHeatReading critical = reading(BHT_CRITICAL, BHT_CRITICAL);
    const BhHeatReading lost = reading(BHT_UNKNOWN, BHT_UNKNOWN);
    const BhHeatReading cool = reading(BHT_NOMINAL, BHT_NOMINAL);
    for (int i = 0; i < 15; ++i) bh_heat_update(&c, critical, i, 1, 0);
    for (int i = 15; i <= 75; ++i) bh_heat_update(&c, lost, i, 1, 0);
    assert(c.observed == BHT_UNKNOWN && c.level == BHT_CRITICAL && !c.voxel);
    assert(bh_heat_scale(c.level) == .35 && bh_heat_fps(c.level) == 8);

    for (int i = 76; i < 106; ++i) bh_heat_update(&c, cool, i, 1, 0);
    assert(c.level == BHT_CRITICAL && c.observed == BHT_NOMINAL);
    bh_heat_update(&c, lost, 106, 1, 0);
    for (int i = 107; i < 137; ++i) bh_heat_update(&c, cool, i, 1, 0);
    assert(c.level == BHT_CRITICAL);
    bh_heat_update(&c, cool, 137, 1, 0);
    assert(c.level == BHT_HOT);
    for (int i = 138; i <= 167; ++i) bh_heat_update(&c, cool, i, 1, 0);
    assert(c.level == BHT_WARM);
    for (int i = 168; i <= 197; ++i) bh_heat_update(&c, cool, i, 1, 0);
    assert(c.level == BHT_NOMINAL && !c.voxel);

    /* Hot samples separated by sensor loss cannot be counted together. */
    for (int i = 198; i < 213; ++i) bh_heat_update(&c, critical, i, 1, 0);
    bh_heat_update(&c, lost, 213, 1, 0);
    for (int i = 214; i < 229; ++i) bh_heat_update(&c, critical, i, 1, 0);
    assert(!c.voxel);
    bh_heat_update(&c, critical, 229, 1, 0);
    assert(c.voxel);
    bh_heat_update(&c, lost, 230, 1, 0);
    assert(c.voxel);
}

int main(void)
{
#ifdef __linux__
    fixtures();
    sky1_fixtures();
    sky1_board();
#endif
    sensor_loss();
    BhHeatControl c = {0};
    const BhHeatReading hot = reading(BHT_HOT, BHT_HOT);
    const BhHeatReading cool = reading(BHT_NOMINAL, BHT_NOMINAL);
    bh_heat_update(&c, reading(BHT_UNKNOWN, BHT_UNKNOWN), 0, 1, 0);
    assert(bh_heat_fps(c.level) == 0 && bh_heat_scale(c.level) == 1.0);
    for (int i = 1; i < 16; ++i) bh_heat_update(&c, hot, i, 1, 0);
    assert(c.level == BHT_HOT && !c.voxel && bh_heat_fps(c.level) == 15);
    bh_heat_update(&c, hot, 16, 1, 0);
    assert(c.voxel);
    for (int i = 17; i < 50; ++i)
        bh_heat_update(&c, reading(BHT_WARM, BHT_HOT), i, 1, 0);
    assert(c.level == BHT_HOT);
    for (int i = 50; i <= 80; ++i) bh_heat_update(&c, cool, i, 1, 0);
    assert(c.level == BHT_WARM && c.voxel && !bh_heat_fps(c.level));
    for (int i = 81; i <= 110; ++i) bh_heat_update(&c, cool, i, 1, 0);
    assert(c.level == BHT_NOMINAL && c.voxel);

    /* Throttling cools the part at once; the held level still moves to voxel. */
    c = (BhHeatControl){0};
    bh_heat_update(&c, hot, 0, 1, 0);
    for (int i = 1; i < 15; ++i) bh_heat_update(&c, cool, i, 1, 0);
    assert(c.level == BHT_HOT && !c.voxel);
    bh_heat_update(&c, cool, 15, 1, 0);
    assert(c.voxel);

    c = (BhHeatControl){0};
    bh_heat_update(&c, hot, 0, 1, 0);
    bh_heat_update(&c, hot, 25, 1, 0);
    assert(!c.voxel);
    bh_heat_update(&c, hot, 26, 0, 1);
    assert(!c.voxel);
    bh_heat_update(&c, cool, 27, 1, 1);
    assert(c.voxel);

    c = (BhHeatControl){0};
    bh_heat_update(&c, hot, 0, 1, 0);
    for (int i = 1; i < 15; ++i)
        bh_heat_update(&c, reading(BHT_WARM, BHT_HOT), i, 1, 0);
    assert(c.level == BHT_HOT && !c.voxel);
    bh_heat_update(&c, reading(BHT_WARM, BHT_HOT), 15, 1, 0);
    assert(c.voxel);

    c = (BhHeatControl){0};
    bh_heat_update(&c, hot, 0, 1, 0);
    for (int i = 1; i <= 28; i += 3) bh_heat_update(&c, cool, i, 1, 0);
    bh_heat_update(&c, cool, 31, 1, 0);
    assert(c.level == BHT_WARM);
    bh_heat_update(&c, cool, 35, 1, 0);
    assert(c.cool_since == 35);
    for (int i = 36; i < 65; ++i) bh_heat_update(&c, cool, i, 1, 0);
    assert(c.level == BHT_WARM);
    bh_heat_update(&c, cool, 65, 1, 0);
    assert(c.level == BHT_NOMINAL);
    return 0;
}
