/* SPDX-License-Identifier: Apache-2.0 */
/* Which tidal-disruption body path a GPU gets. The solid, sphere-traced bodies cost about 1 frame per second on
 * Mali, including the Immortalis parts that hold every other scene at 60 fps, so Mali keeps the ellipsoid path
 * unless quality=high asks for the solid one. quality=low and the lite class always keep the ellipsoids. */
#ifndef BH_TDE_QUALITY_H
#define BH_TDE_QUALITY_H
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <string.h>
static inline int bh_tde_solid_allowed(const char*renderer,const char*quality,int lite){
 if(lite||!quality||!strcmp(quality,"low"))return 0;
 if(renderer&&strcasestr(renderer,"mali"))return !strcmp(quality,"high");
 return 1;
}
#endif
