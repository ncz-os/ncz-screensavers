/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_DISK_H
#define BLACKHOLE_DISK_H

#include "blackhole_mass.h"
#include "blackhole_scenes.h"
#include "blackhole_thermal.h"

static inline int bh_disk_multi(int scene)
{
    return scene == BH_SC_BINARY || scene == BH_SC_MERGER || scene == BH_SC_THREE;
}

static inline int bh_disk_active(int scene, float flow)
{
    return flow < .5f && (scene == BH_SC_SINGLE || bh_disk_multi(scene));
}

/* A merger is heard by its waves and has no disk, as every page of the scene
 * says: none is drawn, whatever object or setting came along. */
static inline float bh_scene_disk_emission(int scene, float emission)
{
    return scene == BH_SC_MERGER ? 0.f : emission;
}

/* A flow that came from the saved settings, not from this launch. */
static inline int bh_saved_flow_ignored(int scene, float flow, int saved)
{
    return saved && flow >= .5f && (bh_disk_multi(scene) || scene == BH_SC_GALAXY);
}

/* M is the system mass for a binary or triple and the final mass for a
 * merger. The scene's r_s ratios carry catalog q and radiated fraction.
 * Use them even in unscaled mode, where there is no absolute temperature. */
static inline double bh_disk_mass_fraction(int scene, const BhSceneFrame *f, int i)
{
    if (!bh_disk_multi(scene)) return 1.;
    double total = f->holes[3] + f->holes[7];
    if (scene == BH_SC_THREE)
        return f->holes[4*i+3] / (total + f->holes[11]);
    double scale = scene == BH_SC_MERGER ? f->fx[3] : total;
    return (i == 2 ? total : f->holes[4*i+3]) / scale;
}

/* Mass of the holes on screen. M is the remnant for a merger, so before the
 * holes merge the pair is heavier than M by the radiated mass. */
static inline double bh_scene_total_mass(int scene, const BhSceneFrame *f, double M)
{
    if (scene != BH_SC_MERGER || !(f->fx[3] > 0.f)) return M;
    return M * (f->holes[3] + f->holes[7]) / f->fx[3];
}

/* Physical time unit GM/c^3. Compress the inverse mass with a shallow
 * power across systems, retaining more contrast within a system. The
 * animation clock already includes bh_mass_speed during live playback. */
static inline float bh_disk_clock(double mass, double fraction)
{
    double rate = mass > 0 ? pow(1e6/mass, .055) : 1.;
    return (float)(rate * pow(fmax(fraction, 1.e-6), -.8));
}

/* The shader divides by (r/Rg)^1.5 + signed spin. Use a short
 * illustrative exposure independent of playback speed and frame time. */
static inline float bh_disk_exposure(double mass)
{
    return mass > 0 ? (float)(.022 / (2.*M_PI*bh_mass_tg(mass))) : 0.f;
}

/* T_eff at fixed r/R_g relative to a ten-solar-mass reference. Supply
 * is in units of the same Eddington-scaled accretion rate. */
static inline double bh_disk_temperature_ratio(double mass, double supply)
{
    return pow(10.*supply/mass, .25);
}

static inline float bh_disk_color_scale(double mass, double supply, int thermal)
{
    if (mass <= 0) return (float)pow(supply, .25);
    double ratio = bh_disk_temperature_ratio(mass, supply);
    /* Map X-ray to UV temperatures into the visible palette range.
     * Keep the narrower spread for art palettes. */
    return (float)(thermal ? 1.7*pow(ratio,.22) : 1.3*pow(ratio,.11));
}

/* Independent stream for every illustrative spin, stable across frames.
 * Changing mass or environment must never select a different spin. */
static inline float bh_disk_draw_spin(uint32_t seed, int slot)
{
    return .1f + .85f*bhs_u(seed, 0, 977+slot);
}

