/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_AXIS_H
#define BLACKHOLE_AXIS_H

/* Draw a signed wobble in units of 90 degrees from two uniform draws. */
static inline float bh_auto_disk_tilt(float sign_draw, float magnitude_draw) {
    float m = magnitude_draw * magnitude_draw * magnitude_draw / 6.f;
    return sign_draw < 0.5f ? -m : m;
}

/* An explicit tilt is passed through without an automatic limit. */
static inline float bh_disk_tilt_degrees(float explicit_tilt, float wobble) {
    return explicit_tilt >= 0.f ? explicit_tilt : 90.f * (wobble < 0.f ? -wobble : wobble);
}

/* Apply after the seeded geometry draw and its camera adjustments. */
static inline void bh_flyby_axis(float *v, int flyby, int axis_override) {
    if (flyby != 0 && !axis_override) {
        v[35] = 0.f; v[36] = 0.f; v[37] = 1.f;
        v[38] = 0.f; v[42] = 0.f;
    }
}
#endif
