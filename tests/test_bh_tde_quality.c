/* SPDX-License-Identifier: Apache-2.0 */
#include <stdio.h>
#include "bh_tde_quality.h"
static int bad;
#define CHECK(c,msg) do{if(!(c)){fprintf(stderr,"FAIL: %s\n",msg);bad=1;}}while(0)
int main(void){
 CHECK(!bh_tde_solid_allowed("Mali-G720-Immortalis","auto",0),"Mali auto keeps ellipsoids");
 CHECK(!bh_tde_solid_allowed("Mali-G720-Immortalis","medium",0),"Mali medium keeps ellipsoids");
 CHECK(!bh_tde_solid_allowed("Mali-G720-Immortalis","ultra",0),"Mali ultra keeps ellipsoids");
 CHECK(bh_tde_solid_allowed("Mali-G720-Immortalis","high",0),"Mali quality=high asks for solid");
 CHECK(!bh_tde_solid_allowed("Mali-G720-Immortalis","low",0),"low never solid");
 CHECK(bh_tde_solid_allowed("NVIDIA GeForce RTX 4060","auto",0),"RTX auto gets solid");
 CHECK(bh_tde_solid_allowed("AMD Radeon RX 7900","auto",0),"Radeon auto gets solid");
 CHECK(!bh_tde_solid_allowed("NVIDIA GeForce RTX 4060","low",0),"RTX low keeps ellipsoids");
 CHECK(!bh_tde_solid_allowed("NVIDIA GeForce RTX 4060","auto",1),"lite class keeps ellipsoids");
 CHECK(!bh_tde_solid_allowed(NULL,"low",0),"null renderer low");
 CHECK(bh_tde_solid_allowed(NULL,"auto",0),"null renderer auto behaves as a full GPU");
 return bad;
}