/* The catalog's GW spin is a remnant estimate. No single Kerr spin
 * describes the binary's cavity. A pinned spin applies to all holes. */
static inline float bh_disk_spin(int scene, uint32_t seed, int i, float spin, int pinned)
{
    if (i == 2 && scene == BH_SC_BINARY) return 0.f;
    if (pinned) return spin;
    if (scene == BH_SC_MERGER) return i == 2 ? spin : bh_disk_draw_spin(seed, i+1);
    return i == 0 ? spin : bh_disk_draw_spin(seed, i);
}

/* The same annulus model is sampled by both multi-hole integrators.
 * xyz = angular momentum unit vectors. w = alignment radius in local Rs
 * (core), bounded tide (rim). wave carries m=1 and m=2 coefficients. */
typedef struct {
    float core[4], rim[4], wave[4];
} BhDiskTide;

/* How hole i's own disk differs from the heaviest hole's, all fed at the same
 * Eddington-scaled rate. q is its mass over the heaviest one (held to 0.25..1
 * so that an extreme ratio stays viewable). Shakura and Sunyaev (1973); Frank,
 * King and Raine, Accretion Power in Astrophysics:
 *   radius at fixed r/r_s         ~ M        (the scene geometry already)
 *   total light at fixed L/L_Edd  ~ M        -> per area ~ 1/M
 *   temperature at fixed r/r_s    ~ M^-1/4
 *   relative thickness H/r        ~ M^-1/10
 *   orbital rate at fixed r/r_s   ~ 1/M      (the callers' clocks; the ray
 *                                             marcher compresses it to M^-.8)
 * Brightness is shown in proportion, not as seen in any one band. */
typedef struct { float light, surface, temp, thick, size, tint[3], shade; } BhMiniDisk;
static inline BhMiniDisk bh_mini_disk(const BhSceneFrame *f, int i)
{
    float heavy = fmaxf(f->holes[3], fmaxf(f->holes[7], f->holes[11]));
    float q = heavy > 0.f ? f->holes[4*i+3] / heavy : 1.f;
    q = fminf(fmaxf(q, .25f), 1.f);
    /* Exaggerated on top of the relations, or two holes of like mass look
     * alike on a phone: the lighter disk is drawn smaller still (its radius
     * goes as M^1.4, not M) and the pair is colored apart, amber for the
     * heavier and blue-white for the lighter, far more than M^-1/4 gives.
     * shade is 0 when the masses are equal: nothing to tell apart. */
    float lightest = fminf(fminf(f->holes[3], f->holes[7]), heavy);
    if (f->holes[11] > 0.f) lightest = fminf(lightest, f->holes[11]);
    float shade = heavy > 0.f && lightest > 0.f && lightest < .98f * heavy ? 1.f : 0.f;
    float hot = fminf((1.f - q) / .4f, 1.f);
    return (BhMiniDisk){q, fminf(1.f / q, 2.f), powf(q, -.25f), powf(q, -.1f), powf(q, .4f),
                        {1.45f + (.55f - 1.45f) * hot, .86f + (1.05f - .86f) * hot, .34f + (1.9f - .34f) * hot},
                        shade};
}

/* One figure-eight period has the same pair distances despite the slow
 * turn of the orbit on screen. Integrate the secular rate over complete
 * periods and the remainder, independent of frame rate and seek order.
 * The same scene function supplies separations for both terms. */
static inline double bh_disk_triple_phase(const BhSceneCfg *c, int i, double t)
{
    double period=bh_three_period(c);
    if (!(period>0.) || !isfinite(period)) return 0.;
    double turns=floor(t/period), tail=t-turns*period, integral=0.;
    for (int part=0; part<2; part++) {
        double span=part ? tail : period;
        double count=part ? 1. : turns;
        if (span<=0 || count==0) continue;
        const int steps=48;
        for (int k=0;k<steps;k++) {
            BhSceneFrame f;
            bh_scene_frame(c,span*(k+.5)/steps,&f);
            const float *a=f.holes+4*i;
            if (a[3]<=0) continue;
            for (int j=0;j<3;j++) {
                const float *b=f.holes+4*j;
                if (i==j || b[3]<=0) continue;
                double r=hypot(b[0]-a[0],b[1]-a[1]);
                if (r<1.e-5) continue;
                integral+=count*span/steps*(b[3]/a[3])*pow(5*a[3]/r,3);
            }
        }
    }
    return integral;
}

