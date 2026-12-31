/* SPDX-License-Identifier: Apache-2.0 */
#include <stdio.h>
#include "blackhole_thermal.h"
#include "blackhole_delay.h"
#include "blackhole_meter.h"
#include "blackhole_shear.h"
#include "blackhole_streaks.h"
#define CHECK(c) do { if(!(c)){fprintf(stderr,"failed at %d: %s\n",__LINE__,#c);return 1;} } while(0)

static double bolometric(double t) {
    double sum=0;
    for(double logw=log(1e-8);logw<log(.01);logw+=.003){
        double w=exp(logw);
        sum+=pow(w,-4)/expm1(.014387769/(w*t));
    }
    return sum;
}

static double interpolated(const float *values,double phase){
    double x=fmin(1.,fmax(0.,phase))*(BHT_NS-1);
    int i=(int)x,j=i<BHT_NS-1?i+1:i;
    return values[i]+(values[j]-values[i])*(x-i);
}

/* Observer at infinity, face-on ring at 6 rs. */
static double ring_radius(const BhtTable *t,double phi,int atlas) {
    double lo=BHT_BC*1.000001,hi=9;
    for(int n=0;n<45;n++){
        double b=(lo+hi)/2,u;
        if(atlas){
            double row=BHT_NB+(BHT_NB-1)*(log(b/BHT_BC-1)+16)/(16+BHT_LOG_MAX);
            int j=(int)row;
            double weight=row-j;
            double end=t->ends[2*j+1]*(1-weight)+weight*t->ends[2*j+3];
            double folded=fmin(phi,2*end-phi)/end;
            u=(1-weight)*interpolated(t->inverse+j*BHT_NS,folded)
              +weight*interpolated(t->inverse+(j+1)*BHT_NS,folded);
        }else{
            BhtPoint p={0,1/b};
            for(int k=0;k<4096;k++)p=bht_step(p,phi/4096,1.5);
            u=p.u;
        }
        if(u>1./6)lo=b;else hi=b;
    }
    return (hi+lo)/2;
}

/* Direct finite-observer RK4 with midpoint coordinate-time integration. */
static double source_delay(double phi,double *impact){
    double lo=BHT_BC,hi=5.,time=0;
    for(int j=0;j<44;j++){
        double b=(lo+hi)/2,h=phi/4096;
        BhtPoint p={1./30,sqrt(1/(b*b)-(1.-1./30)/(30*30))};
        time=0;
        for(int k=0;k<4096;k++){
            BhtPoint mid=bht_step(p,h/2,1.5);
            time+=h/(b*mid.u*mid.u*(1-mid.u));
            p=bht_step(mid,h/2,1.5);
        }
        if(p.u>1./3)lo=b;else hi=b;
    }
    *impact=(lo+hi)/2;
    return time;
}

static double atlas_delay(const BhtTable *t,double b,double phi){
    double row=BHT_NB+(BHT_NB-1)*(log(b/BHT_BC-1)+16)/(16+BHT_LOG_MAX);
    int j=(int)row;
    double result=0;
    for(int i=j;i<=j+1;i++){
        const float *forward=t->forward+i*BHT_NS;
        double turn=1/t->ends[2*i],end=t->ends[2*i+1];
        double start=interpolated(forward,1-sqrt(1-turn/30)),phase=start+phi;
        float delay[BHT_NS];
        bh_delay_row(delay,t->inverse+i*BHT_NS,bht_impact(i),end);
        double d0=interpolated(delay,start/end);
        double d1=interpolated(delay,fmin(phase,2*end-phase)/end);
        double t0=30+log(29),t1=3+log(2);
        double path=phase>end?t0+t1-2*(turn+log(turn-1))+2*delay[BHT_NS-1]-d0-d1:
                            fabs(t0-t1)+fabs(d1-d0);
        result+=path*(i==j?1-(row-j):row-j);
    }
    return result;
}

