/* SPDX-License-Identifier: Apache-2.0 */
#define _POSIX_C_SOURCE 200809L
#include "bh_thermal.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#ifdef __linux__
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <ctype.h>

static const char *root(const char *key, const char *fallback)
{
    const char *value = getenv(key);
    return value && *value ? value : fallback;
}

static int read_value(const char *dir, const char *file, char *buf, size_t size)
{
    char path[1024];
    int length = snprintf(path, sizeof path, "%s/%s", dir, file);
    if (length < 0 || (size_t)length >= sizeof path) return 0;
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int ok = fgets(buf, (int)size, f) != NULL;
    if (ok) buf[strcspn(buf, "\r\n")] = 0;
    fclose(f);
    return ok;
}

static int read_number(const char *dir, const char *file)
{
    char buf[64], *end;
    if (!read_value(dir, file, buf, sizeof buf)) return 0;
    errno = 0;
    long result = strtol(buf, &end, 10);
    if (end == buf || errno || result < -100000 || result > 200000) return 0;
    while (isspace((unsigned char)*end)) ++end;
    return *end ? 0 : (int)result;
}

typedef enum { OTHER, CPU, GPU, SMC } SensorKind;

static SensorKind sensor_kind(const char *name)
{
    if (strstr(name, "smc") || strstr(name, "SMC")) return SMC;
    if (strstr(name, "gpu") || strstr(name, "radeon") ||
        !strcmp(name, "nouveau") || !strcmp(name, "i915") ||
        !strcmp(name, "xe")) return GPU;
    if (strstr(name, "cpu") || strstr(name, "pkg_temp") ||
        !strcmp(name, "coretemp") || !strcmp(name, "k10temp") ||
        !strcmp(name, "zenpower") || !strcmp(name, "acpitz")) return CPU;
    return OTHER;
}

/* Arm SCMI firmware exposes every channel under one device name, so only the
 * channel label says what is measured. Board, memory and other rails are left
 * out: their limits are not the processor's. */
static SensorKind label_kind(const char *label)
{
    if (!strncmp(label, "CPU_", 4)) return CPU;
    if (!strncmp(label, "GPU_", 4)) return GPU;
    return OTHER;
}

/* CIX Sky1 firmware zones: TZB<n> and TZM<n> are the big and mid CPU clusters,
 * TZGT is the GPU. */
static SensorKind sky1_zone_kind(const char *type)
{
    if (!strcmp(type, "TZGT")) return GPU;
    if ((!strncmp(type, "TZB", 3) || !strncmp(type, "TZM", 3)) &&
        isdigit((unsigned char)type[3]) && !type[4]) return CPU;
    return OTHER;
}

static BhHeat classify(int temp, int warm, int hot, int critical)
{
    if (temp >= critical) return BHT_CRITICAL;
    if (temp >= hot) return BHT_HOT;
    if (temp >= warm) return BHT_WARM;
    return BHT_NOMINAL;
}

/* Where to back off when the sensor states no limit of its own that fits the
 * part; "warm" starts 7 degrees below. */
enum { SKY1_HOT = 85000, SKY1_CRITICAL = 98000, NVIDIA_HOT = 87000 };

static void consider(BhHeatReading *reading, const char *sensor, SensorKind kind,
                     int temp, int max, int critical)
{
    if (temp < 5000 || temp > 130000) return;
    if (max < 45000 || max > 120000) max = 0;
    if (critical < 55000 || critical > 130000) critical = 0;
    if (!critical) critical = max ? max + 12000 : kind == GPU ? 105000 : 98000;
    if (!max || max >= critical)
        max = critical - (kind == GPU ? 15000 : 10000);
    BhHeat level = classify(temp, max - 7000, max, critical);
    BhHeat recovery = classify(temp + 4000, max - 7000, max, critical);
    if (recovery > reading->recovery) reading->recovery = recovery;
    if (level > reading->level ||
        (level == reading->level && temp > reading->millicelsius)) {
        reading->level = level;
        reading->millicelsius = temp;
        snprintf(reading->sensor, sizeof reading->sensor, "%.79s", sensor);
    }
}

/* NVML, loaded at runtime so nothing depends on the NVIDIA driver. The values
 * of these constants are part of its stable ABI. */
enum { NVML_GPU_SENSOR = 0, NVML_SLOWDOWN = 1, NVML_GPU_MAX = 3, NVML_DEVICES = 16 };
static struct {
    int wanted, state; /* state: 0 untried, 1 ready, -1 unavailable */
    int (*count)(unsigned *);
    int (*handle)(unsigned, void **);
    int (*temperature)(void *, int, unsigned *);
    int (*threshold)(void *, int, unsigned *);
} nvml;

void bh_heat_set_gl_vendor(const char *vendor)
{
    nvml.wanted = vendor && strstr(vendor, "NVIDIA");
}

