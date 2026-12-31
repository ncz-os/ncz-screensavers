/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_MASS_H
#define BLACKHOLE_MASS_H
#include <math.h>
/* Schwarzschild scale invariance means mass alone cannot change angular size
 * at fixed r/rs. This explicit artistic observer-selection law decreases r/rs
 * logarithmically with M. It never approaches the flight camera's 3.4 rs floor. */
static double bh_mass_fraction(double m){return fmax(0.,fmin(1.,log(m/5.)/log(2e9)));}
static double bh_mass_distance(double m){return 42.*pow(5.4/42.,bh_mass_fraction(m));}
/* The single scene never lets the law set its nearest distance beyond this:
 * at 30 to 40 rs a stellar-mass hole is a dot in an empty frame, and every
 * close shot of the flight camera is clamped out. */
#define BH_SINGLE_DISTANCE_MAX 18.
static double bh_mass_speed(double m){return 1.4*pow(.3/1.4,bh_mass_fraction(m));}
static double bh_mass_tg(double m){return 4.925490947e-6*m;}
static double bh_mass_rs(double m){return 2.953250076*m;}
static double bh_mass_shadow(double r){return 2.*asin(fmin(1.,2.598076211353316*sqrt(1.-1./r)/r))*180./3.141592653589793;}
/* Radius of Neptune's orbit, 30.07 au: the edge of the planetary system. */
#define BH_NEPTUNE_KM 4.498e9
/* How many Solar Systems (Neptune's orbit) fit side by side across the horizon. */
static inline double bh_mass_solar_systems(double m){return bh_mass_rs(m)/BH_NEPTUNE_KM;}
#endif
