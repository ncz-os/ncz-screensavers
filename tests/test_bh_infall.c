/* SPDX-License-Identifier: Apache-2.0 */
#include "bh_beam.h"
#include "bh_infall.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%d: %s\n",__LINE__,#x); exit(1); } } while (0)
static const double pi = 3.14159265358979323846;

static void orbit_tests(void)
{
    const double radii[] = {6, 10, 30};
    for (int j = 0; j < 3; j++) {
        double a = radii[j], e = .24, p = 2*a*(1-e*e);
        BhiBody b = {.active=1};
        bhi_bound(&b, p, e, .1);
        double period = 2*pi*sqrt(2*a*a*a);
        for (int i = 0; i < 1000; i++) {
            bhi_advance(&b, period);
            double dr = bhi_radial_velocity(&b);
            double energy2 = dr*dr + (1-1/b.r)*(1+pow(b.angular/b.r,2));
            CHECK(fabs(sqrt(energy2)-b.energy) < 1e-9);
            BhiBody probe=b;
            probe.phi=probe.proper=0;
            bhi_advance(&probe,1e-4);
            double r=.5*(probe.r+b.r);
            CHECK(fabs(probe.phi/probe.proper*r*r-b.angular) < 1e-9);
        }
    }
    BhiBody isco = {.active=1};
    bhi_bound(&isco, 6, 0, 0);
    bhi_advance(&isco, 1000);
    CHECK(isco.r == 3 && fabs(bhi_radial_velocity(&isco)) < 1e-14);
    CHECK(fabs(remainder(1000/sqrt(54.), 2*pi)-isco.phi) < 1e-10);

    BhiBody plunge = {.active=1, .plunge=1, .r=18, .energy=1.02, .angular=1.87};
    bhi_advance(&plunge, 1000);
    CHECK(!plunge.active && plunge.r < 1.001 && plunge.proper > 0 && plunge.proper < 1000);

    /* Exact Schwarzschild periapsis advance from the Darwin quadrature.
     * First post-Newtonian order is about 4.3% low at a=60 rs, e=.3. */
    double e = .3, p = 120*(1-e*e);
    BhiBody b = {.active=1};
    bhi_bound(&b,p,e,0);
    double exact = -2*pi;
    for (int i = 0; i < 16384; i++)
        exact += 2*pi/16384 / sqrt(1-(6+2*e*cos((i+.5)*2*pi/16384))/p);
    double total = 0;
    while (b.chi >= 0) {
        double old = b.phi;
        bhi_advance(&b,1);
        total += remainder(b.phi-old,2*pi);
    }
    while (b.chi < 0) {
        double old = b.phi;
        bhi_advance(&b,.02);
        total += remainder(b.phi-old,2*pi);
    }
    CHECK(fabs(total-2*pi-exact) < .0001);
    CHECK(fabs(exact-6*pi/p)/(6*pi/p) > .04);
}