/* Instantaneous, quadrupolar forcing of a tilted test ring. All three
 * choreographies are planar in the scene coordinates, so h = r x v is
 * along +/- z. The orbit-averaged term is even in h. The nonaxisymmetric
 * part is retained, especially for the two perturbers of a figure eight.
 * Rates, damping and the misalignment distribution are illustrative. */
static inline BhDiskTide bh_disk_tide(const BhSceneCfg *c, const BhSceneFrame *f,
                                      int i, double t, float tilt, float spin)
{
    BhDiskTide d = {.core={0,0,1,0}, .rim={0,0,1,0}};
    const float *a = f->holes + 4*i;
    if (a[3] <= 0 || f->fx[2] <= 0) return d;
    double az = 2*M_PI*bhs_u(c->seed,0,1011+i);
    double beta = (tilt < 0 ? 26 + 12*bhs_u(c->seed,0,1021+i) : tilt)*M_PI/180;
    d.core[0] = sin(beta)*cos(az);
    d.core[1] = sin(beta)*sin(az);
    d.core[2] = cos(beta);
    d.core[3] = spin > 0 ? 1.2 + 1.6*pow(spin,2./3.) : 0.;

    double sum=0, x1=0, y1=0, x2=0, y2=0;
    for (int j=0; j<3; j++) {
        const float *b = f->holes + 4*j;
        if (i==j || b[3]<=0) continue;
        double x=b[0]-a[0], y=b[1]-a[1], r=hypot(x,y);
        if (r<1.e-5) continue;
        /* Compare tides at a fixed reference radius, even as the
         * dynamically truncated disk shrinks during inspiral. */
        double w = (b[3]/a[3])*pow(5*a[3]/r,3);
        x/=r; y/=r;
        sum+=w;
        x1+=w*x; y1+=w*y;
        x2+=w*(x*x-y*y); y2+=w*2*x*y;
    }
    if (sum==0) return d;
    double tide=sum/(sum+.032);
    d.wave[0]=tide*x1/sum; d.wave[1]=tide*y1/sum;
    d.wave[2]=tide*x2/sum; d.wave[3]=tide*y2/sum;
    d.rim[3]=tide;
    /* Integrate the secular D^-3 rate for a circular orbit or the
     * actual D(t)=D0 (1-t/tc)^1/4 inspiral. Use quadrature for the triple. */
    double integral=t*sum;
    if (c->scene==BH_SC_MERGER) {
        double tc=f->gw[2], u=fmax(0.,1.-f->gw2[0]/tc);
        integral=4*tc*sum*pow(u,.75)*(1.-pow(u,.25));
    } else if (c->scene==BH_SC_THREE) {
        integral=bh_disk_triple_phase(c,i,t);
    }
    /* Regress the nodes about h. In the projected basis the oscillating
     * torque is the traceless part of sum w_j rhat_j rhat_j^T. */
    double phase=az-cos(beta)*(1.65*tide+1.1*integral);
    double ct=cos(2*phase), st=sin(2*phase);
    double twist=cos(beta)*.85*(d.wave[2]*ct+d.wave[3]*st);
    double align=.65*tide+.26*(d.wave[3]*ct-d.wave[2]*st);
    double outer=beta*(1.-align);
    d.rim[0]=sin(outer)*cos(phase+twist);
    d.rim[1]=sin(outer)*sin(phase+twist);
    d.rim[2]=cos(outer);
    return d;
}
#endif