static void nvml_load(void)
{
    nvml.state = -1;
    void *library = dlopen("libnvidia-ml.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!library) return;
    int (*init)(void);
    *(void **)&init = dlsym(library, "nvmlInit_v2");
    *(void **)&nvml.count = dlsym(library, "nvmlDeviceGetCount_v2");
    *(void **)&nvml.handle = dlsym(library, "nvmlDeviceGetHandleByIndex_v2");
    *(void **)&nvml.temperature = dlsym(library, "nvmlDeviceGetTemperature");
    *(void **)&nvml.threshold = dlsym(library, "nvmlDeviceGetTemperatureThreshold");
    if (!init || !nvml.count || !nvml.handle || !nvml.temperature || init() != 0) {
        dlclose(library);
        return;
    }
    nvml.state = 1;
}

static int nvml_limit(void *device, int which)
{
    unsigned value = 0;
    if (!nvml.threshold || nvml.threshold(device, which, &value) != 0 || value > 200)
        return 0;
    return (int)value * 1000;
}

static void scan_nvml(BhHeatReading *reading)
{
    if (!nvml.wanted) return;
    if (!nvml.state) nvml_load();
    unsigned count = 0;
    if (nvml.state < 0 || nvml.count(&count) != 0) return;
    for (unsigned i = 0; i < count && i < NVML_DEVICES; ++i) {
        void *device = NULL;
        unsigned celsius = 0;
        if (nvml.handle(i, &device) != 0 ||
            nvml.temperature(device, NVML_GPU_SENSOR, &celsius) != 0 || celsius > 200)
            continue;
        char sensor[24];
        snprintf(sensor, sizeof sensor, "nvml/gpu%u", i);
        /* Slowdown is where the driver starts cutting clocks. Back off at
         * NVIDIA_HOT, or sooner for a part whose slowdown or rated maximum
         * leaves less room (some report a rating above slowdown). */
        int slowdown = nvml_limit(device, NVML_SLOWDOWN);
        int rated = nvml_limit(device, NVML_GPU_MAX);
        int hot = NVIDIA_HOT;
        if (rated && rated < hot) hot = rated;
        if (slowdown && slowdown - 5000 < hot) hot = slowdown - 5000;
        consider(reading, sensor, GPU, (int)celsius * 1000, hot, slowdown);
    }
}

static void scan_hwmon(BhHeatReading *reading, const char *base)
{
    DIR *devices = opendir(base);
    if (!devices) return;
    struct dirent *device;
    while ((device = readdir(devices))) {
        if (strncmp(device->d_name, "hwmon", 5)) continue;
        char dir[1024], name[64];
        int length = snprintf(dir, sizeof dir, "%s/%s", base, device->d_name);
        if (length < 0 || (size_t)length >= sizeof dir ||
            !read_value(dir, "name", name, sizeof name)) continue;
        SensorKind kind = sensor_kind(name);
        int by_label = !kind && !strcmp(name, "scmi_sensors");
        if (!kind && !by_label) continue;
        DIR *inputs = opendir(dir);
        if (!inputs) continue;
        struct dirent *input;
        while ((input = readdir(inputs))) {
            if (strncmp(input->d_name, "temp", 4)) continue;
            const char *first = input->d_name + 4;
            const char *suffix = first + strspn(first, "0123456789");
            if (suffix == first || suffix - first > 5 || strcmp(suffix, "_input")) continue;
            int channel = atoi(first);
            char key[32], sensor[80], label[32];
            SensorKind channel_kind = kind;
            if (by_label) {
                snprintf(key, sizeof key, "temp%d_label", channel);
                if (!read_value(dir, key, label, sizeof label)) continue;
                channel_kind = label_kind(label);
                if (!channel_kind) continue;
            }
            snprintf(key, sizeof key, "temp%d_fault", channel);
            if (read_number(dir, key)) continue;
            snprintf(key, sizeof key, "temp%d_enable", channel);
            char enabled[16];
            if (read_value(dir, key, enabled, sizeof enabled) && !strcmp(enabled, "0")) continue;
            snprintf(key, sizeof key, "temp%d_max", channel);
            int max = read_number(dir, key);
            snprintf(key, sizeof key, "temp%d_crit", channel);
            int critical = read_number(dir, key);
            if (by_label) snprintf(sensor, sizeof sensor, "%.40s/%s", name, label);
            else snprintf(sensor, sizeof sensor, "%s/temp%d", name, channel);
            if (by_label) {
                max = SKY1_HOT;
                critical = SKY1_CRITICAL;
            }
            consider(reading, sensor, channel_kind, read_number(dir, input->d_name), max, critical);
        }
        closedir(inputs);
    }
    closedir(devices);
}

static void scan_zones(BhHeatReading *reading, const char *base)
{
    DIR *zones = opendir(base);
    if (!zones) return;
    struct dirent *entry;
    while ((entry = readdir(zones))) {
        if (strncmp(entry->d_name, "thermal_zone", 12)) continue;
        char dir[1024], name[64];
        int length = snprintf(dir, sizeof dir, "%s/%s", base, entry->d_name);
        if (length < 0 || (size_t)length >= sizeof dir ||
            !read_value(dir, "type", name, sizeof name)) continue;
        SensorKind kind = sensor_kind(name);
        /* Sky1's lower passive trips drive the fan and sit at everyday
         * temperatures; only the highest one marks an overheating part. */
        int sky1 = !kind && (kind = sky1_zone_kind(name));
        if (!kind) continue;
        int max = 0, critical = 0, highest = 0;
        DIR *trips = opendir(dir);
        if (!trips) continue;
        struct dirent *trip;
        while ((trip = readdir(trips))) {
            if (strncmp(trip->d_name, "trip_point_", 11)) continue;
            const char *first = trip->d_name + 11;
            const char *suffix = first + strspn(first, "0123456789");
            if (suffix == first || suffix - first > 5 || strcmp(suffix, "_type")) continue;
            char key[40], type[24];
            if (!read_value(dir, trip->d_name, type, sizeof type)) continue;
            snprintf(key, sizeof key, "trip_point_%d_temp", atoi(first));
            int temp = read_number(dir, key);
            if (!strcmp(type, "critical") && temp >= 55000 && temp <= 130000 &&
                (!critical || temp < critical)) critical = temp;
            if ((!strcmp(type, "hot") || !strcmp(type, "passive")) &&
                temp >= 45000 && temp <= 120000) {
                if (!max || temp < max) max = temp;
                if (temp > highest) highest = temp;
            }
        }
        closedir(trips);
        if (sky1 && highest) max = highest;
        consider(reading, name, kind, read_number(dir, "temp"), max, critical);
    }
    closedir(zones);
}

int bh_heat_known_model(void)
{
    char model[64];
    return read_value(root("NCZ_BH_DMI_ROOT", "/sys/class/dmi/id"),
                      "product_name", model, sizeof model) &&
           !strcmp(model, "MacBookPro16,1");
}
#endif

#ifndef __APPLE__
BhHeatReading bh_heat_read(void)
{
    BhHeatReading result = {0};
#ifdef __linux__
    scan_hwmon(&result, root("NCZ_BH_HWMON_ROOT", "/sys/class/hwmon"));
    scan_zones(&result, root("NCZ_BH_THERMAL_ROOT", "/sys/class/thermal"));
    scan_nvml(&result);
#endif
    return result;
}
#ifndef __linux__
int bh_heat_known_model(void) { return 0; }
#endif
#endif

#ifndef __linux__
void bh_heat_set_gl_vendor(const char *vendor) { (void)vendor; }
#endif

void bh_heat_update(BhHeatControl *c, BhHeatReading r, double now,
                    int allow_voxel, int known_hot)
{
    if (!c->initialized || now - c->last_sample > 3.0 || now < c->last_sample)
        c->hot_since = c->cool_since = -1.0;
    c->initialized = 1;
    c->last_sample = now;
    c->observed = r.level;
    if (r.level > c->level) {
        c->level = r.level;
        c->cool_since = -1.0;
    } else if (r.level != BHT_UNKNOWN && r.recovery < c->level) {
        if (c->cool_since < 0.0) c->cool_since = now;
        if (now - c->cool_since >= 30.0) {
            --c->level;
            c->cool_since = now;
        }
    } else {
        /* Missing readings keep the current limits and break the cool streak. */
        c->cool_since = -1.0;
    }
    /* A hot reading starts the timer and the held level keeps it: the limits
     * applied at "hot" cool the part within seconds, long before the voxel
     * switch is due. A lost sensor or a released level stops it. */
    if (r.level == BHT_UNKNOWN || c->level < BHT_HOT) c->hot_since = -1.0;
    else if (r.level >= BHT_HOT && c->hot_since < 0.0) c->hot_since = now;
    if (allow_voxel && (known_hot || (c->hot_since >= 0.0 && now - c->hot_since >= 15.0)))
        c->voxel = 1;
}

const char *bh_heat_name(BhHeat level)
{
    static const char *const names[] = {"unknown", "nominal", "warm", "hot", "critical"};
    return names[level];
}

double bh_heat_scale(BhHeat level)
{
    return level == BHT_CRITICAL ? .35 : level == BHT_HOT ? .50 : level == BHT_WARM ? .70 : 1.;
}

int bh_heat_fps(BhHeat level)
{
    return level == BHT_CRITICAL ? 8 : level == BHT_HOT ? 15 : 0;
}