static void population_tests(void)
{
    CHECK(bhi_profile(10,"auto") == BHI_STELLAR);
    CHECK(bhi_profile(1e3,"auto") == BHI_INTERMEDIATE);
    CHECK(bhi_profile(1e6,"auto") == BHI_SUPERMASSIVE);
    CHECK(bhi_profile(6.5e9,"auto") == BHI_SUPERMASSIVE);
    CHECK(bhi_profile(21.2,"auto") == BHI_STELLAR);
    CHECK(bhi_profile(1e9,"stellar") == BHI_STELLAR);
    CHECK(bhi_profile(10,"off") == BHI_OFF);

    unsigned mask = bhi_class_mask("all");
    CHECK(bhi_class_mask("stars,comets") == ((1u << BHI_STAR)|(1u << BHI_COMET)));
    double small=1e5, large=0, dim=1e5, bright=0;
    unsigned hues=0;
    for (int profile = 0; profile < BHI_OFF; profile++) {
        int n[BHI_CLASSES]={0};
        unsigned arrivals=0;
        for (uint32_t seed = 1; seed <= 1000; seed++) {
            BhiPopulation pop;
            bhi_init(&pop,seed*0x9e3779b9u,profile,32,mask,1,NULL);
            for (int j = 0; j < pop.cap; j++) {
                const BhiBody *b = &pop.bodies[j];
                n[b->kind]++;
                if (!b->plunge) {
                    double a=b->p/(2*(1-b->e*b->e));
                    CHECK(a >= bhi_profiles[profile].inner-1e-12 && a <= 108);
                    CHECK(a <= bhi_profiles[profile].outer || (a >= 60 && b->kind == BHI_STAR));
                }
                double r=b->color[0],g=b->color[1],bl=b->color[2];
                double max=fmax(r,fmax(g,bl)), delta=max-fmin(r,fmin(g,bl));
                double h=max==r?fmod((g-bl)/delta+6,6):max==g?2+(bl-r)/delta:4+(r-g)/delta;
                hues|=1u<<(unsigned)(4*h);
                small=fmin(small,b->radius);large=fmax(large,b->radius);
                dim=fmin(dim,b->luminosity);bright=fmax(bright,b->luminosity);
            }
            bhi_update(&pop,10);
            arrivals+=pop.arrivals;
            CHECK(pop.cap == 32);
        }
        for (int c = 0; c < BHI_CLASSES; c++)
            CHECK(fabs((double)n[c]/320-bhi_profiles[profile].weight[c]) < 1.5);
        CHECK(fabs((double)arrivals/1000-10) < .5);
    }
    unsigned used=0;
    for (;hues;hues>>=1) used+=hues&1u;
    CHECK(used >= 6 && large/small >= 30 && bright/dim >= 300);

    BhiPopulation a,b;
    bhi_init(&a,892773,BHI_SUPERMASSIVE,200,mask,2,NULL);
    bhi_init(&b,892773,BHI_SUPERMASSIVE,200,mask,2,NULL);
    CHECK(fabs(a.bodies[0].luminosity - 7.5860627254996675) < 1e-12);
    double t[]={.1,.2,12,100};
    CHECK(a.cap == BHI_MAX && b.cap == BHI_MAX);
    for (unsigned i=0;i<sizeof(t)/sizeof(*t);i++) {
        float aa[BHI_MAX][BHI_TEXELS][4],bb[BHI_MAX][BHI_TEXELS][4];
        bhi_update(&a,t[i]);bhi_update(&b,t[i]);
        bhi_pack(&a,aa);bhi_pack(&b,bb);
        CHECK(!memcmp(aa,bb,sizeof aa));
    }
}

static void torus_tests(void)
{
    const double inclinations[] = {0, 20, 44, 46, 50, 55, 60, 70, 85, 90};
    const double opening = pi/4;
    for (int samples = 3; samples <= 8; samples += 5) {
        double previous = 0;
        for (size_t i = 0; i < sizeof inclinations / sizeof *inclinations; i++) {
            double angle = inclinations[i]*pi/180;
            double ray[] = {-sin(angle), 0, -cos(angle)};
            double eye[] = {-8*ray[0], 0, -8*ray[2]};
            double front = bhi_torus_depth(eye,ray,8,opening,1,samples);
            CHECK(front >= previous-1e-12);
            if (inclinations[i] <= 45) CHECK(front == 0);
            if (inclinations[i] == 50) CHECK(front > 0);
            if (inclinations[i] >= 70) CHECK(front > 6);
            CHECK(bhi_torus_depth(eye,ray,1,opening,1,samples) == 0);
            double both = bhi_torus_depth(eye,ray,16,opening,1,samples);
            CHECK(fabs(both-2*front) < 1e-10);
            CHECK(fabs(bhi_torus_depth(eye,ray,8,opening,2,samples)-2*front) < 1e-10);
            previous = front;
        }
        const double miss[] = {8, 6.1, 0}, ray[] = {-1, 0, 0};
        CHECK(bhi_torus_depth(miss,ray,16,opening,1,samples) == 0);
    }
}

