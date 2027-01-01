/* SPDX-License-Identifier: Apache-2.0 */
/* bh_a11y.h - does the person ask for less flashing or less motion? When they
 * do, the one flash of the supernova and burst scenes is left out, whatever the
 * grb-burst setting says.
 *
 * macOS: Reduce motion, and Dim flashing lights. Windows: Animation effects
 * off. Linux: the launcher reads the desktop's animation setting and passes it
 * on as NCZ_REDUCE_MOTION, which overrides the system answer everywhere
 * (0 = no, anything else = yes). */
#ifndef BH_A11Y_H
#define BH_A11Y_H
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif
#ifdef __APPLE__
int bh_a11y_mac_reduce(void); /* bh_idle_mac.m */
#endif

static inline int bh_reduce_flashing(void)
{
    const char *e = getenv("NCZ_REDUCE_MOTION");
    if (e && *e) return strcmp(e, "0") != 0;
#ifdef _WIN32
    BOOL animate = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0) && !animate;
#elif defined(__APPLE__)
    return bh_a11y_mac_reduce();
#else
    return 0;
#endif
}
#endif
