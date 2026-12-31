/* SPDX-License-Identifier: Apache-2.0 */
/* A stand-in libnvidia-ml.so.1 for test_bh_nvml, steered by the environment. */
#include <stdlib.h>

static unsigned value(const char *name)
{
    const char *text = getenv(name);
    return text ? (unsigned)strtoul(text, NULL, 10) : 0;
}

int nvmlInit_v2(void) { return (int)value("STUB_NVML_INIT"); }
int nvmlDeviceGetCount_v2(unsigned *count) { *count = 1; return 0; }
int nvmlDeviceGetHandleByIndex_v2(unsigned index, void **device)
{
    static int gpu;
    if (index) return 1;
    *device = &gpu;
    return 0;
}
int nvmlDeviceGetTemperature(void *device, int sensor, unsigned *celsius)
{
    (void)device; (void)sensor;
    *celsius = value("STUB_NVML_TEMP");
    return *celsius ? 0 : 1;
}
int nvmlDeviceGetTemperatureThreshold(void *device, int which, unsigned *celsius)
{
    (void)device;
    *celsius = value(which == 1 ? "STUB_NVML_SLOWDOWN" : which == 3 ? "STUB_NVML_MAX" : "");
    return *celsius ? 0 : 3;
}
