/* SPDX-License-Identifier: Apache-2.0 */
#ifndef BLACKHOLE_THERMAL_H
#define BLACKHOLE_THERMAL_H
#include <math.h>

/* Equatorial Kerr ISCO in Schwarzschild radii. */
static inline double bh_isco_rs(double spin, double direction) {
    if (spin == 0) return 3.;
    double a = fmin(.998, fabs(spin));
    double z1 = 1 + cbrt(1-a*a)*(cbrt(1+a)+cbrt(1-a));
    double z2 = sqrt(3*a*a+z1*z1);
    double d = sqrt((3-z1)*(3+z1+2*z2));
    return .5*(3+z2+(signbit(direction) ? d : -d));
}

static inline float bh_disk_edge(double spin,double direction) {
    return (float)fmax(1.001,bh_isco_rs(spin,direction));
}

/* Wyman, Sloan and Shirley asymmetric Gaussian colour matching functions. */
static inline double bh_gaussian(double nm,double peak,double left,double right) {
    double x=(nm-peak)*(nm<peak ? left : right);
    return exp(-.5*x*x);
}
static inline void bh_thermal_xyz(double kelvin,double xyz[3]) {
    xyz[0]=xyz[1]=xyz[2]=0.;
    if(kelvin<=0) return;
    for(int i=0;i<24;i++) {
        double w=380+(i+.5)*400/24.;
        double power=pow(550/w,5)/expm1(14387769./(w*kelvin));
        double x=.362*bh_gaussian(w,442,.0624,.0374)+1.056*bh_gaussian(w,599.8,.0264,.0323)-.065*bh_gaussian(w,501.1,.049,.0382);
        double y=.821*bh_gaussian(w,568.8,.0213,.0247)+.286*bh_gaussian(w,530.9,.0613,.0322);
        double z=1.217*bh_gaussian(w,437,.0845,.0278)+.681*bh_gaussian(w,459,.0385,.0725);
        xyz[0]+=power*x; xyz[1]+=power*y; xyz[2]+=power*z;
    }
}
#define BH_THERMAL_SIZE 1024
#define BH_THERMAL_MAX 40000
/* Evaluate the same zero-torque shape used by the shader at a reference
 * annulus. Keep the reference outside the compact, strongly shifted core. */
static inline double bh_thermal_reference(float temperature,float edge,int page_thorne) {
    double r=fmax(4.0,edge*4.775/3.);
    double heat=pow(3./fmax(edge,3.),.75);
    if(page_thorne){
        double x=sqrt(6.*r/edge),x0=sqrt(6.),a=sqrt(3.);
        double integral=x-x0-.5*a*log(((x-a)/(x+a))*((x0+a)/(x0-a)));
        heat=pow(fmax(integral,0.)/(pow(x,5)*(x*x-3.))/.0001146,.25);
    }
    return 6500.*fmin(1.,temperature*heat);
}

static inline void bh_thermal_bake(float rgb[BH_THERMAL_SIZE][3]) {
    double ref[3];
    bh_thermal_xyz(6500,ref);
    for(int i=0;i<BH_THERMAL_SIZE;i++) {
        double v[3];
        bh_thermal_xyz((double)i*BH_THERMAL_MAX/(BH_THERMAL_SIZE-1),v);
        rgb[i][0]=fmax(0,3.2406*v[0]-1.5372*v[1]-.4986*v[2])/ref[1];
        rgb[i][1]=fmax(0,-.9689*v[0]+1.8758*v[1]+.0415*v[2])/ref[1];
        rgb[i][2]=fmax(0,.0557*v[0]-.2040*v[1]+1.057*v[2])/ref[1];
    }
}
/* Linear relative luminance of the LUT at a temperature. The LUT's 6500 K
 * unit is storage only. */
static inline double bh_thermal_luma(double kelvin,const float rgb[BH_THERMAL_SIZE][3]) {
    double x=fmin(BH_THERMAL_MAX,fmax(0.,kelvin))*(BH_THERMAL_SIZE-1)/BH_THERMAL_MAX;
    int i=(int)x,j=i<BH_THERMAL_SIZE-1?i+1:i;
    const double weights[]={.2126,.7152,.0722};
    double y=0.;
    for(int k=0;k<3;k++)y+=weights[k]*(rgb[i][k]+(x-i)*(rgb[j][k]-rgb[i][k]));
    return y;
}
#define BH_THERMAL_TARGET .30
/* The thermal palette is color-coded temperature, not the color an eye would
 * see: deep red for the coolest gas, then orange, white, and blue-white for the
 * hottest inner gas, over the ray marcher's own range of temperatures. The
 * brightness still follows the Planck spectrum; the shader carries the same
 * five colors (thermalCode). */
#define BH_THERMAL_STOP_COLD 1800.
#define BH_THERMAL_STOP_HOT 6500.
static const double BH_THERMAL_CODE[5][3] = {   /* linear light */
    {.30, .004, .002}, {.72, .045, .002}, {1., .30, .01}, {1., .90, .74}, {.46, .64, 1.},
};
/* Five linear stops for the cell renderers, outer disk to inner rim. */
static inline void bh_thermal_stops(float stop[5][3]) {
    for(int i=0;i<5;i++) {
        const double *c=BH_THERMAL_CODE[i];
        double scale=(.25+.75*i/4.)/fmax(c[0],fmax(c[1],c[2]));
        for(int k=0;k<3;k++)stop[i][k]=(float)(c[k]*scale);
    }
}
#define BH_THERMAL_MAX_GAIN 92.
static inline float bh_thermal_exposure(double kelvin,const float rgb[BH_THERMAL_SIZE][3]) {
    double y=bh_thermal_luma(kelvin,rgb);
    return (float)(BH_THERMAL_TARGET/fmax(y,BH_THERMAL_TARGET/BH_THERMAL_MAX_GAIN));
}
/* Relative temperature of the disk at radius r (Schwarzschild radii), before
 * the observer shift: the same profile as the shader, one at the peak. */