static int compare_luma(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

/* Sample the default close-framing camera with Schwarzschild rays and the
 * thermal exposure model's smooth annulus. Sky and disk texture are omitted. */
static int test_hybrid(const float lut[BH_THERMAL_SIZE][3], int frost) {
    const double pi = acos(-1.), outer = 12., edge = 3.;
    const double weights[] = {.2126, .7152, .0722};
    const char *name = frost ? "frost" : "ember";
    double last_kelvin = frost ? 12000. : 6500., last_blue = 2.;
    double min_ratio = INFINITY, max_ratio = 0., max_shift = 0.;
    for (int i = 0; i <= 20; i++) {
        double r = edge + (outer-edge)*i/20.;
        BhHybridSample s = bh_hybrid_sample(r, edge, outer, 0., sqrt(1.-1./r), 1., frost);
        double xyz[3];
        bh_thermal_xyz(s.kelvin, xyz);
        double blue = xyz[2]/xyz[1];
        CHECK(s.kelvin <= last_kelvin && blue <= last_blue);
        if (frost) {
            if (i == 0) CHECK(s.kelvin > 11500. && blue > 1.4);
            if (i == 20) CHECK(s.kelvin == 6500. && blue > 1.);
        } else {
            if (i == 0) CHECK(s.kelvin > 6150. && blue > .95);
            if (i == 20) CHECK(s.kelvin == 3000. && blue < .40);
        }
        last_kelvin = s.kelvin;
        last_blue = blue;

        double speed = sqrt(.5/fmax(r-1., 2.))*sin(70.*pi/180.);
        BhHybridSample approaching = bh_hybrid_sample(r, edge, outer, speed, sqrt(1.-1./r), 1., frost);
        BhHybridSample receding = bh_hybrid_sample(r, edge, outer, -speed, sqrt(1.-1./r), 1., frost);
        double ratio = approaching.luma/receding.luma;
        double shift = approaching.kelvin-receding.kelvin;
        CHECK(ratio >= (frost ? 3. : 2.) && ratio <= (frost ? 6. : 4.+1e-12));
        CHECK(shift >= 0. && shift <= (frost ? 900. : 700.));
        min_ratio = fmin(min_ratio, ratio);
        max_ratio = fmax(max_ratio, ratio);
        max_shift = fmax(max_shift, shift);
    }
    printf("%s at 70 degrees from the disk normal, local pre-tone-map approach/recede ratio %.3f to %.3f, max colour shift %.1f K\n",
           name, min_ratio, max_ratio, max_shift);

    enum { WIDTH = 320, HEIGHT = 180, PIXELS = WIDTH*HEIGHT };
    const double elevation = 10.*pi/180., distance = 8.5, observer = 1.-1./distance;
    double frame[PIXELS], sum = 0.;
    double gain = bh_hybrid_disk_gain(edge, outer, frost);
    const double steel[] = {.62, .82, 1.};
    const double sky[] = {.0002, .0006, .0018};
    for (int i = 0; i < PIXELS; i++) {
        double x = (2.*(i%WIDTH+.5)-WIDTH)/HEIGHT;
        double y = (2.*(i/WIDTH+.5)-HEIGHT)/HEIGHT;
        double offset = hypot(x,y), tangent_z = cos(elevation)*y/offset;
        double impact = distance*offset/sqrt(observer*(1.+offset*offset));
        double rgb[3] = {0.};
        double crossing = atan2(-sin(elevation), tangent_z)+pi;
        BhtPoint ray = {1./distance, 1./(impact*sqrt(1.+offset*offset))};
        double phase = 0.;
        for (int order = 0; order < 12; order++, crossing += pi) {
            while (phase < crossing && ray.u > 0. && ray.u < 1.) {
                double step = fmin(.02, crossing-phase);
                ray = bht_step(ray, step, 1.5);
                phase += step;
            }
            if (ray.u <= 0. || ray.u >= 1.) break;
            double r = 1./ray.u;
            if (r < edge || r > outer) continue;
            double radius_xy = sqrt(1.-pow(sin(elevation)*cos(phase)+tangent_z*sin(phase), 2.));
            double grav = sqrt((1.-ray.u)/observer);
            double projected = -sqrt(.5/fmax(r-1., 2.))*impact*ray.u*sqrt(1.-ray.u)
                               *cos(elevation)*x/(offset*radius_xy);
            BhHybridSample s = bh_hybrid_sample(r, edge, outer, projected, grav, 1., frost);
            double u = fmin(1., (r-edge)/.7);
            double y_linear = gain*s.luma;
            double sample = s.kelvin*(BH_THERMAL_SIZE-1)/BH_THERMAL_MAX;
            int j = (int)sample;
            for (int c = 0; c < 3; c++)
                rgb[c] = lut[j][c]+(sample-j)*(lut[j+1][c]-lut[j][c]);
            double luminance = bh_thermal_luma(s.kelvin, lut);
            if (frost) {
                double tint = .25+.75*(r-edge)/(outer-edge);
                double grey = luminance;
                luminance = 0.;
                for (int c = 0; c < 3; c++) {
                    rgb[c] = (1.-tint)*grey+tint*rgb[c]*steel[c];
                    luminance += rgb[c]*weights[c];
                }
                CHECK(rgb[0] <= rgb[1] && rgb[1] <= rgb[2]);
            }
            double scale = y_linear*u*u*(3.-2.*u)/luminance;
            for (int c = 0; c < 3; c++) rgb[c] *= scale;
            break;
        }
        if (impact >= BHT_BC) {
            double width = 2.*distance*(fabs(x)+fabs(y))
                           /(HEIGHT*offset*sqrt(observer)*pow(1.+offset*offset, 1.5));
            double q = (impact-BHT_BC)/width;
            double ring = exp(-q*q), halo = .045*exp(-q*q*.16);
            for (int c = 0; c < 3; c++)
                rgb[c] = (1.-ring)*(rgb[c]+(frost ? sky[c] : 0.))+6.*ring+halo;
        }
        double luma = 0.;
        for (int c = 0; c < 3; c++) {
            double display = rgb[c]/(1.+rgb[c]);
            luma += weights[c]*fmax(0., pow(display, 1./2.2)-.018);
        }
        frame[i] = luma;
        sum += luma;
    }
    CHECK(frame[(HEIGHT/2)*WIDTH+WIDTH/2] == 0.);
    qsort(frame, PIXELS, sizeof *frame, compare_luma);
    double mean = sum/PIXELS, p99 = frame[PIXELS*99/100];
    printf("%s CPU frame mean %.6f, p99 %.6f\n", name, mean, p99);
    /* +-8% around the measured CPU means (ember 0.222, frost 0.208): wide
     * bounds let a 44% exposure-gain cut (BH_EMBER_MEAN_TARGET .09 -> .05,
     * mean 0.175) pass; these do not. */
    CHECK(mean >= (frost ? .191 : .204) && mean <= (frost ? .225 : .240) && p99 < .85);
    return 0;
}

int main(void){
    const double isco[][3]={{0,1,6},{.5,1,4.233},{.9,1,2.321},{.998,1,1.237},
                            {0,-1,6},{.9,-1,8.717},{.998,-1,8.994}};
    for(unsigned i=0;i<sizeof(isco)/sizeof(*isco);i++)
        CHECK(fabs(2*bh_isco_rs(isco[i][0],isco[i][1])/isco[i][2]-1)<.005);
    CHECK(bh_disk_edge(.998,1)==1.001f && bh_disk_edge(.998,-0.)>4.49f);
    double pi=acos(-1.);
    for(int deg=0;deg<=90;deg+=45){
        double angle=deg*pi/180,b=BHT_BC;
        for(int sign=-1;sign<=1;sign+=2){
            double impact=b*(1+.001*sign);
            /* Rotate the camera and its local radial direction together. */
            double R=30,tang=impact*sqrt(1-1/R)/R,rad=-sqrt(1-tang*tang);
            double cx=R*sin(angle),cz=R*cos(angle);
            double dx=rad*sin(angle)+tang*cos(angle),dz=rad*cos(angle)-tang*sin(angle);
            double magnitude=fabs(cz*dx-cx*dz)/sqrt(1-1/R);
            int steps;double end;BhtPoint last;
            CHECK(bht_trace(magnitude,.001,1.5,NULL,100000,&steps,&end,&last)==(sign<0?1:2));
        }
    }
    const double locus[][3]={{3000,.4369,.4041},{6500,.3135,.3237},{10000,.2807,.2884}};
    float lut[BH_THERMAL_SIZE][3];
    bh_thermal_bake(lut);
    CHECK(test_hybrid(lut, 0) == 0);
    CHECK(test_hybrid(lut, 1) == 0);
    CHECK(bh_disk_streaks_ratio(0.) == 1.);
    for (int i = 1; i <= 100; i++)
        CHECK(bh_disk_streaks_ratio(i/100.) > bh_disk_streaks_ratio((i-1)/100.));
    CHECK(bh_disk_streaks_ratio(.6) == 4. && bh_disk_streaks_ratio(1.) == 6.);
    /* Out-of-range amounts clamp to the endpoints: the option schema is
     * 0..1, and the ratio feeds a sqrt in the shader prelude, so a stray
     * value must never go negative or past the 6:1 stop. */
    CHECK(bh_disk_streaks_ratio(-.5) == 1. && bh_disk_streaks_ratio(1.5) == 6.);
    CHECK(bh_disk_streaks_ratio(-1e9) == 1. && bh_disk_streaks_ratio(1e9) == 6.);
    puts("disk streaks ratio rises monotonically from 1:1 to 6:1, clamped outside 0..1");
    for(int i=0;i<3;i++){
        double xyz[3];bh_thermal_xyz(locus[i][0],xyz);
        double sum=xyz[0]+xyz[1]+xyz[2];
        CHECK(fabs(xyz[0]/sum-locus[i][1])<.005 && fabs(xyz[1]/sum-locus[i][2])<.005);
    }
    double last_gain=bh_thermal_exposure(0,lut);
    CHECK(last_gain==BH_THERMAL_MAX_GAIN);
    for(int kelvin=2500;kelvin<=8000;kelvin+=500){
        double gain=bh_thermal_exposure(kelvin,lut),xyz[3],unit[3];
        bh_thermal_xyz(kelvin,xyz);
        bh_thermal_xyz(6500,unit);
        CHECK(gain<=last_gain&&gain>0.&&gain<=BH_THERMAL_MAX_GAIN);
        /* Below 3000 K the LUT's sRGB gamut floor lifts its luma slightly. */
        if(kelvin>=3500)CHECK(gain<last_gain && fabs(gain*xyz[1]/unit[1]-.30)<.008);
        last_gain=gain;
    }
    double nonspinning=bh_thermal_reference(.7,3.,1);
    CHECK(fabs(nonspinning-4550.)<5.);
    CHECK(bh_thermal_reference(.7,bh_disk_edge(.9,1),1)<nonspinning);
    /* Disk-mean exposure: after the gain, the area-weighted disk luminance is
     * the same for every spin and temperature (independent re-integration at
     * a finer step), and the gain falls as the disk gets hotter. */
    {
        const double spins[]={0,.5,.9,.998},temps[]={.55,.72,1.};
        for(int t=0;t<3;t++){
            double last=1e9;
            for(int k=0;k<4;k++){
                double edge=bh_disk_edge(spins[k],1),sum=0,wsum=0;
                float gain=bh_thermal_disk_gain(temps[t],edge,12.,1,lut);
                for(int i=0;i<4000;i++){
                    double r=edge+(i+.5)*(12.-edge)/4000,u=fmin(1,(r-edge)/.7),w=r*u*u*(3-2*u);
                    double rs=r*3/edge,x=sqrt(2*rs),x0=sqrt(6.),a=sqrt(3.),heat=0;
                    if(rs>3){double in=x-x0-.5*a*log(((x-a)/(x+a))*((x0+a)/(x0-a)));heat=pow(fmax(in,0)/(pow(x,5)*(x*x-3))/.0001146,.25);}
                    double kel=6500*fmin(1,heat*temps[t])*sqrt(fmax(1-1/r,.02))*sqrt(1-.5/fmax(r-1,2));
                    double ux=kel*(BH_THERMAL_SIZE-1)/BH_THERMAL_MAX;int j=(int)ux;double y=0;
                    const double wt[]={.2126,.7152,.0722};
                    for(int c=0;c<3;c++)y+=wt[c]*(lut[j][c]+(ux-j)*(lut[j+1][c]-lut[j][c]));
                    sum+=gain*y*w;wsum+=w;
                }
                if(gain<BH_THERMAL_MAX_GAIN)CHECK(fabs(sum/wsum/BH_THERMAL_MEAN_TARGET-1)<.03);
                CHECK(gain>0.f&&gain<=BH_THERMAL_MAX_GAIN);
                (void)last;
            }
        }
        CHECK(bh_thermal_disk_gain(1.,3.,12.,1,lut)<bh_thermal_disk_gain(.6,3.,12.,1,lut));
    }
    /* Face-on left/right symmetry of the transport law: mirror the emitter
     * about the view axis and rebuild the local photon direction and orbital
     * velocity exactly as the shader does. Face-on the two sides must agree to
     * rounding; tilted 60 degrees about the screen x axis they must not (the check can fail). */
    {
        const double tilt[]={0.,1.0471975512};
        double ratio[2]={0,0};
        for(int m=0;m<2;m++){
            double worst=1.;
            for(double r=3.2;r<=12.;r+=.4){
                double u=1/r,b=.5*r;                         /* a bounded impact parameter */
                double nt=fmin(1.,b*u*sqrt(1-u)),dop[2];
                double nrm[3]={0,sin(tilt[m]),cos(tilt[m])};   /* disk normal */
                for(int side=0;side<2;side++){
                    double sg=side?-1.:1.,phi=1.5707963268;
                    double rad[3]={sg*sin(phi),0,cos(phi)},ang[3]={sg*cos(phi),0,-sin(phi)};
                    double back[3],pos[3],vel[3],beta=sqrt(.5/fmax(r-1,2));
                    for(int c=0;c<3;c++){
                        back[c]=-sqrt(fmax(1-nt*nt,0))*rad[c]+nt*(c==1?0.:ang[c]);
                        pos[c]=rad[c];
                    }
                    vel[0]=nrm[1]*pos[2]-nrm[2]*pos[1];
                    vel[1]=nrm[2]*pos[0]-nrm[0]*pos[2];
                    vel[2]=nrm[0]*pos[1]-nrm[1]*pos[0];
                    double vl=sqrt(vel[0]*vel[0]+vel[1]*vel[1]+vel[2]*vel[2]),d=0;
                    for(int c=0;c<3;c++)d+=vel[c]/vl*beta*(-back[c]);
                    dop[side]=sqrt(1-beta*beta)/fmax(1-d,.001);
                }
                double q=dop[0]>dop[1]?dop[0]/dop[1]:dop[1]/dop[0];
                if(q>worst)worst=q;
            }
            ratio[m]=worst;
        }
        CHECK(ratio[0]<1.0000001);
        CHECK(ratio[1]>1.05);
    }
    float phases[BH_SHEAR_BANDS];
    bh_shear_phases(phases,36000.,-2.43,.83);
    for(int i=0;i<BH_SHEAR_BANDS;i++){
        double phase=i*.3/BH_SHEAR_BANDS*-2.43*.83*36000.;
        CHECK(fabs(phases[i])<=pi && fabs(sin(phases[i])-sin(phase))<1.3e-7);
    }
    for(double g=.5;g<=1.5;g+=.5){
        double t=6500*g,idx=t*(BH_THERMAL_SIZE-1)/BH_THERMAL_MAX;
        int j=(int)idx;double rgb[3],xyz[3],ref[3];
        for(int k=0;k<3;k++)rgb[k]=lut[j][k]+(idx-j)*(lut[j+1][k]-lut[j][k]);
        bh_thermal_xyz(t,xyz);bh_thermal_xyz(6500,ref);
        CHECK(fabs((.2126*rgb[0]+.7152*rgb[1]+.0722*rgb[2])*ref[1]/xyz[1]-1)<.005);
        double direct[]={3.2406*xyz[0]-1.5372*xyz[1]-.4986*xyz[2],
                         -.9689*xyz[0]+1.8758*xyz[1]+.0415*xyz[2],
                         .0557*xyz[0]-.2040*xyz[1]+1.057*xyz[2]};
        for(int k=0;k<3;k++)CHECK(fabs(rgb[k]*ref[1]/direct[k]-1)<.006);
        CHECK(fabs(bolometric(t)/bolometric(6500)/pow(g,4)-1)<.01);
    }
    BhtTable table;CHECK(bht_build(&table));
    for(int k=0;k<2;k++){
        double phi=(.5+k)*pi,ref=ring_radius(&table,phi,0),approx=ring_radius(&table,phi,1);
        printf("ring order %d reference %.9f table %.9f error/bc %.8g\n",k,ref,approx,fabs(ref-approx)/BHT_BC);
        CHECK(ref>BHT_BC*1.00001 && ref<8.99 && fabs(ref-approx)/BHT_BC<(k==0?2.6e-6:1.05e-7));
    }
    /* Weak-field round trip between equal endpoint radii. First-order
     * Schwarzschild coordinate time at fixed turning radius. */
    int j=2*BHT_NB-200;
    double b=bht_impact(j),turn=1./table.ends[2*j],R=4*turn;
    double phase=interpolated(table.forward+j*BHT_NS,1-sqrt(1-turn/R));
    float delay[BHT_NS];
    bh_delay_row(delay,table.inverse+j*BHT_NS,b,table.ends[2*j+1]);
    double half=R-turn+log((R-1)/(turn-1))+delay[BHT_NS-1]
               -interpolated(delay,phase/table.ends[2*j+1]);
    double geom=sqrt(R*R-turn*turn);
    double shapiro=acosh(R/turn)+.5*sqrt((R-turn)/(R+turn));
    CHECK(fabs((half-geom)/shapiro-1)<.02);
    double times[2],approx[2];
    for(int k=0;k<2;k++){
        double impact,phi=(.5+k)*pi;
        times[k]=source_delay(phi,&impact);
        approx[k]=atlas_delay(&table,impact,phi);
        CHECK(fabs(approx[k]/times[k]-1)<.001);
    }
    double period=2*pi*sqrt(54.);
    printf("secondary lag %.7f orbit; table %.7f\n",(times[1]-times[0])/period,(approx[1]-approx[0])/period);
    CHECK(fabs((times[1]-times[0])/period-.2184525)<1e-6);
    CHECK(times[1]>times[0] && fabs((approx[1]-approx[0])/(times[1]-times[0])-1)<.002);
    bht_free(&table);
    float gain=1;
    for(int i=0;i<100;i++){
        float next=bh_meter_step(gain,.01,.5);
        CHECK(next>=gain && next<=4);gain=next;
    }
    for(int i=0;i<100;i++){
        float next=bh_meter_step(gain,.95,.5);
        CHECK(next<=gain && next>=.25);gain=next;
    }
    return 0;
}