static void nucleus_tests(void)
{
    const int star_counts[] = {150, 500, 1500, 1500};
    const int cloud_caps[] = {8, 20, 48, 48};
    for (int tier = 0; tier < 4; tier++) {
        int stars, clouds;
        bhi_nucleus_caps(tier,3,&stars,&clouds);
        CHECK(stars == star_counts[tier] && clouds == cloud_caps[tier]);
        bhi_nucleus_caps(tier,0,&stars,&clouds);
        CHECK(stars == star_counts[tier] && clouds == 0);
    }

    enum { STARS=150, CLOUDS=8 };
    BhiClusterStar a[STARS], b[STARS];
    BhiBody ac[CLOUDS], bc[CLOUDS];
    float x[STARS+CLOUDS][BHI_TEXELS][4], y[STARS+CLOUDS][BHI_TEXELS][4];
    bhi_nucleus_seed(22,a,STARS,ac,CLOUDS,12);
    bhi_nucleus_seed(22,b,STARS,bc,CLOUDS,12);
    bhi_nucleus_pack(a,STARS,ac,CLOUDS,6,6,12,x);
    bhi_nucleus_pack(b,STARS,bc,CLOUDS,6,6,12,y);
    CHECK(!memcmp(x,y,sizeof x));
    bhi_nucleus_seed(23,b,STARS,bc,CLOUDS,12);
    bhi_nucleus_pack(b,STARS,bc,CLOUDS,6,6,12,y);
    CHECK(memcmp(x,y,sizeof x));
    bhi_nucleus_seed(22,b,STARS,bc,CLOUDS,12);
    bhi_nucleus_pack(b,STARS,bc,CLOUDS,0,0,12,y);
    CHECK(memcmp(x[0],y[0],sizeof x[0]));
    CHECK(memcmp(x[CLOUDS],y[CLOUDS],sizeof x[CLOUDS]));
    for (int i = 0; i < CLOUDS; i++) {
        CHECK(ac[i].r > 3);
        if (ac[i].plunge) {
            double radial = 0;
            for (int j = 0; j < 3; j++) radial += x[i][0][j]*x[i][1][j];
            CHECK(radial*ac[i].plunge < 0);
        } else {
            CHECK(ac[i].p > 6+2*ac[i].e && ac[i].proper > 0);
        }
        CHECK(x[i][1][3] == BHI_LINE_CLOUD);
    }
    for (int i = 0; i < STARS; i++) {
        CHECK(fabs(a[i].omega*a[i].omega*pow(a[i].radius,3)-.5) < 1e-12);
        CHECK(x[CLOUDS+i][1][3] == BHI_CLUSTER_STAR);
    }
}

static void beam_tests(void)
{
    float weight[BH_BEAM_RADIUS+1];
    CHECK(bh_beam_kernel(0,weight) == 0 && weight[0] == 1);
    CHECK(bh_beam_kernel(NAN,weight) == 0 && weight[0] == 1);
    CHECK(bh_beam_kernel(INFINITY,weight) == 0 && weight[0] == 1);
    double m87=bh_beam_shadow_uas(6.5e9,16.8);
    double sgra=bh_beam_shadow_uas(4e6,.0079);
    CHECK(fabs(m87-39.78) < .2);
    CHECK(fabs(sgra-51.95) < .2);
    double sigmas[] = {bh_beam_sigma(20,100,m87), bh_beam_sigma(20,100,sgra), 25};
    CHECK(fabs(sigmas[0]-21.35) < .12);
    CHECK(fabs(sigmas[1]-16.36) < .12);
    for (unsigned k=0;k<sizeof(sigmas)/sizeof(*sigmas);k++) {
        double sigma=sigmas[k];
        int n=bh_beam_kernel(sigma,weight);
        double sum=weight[0], variance=0;
        for (int i=1;i<=n;i++) {
            sum+=2*weight[i];
            variance+=2*weight[i]*i*i;
        }
        CHECK(fabs(sum-1.) < 1e-7);
        CHECK(fabs(variance/(sigma*sigma)-1.) < .01);
    }
    CHECK(bh_beam_reflect(-1,17)==0 && bh_beam_reflect(17,17)==16);
}

int main(void)
{
    orbit_tests();
    population_tests();
    beam_tests();
    torus_tests();
    nucleus_tests();
    return 0;
}