static inline double bh_thermal_heat(double r,double edge,int page_thorne) {
    if(!page_thorne)return pow(3./fmax(r,edge),.75);
    double rs=r*3./edge;
    if(rs<=3.)return 0.;
    double x=sqrt(2.*rs),x0=sqrt(6.),a=sqrt(3.);
    double integral=x-x0-.5*a*log(((x-a)/(x+a))*((x0+a)/(x0-a)));
    return pow(fmax(integral,0.)/(pow(x,5)*(x*x-3.))/.0001146,.25);
}
/* Area-weighted mean visible luminance of a face-on disk between the edge and
 * the outer radius, at the observed (redshifted, unhardened) temperature with
 * no Doppler boost beyond the transverse factor. Weights are r dr with the
 * shader's inner ramp. */
#define BH_THERMAL_MEAN_STEPS 256
static inline double bh_thermal_disk_luma(double temperature,double edge,double outer,int page_thorne,const float rgb[BH_THERMAL_SIZE][3]) {
    double sum=0.,weight=0.;
    if(outer<=edge)outer=edge+1.;
    double dr=(outer-edge)/BH_THERMAL_MEAN_STEPS;
    for(int i=0;i<BH_THERMAL_MEAN_STEPS;i++){
        double r=edge+(i+.5)*dr;
        double u=fmin(1.,(r-edge)/.7),ramp=u*u*(3.-2.*u);
        double heat=fmin(1.,bh_thermal_heat(r,edge,page_thorne)*temperature);
        double lapse=sqrt(fmax(1.-1./fmax(r,1.001),.02));
        double beta2=.5/fmax(r-1.,2.);
        double kelvin=6500.*heat*lapse*sqrt(1.-beta2);
        sum+=bh_thermal_luma(kelvin,rgb)*r*ramp;
        weight+=r*ramp;
    }
    return weight>0.?sum/weight:0.;
}
/* Linear disk-luminance target before the display tonemapper. Calibrated so
 * the 320x180 thermal capture stays within its display-luma and clipping
 * bounds, including the high-spin prograde samples. */
#define BH_THERMAL_MEAN_TARGET .03
static inline float bh_thermal_disk_gain(double temperature,double edge,double outer,int page_thorne,const float rgb[BH_THERMAL_SIZE][3]) {
    double y=bh_thermal_disk_luma(temperature,edge,outer,page_thorne,rgb);
    return (float)(BH_THERMAL_MEAN_TARGET/fmax(y,BH_THERMAL_MEAN_TARGET/BH_THERMAL_MAX_GAIN));
}

#define BH_EMBER_TRANSPORT 0.5
#define BH_EMBER_MEAN_TARGET .09
#define BH_FROST_TRANSPORT 0.6
#define BH_FROST_MEAN_TARGET .065

typedef struct {
    double kelvin;
    double luma;
} BhHybridSample;

/* Match palTint's hybrid branch. Limit the line-of-sight velocity before
 * applying the reduced g^4 law and map the colour shift into a visual window. */
static inline BhHybridSample bh_hybrid_sample(double r, double edge, double outer,
                                              double projected, double grav,
                                              double color_shift, int frost) {
    double transport = frost ? BH_FROST_TRANSPORT : BH_EMBER_TRANSPORT;
    double inner_kelvin = frost ? 12000. : 6500.;
    double outer_kelvin = frost ? 6500. : 3000.;
    if (frost) projected *= 1.2;
    double radial = fmin(1., fmax(0., (r-edge)/fmax(outer-edge, .001)));
    double beta2 = .5/fmax(r-1., 2.);
    double dop = sqrt(1.-beta2)/(1.-fmin(1./3., fmax(-1./3., projected)));
    double lapse = pow(grav, transport);
    double color_dop = pow(fmax(.001, 1.+(dop-1.)*color_shift), transport);
    double kelvin = inner_kelvin-(inner_kelvin-outer_kelvin)*radial
                  +(frost ? 1900. : 1800.)*(color_dop-1.)+2000.*(lapse-1.);
    double luma = (.045+.955*pow(1.-radial, 1.65))*pow(dop*grav, 4.*transport);
    return (BhHybridSample){fmin(inner_kelvin, fmax(outer_kelvin, kelvin)), luma};
}

/* The same annular quadrature and inner ramp used by the thermal gain.
 * The fixed visual ramp has its own luminance law over the Planck colours. */
static inline float bh_hybrid_disk_gain(double edge, double outer, int frost) {
    double sum = 0., weight = 0.;
    if (outer <= edge) outer = edge+1.;
    double dr = (outer-edge)/BH_THERMAL_MEAN_STEPS;
    for (int i = 0; i < BH_THERMAL_MEAN_STEPS; i++) {
        double r = edge+(i+.5)*dr;
        double u = fmin(1., (r-edge)/.7);
        double w = r*u*u*(3.-2.*u);
        double grav = sqrt(fmax(1.-1./r, .02));
        sum += w*bh_hybrid_sample(r, edge, outer, 0., grav, 1., frost).luma;
        weight += w;
    }
    return (float)((frost ? BH_FROST_MEAN_TARGET : BH_EMBER_MEAN_TARGET)*weight/sum);
}
#endif
