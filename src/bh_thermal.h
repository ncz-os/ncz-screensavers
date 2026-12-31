/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BH_THERMAL_CONTROL_H
#define BH_THERMAL_CONTROL_H

typedef enum {
    BHT_UNKNOWN, BHT_NOMINAL, BHT_WARM, BHT_HOT, BHT_CRITICAL
} BhHeat;

typedef struct {
    BhHeat level, recovery;
    int millicelsius;
    char sensor[80];
} BhHeatReading;

typedef struct {
    BhHeat level, observed;
    int voxel, initialized;
    double last_sample, hot_since, cool_since;
} BhHeatControl;

BhHeatReading bh_heat_read(void);
/* Call with GL_VENDOR before reading. The NVIDIA driver has no hwmon or
 * thermal zone, so its temperature is read through NVML, and only when that
 * GPU is the one drawing: asking it otherwise would wake an idle dGPU. */
void bh_heat_set_gl_vendor(const char *vendor);
int bh_heat_known_model(void);
void bh_heat_update(BhHeatControl *control, BhHeatReading reading, double now,
                    int allow_voxel, int known_hot);
const char *bh_heat_name(BhHeat level);
double bh_heat_scale(BhHeat level);
int bh_heat_fps(BhHeat level);

#endif
