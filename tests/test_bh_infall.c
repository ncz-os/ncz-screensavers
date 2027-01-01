/* SPDX-License-Identifier: Apache-2.0 */
#include "bh_beam.h"
#include "bh_infall.h"
#include "blackhole_scenes.h"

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
            bhi_init(&pop,seed*0x9e3779b9u,profile,32,mask,1,NULL,-1.);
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
    bhi_init(&a,892773,BHI_SUPERMASSIVE,200,mask,2,NULL,-1.);
    bhi_init(&b,892773,BHI_SUPERMASSIVE,200,mask,2,NULL,-1.);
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


static void tidal_tests(void)
{
    const double masses[] = {10., 1e3, 1e6, 4e6, 6.5e9, 4e10};
    const double ratios[] = {50751., 2355.7, 23.557, 9.349, .0676, .02014};
    const int regimes[] = {BHI_STELLAR, BHI_INTERMEDIATE, BHI_SUPERMASSIVE,
                          BHI_SUPERMASSIVE, BH_TIDAL_CAPTURE, BH_TIDAL_CAPTURE};
    for (unsigned i = 0; i < sizeof masses / sizeof *masses; i++) {
        double ratio = tidal_radius_ratio(masses[i], 1., 1.);
        CHECK(fabs(ratio / ratios[i] - 1.) < .002);
        CHECK(tidal_regime(bhi_profile(masses[i], "auto"), ratio) == regimes[i]);
    }
    CHECK(bhi_profile(99.999, "auto") == BHI_STELLAR);
    CHECK(bhi_profile(100., "auto") == BHI_INTERMEDIATE);
    CHECK(bhi_profile(99999., "auto") == BHI_INTERMEDIATE);
    CHECK(bhi_profile(1e5, "auto") == BHI_SUPERMASSIVE);
    double hills = pow(tidal_radius_ratio(1., 1., 1.), 1.5);
    CHECK(tidal_radius_ratio(hills * .999, 1., 1.) > 1.);
    /* The disruption limit is the capture orbit at 2 r_s, not the horizon. */
    double limit = hills / pow(BH_TIDAL_CAPTURE_RS, 1.5);
    CHECK(limit > 3.5e7 && limit < 4.5e7);
    CHECK(!bh_tde_swallows(limit * .999) && bh_tde_swallows(limit * 1.001));
    CHECK(tidal_regime(BHI_SUPERMASSIVE, 1.5) == BH_TIDAL_CAPTURE);
    CHECK(tidal_regime(BHI_SUPERMASSIVE, 2.1) == BHI_SUPERMASSIVE);
    CHECK(tidal_radius_ratio(hills * 1.001, 1., 1.) < 1.);
    /* The tidal radius reaches the horizon at about 1.1e8 solar masses. */
    CHECK(hills > 1.0e8 && hills < 1.3e8);
    CHECK(!bh_tde_swallows(1e5) && !bh_tde_swallows(4.297e6) && !bh_tde_swallows(1e7));
    CHECK(bh_tde_swallows(6.5e9) && bh_tde_swallows(6.6e10) && !bh_tde_swallows(0.));
    CHECK(tidal_regime(BHI_SUPERMASSIVE, 1.) == BH_TIDAL_CAPTURE);
    CHECK(debris_count(BH_TIDAL_CAPTURE, 5., 1., 48) == 0);
    CHECK(debris_count(BHI_STELLAR, 1., 1., 48) >
          debris_count(BHI_INTERMEDIATE, 1., 1., 48));
    CHECK(tidal_fraction(.59) < .2 && tidal_fraction(1.) == 1.);
    for (int cap = 0; cap <= 48; cap++)
        for (int regime = BHI_STELLAR; regime <= BH_TIDAL_CAPTURE; regime++)
            for (int beta = 0; beta < 20; beta++)
                CHECK(debris_count(regime, beta * .1, 1.5, cap) <= cap);
    CHECK(tidal_debris_cap(0, 48) == 8 && tidal_debris_cap(1, 48) == 24);
    CHECK(tidal_debris_cap(2, 48) == 48 && tidal_debris_cap(3, 48) == 48);
    CHECK(tidal_debris_cap(3, 8) == 8);
    double last = 1.;
    for (int i = 1; i <= 100; i++) {
        double stretch = stretch_factor(8., 1., 5. / i, 1.);
        double across = tidal_transverse(stretch);
        CHECK(stretch >= last && stretch <= 12.);
        CHECK(fabs(stretch * across * across - 1.) < 1e-12);
        CHECK(stretch_factor(16., 1., 5. / i, 1.) >= stretch);
        last = stretch;
    }
    CHECK(last == 12.);
    CHECK(stretch_factor(2., 1., 1., 1.5) == 2.5);
    CHECK(flare_envelope(0.) == 0. && flare_envelope(.5) < flare_envelope(1.));
    CHECK(fabs(flare_envelope(8.) / flare_envelope(2.) - pow(4., -5. / 3.)) < 1e-12);

    BhiPopulation pop;
    float old[BHI_MAX][BHI_TEXELS][4] = {0}, frame[BHI_MAX][BHI_TEXELS][4] = {0};
    float debris[BH_TIDAL_DEBRIS_MAX][BHI_TEXELS][4];
    bhi_init(&pop, 42, BHI_SUPERMASSIVE, BHI_MAX, bhi_class_mask("all"), 1., NULL, -1.);
    bhi_pack(&pop, old);
    CHECK(bhi_pack_tidal(&pop, 10., 0., 48, frame, debris) == 0);
    CHECK(memcmp(old, frame, sizeof old) == 0);
    CHECK(bhi_pack_tidal(&pop, 10., 1., 8, frame, debris) == 8);
    CHECK(bhi_pack_tidal(&pop, 6.5e9, 1., 48, frame, debris) == 0);

    BhSceneCfg cfg = {.scene=BH_SC_TDE, .seed=42};
    BhSceneFrame legacy, capture, disruption;
    bh_scene_frame(&cfg, 14., &legacy);
    cfg.tidal_ratio = tidal_radius_ratio(6.5e9, 1., 1.);
    cfg.tidal_regime = BH_TIDAL_CAPTURE;
    bh_scene_frame(&cfg, 14., &capture);
    CHECK(memcmp(&legacy, &capture, sizeof legacy) == 0);
    cfg.tidal_strength = 1.;
    bh_scene_frame(&cfg, 14., &capture);
    CHECK(capture.tde[3] == 0. && capture.tidal[1] == 0. && capture.tde3[1] <= .06);
    cfg.tidal_ratio = tidal_radius_ratio(4e6, 1., 1.);
    cfg.tidal_regime = BHI_SUPERMASSIVE;
    bh_scene_frame(&cfg, 14., &disruption);
    CHECK(disruption.tidal[1] == 1. && disruption.tde3[1] > capture.tde3[1]);
    puts("Tidal ratios, regimes, stretch, volume, debris, fallback and off parity passed");
    printf("Tidal acceptance: Hills mass %.0f Msun, max stretch %.0fx, tier caps %d/%d/%d/%d, capture debris %d\n",
           hills, last, tidal_debris_cap(0, 48), tidal_debris_cap(1, 48),
           tidal_debris_cap(2, 48), tidal_debris_cap(3, 48),
           debris_count(BH_TIDAL_CAPTURE, 5., 1., 48));
}

void bhl_run(uint32_t seed, int profile, int cap, unsigned mask, double rate,
             const double *class_roll, double time, double mass, double strength, int tcap,
             float pack[BHI_MAX][BHI_TEXELS][4], float tidal[BHI_MAX][BHI_TEXELS][4],
             float debris[][BHI_TEXELS][4], int *debris_count_out);

static void scale_tests(void)
{
    /* Monotone non-increasing in mass and bounded over the whole range (and beyond). */
    double last = bhi_body_scale(1e-6);
    for (double m = 1e-6; m <= 1e12; m *= 1.02) {
        double s = bhi_body_scale(m);
        CHECK(s <= last);
        CHECK(s >= .27 && s <= 1.61);
        last = s;
    }
    CHECK(bhi_body_scale(5.) >= 1.59 && bhi_body_scale(5.) <= 1.61);
    CHECK(bhi_body_scale(20.) >= 1.5 && bhi_body_scale(20.) <= 1.61);
    CHECK(bhi_body_scale(1e4) == 1.0 && bhi_body_scale(1e5) == 1.0 && bhi_body_scale(3e4) == 1.0);
    CHECK(fabs(bhi_body_scale(1e10) - .35) < 1e-9);
    CHECK(fabs(bhi_body_scale(1e11) - .28) < 1e-9);
    /* Continuous across the tier boundaries 100 and 1e5: tiny steps give tiny changes. */
    CHECK(fabs(bhi_body_scale(100. * 1.000001) - bhi_body_scale(100. / 1.000001)) < 1e-5);
    CHECK(fabs(bhi_body_scale(1e5 * 1.000001) - bhi_body_scale(1e5 / 1.000001)) < 1e-5);
    CHECK(fabs(bhi_body_scale(100.1) - bhi_body_scale(99.9)) < 1e-3);
    /* Sentinels: negative (and NaN) is exactly 1.0; 0 is the 1e9 default. */
    CHECK(bhi_body_scale(-1.) == 1.0 && bhi_body_scale(-1e30) == 1.0 && bhi_body_scale(NAN) == 1.0);
    CHECK(bhi_body_scale(0.) == bhi_body_scale(1e9));
    CHECK(bhi_body_scale(0.) > 0.);

    /* Caps: non-decreasing in mass, within [tier cap, BHI_MAX]. */
    static const int tiers[] = {0, 3, 12, 24, 48, 64, 200};
    for (unsigned t = 0; t < sizeof tiers / sizeof *tiers; t++) {
        int tier = tiers[t], floor_cap = tier > BHI_MAX ? BHI_MAX : tier, c = bhi_body_cap(tier, 5.);
        CHECK(c == floor_cap);
        for (double m = 5.; m <= 1e11; m *= 1.02) {
            int cc = bhi_body_cap(tier, m);
            CHECK(cc >= c && cc >= floor_cap && cc <= BHI_MAX);
            c = cc;
        }
        CHECK(bhi_body_cap(tier, 1e11) == BHI_MAX || tier == 0);
        CHECK(bhi_body_cap(tier, -1.) == floor_cap);
        CHECK(bhi_body_cap(tier, 0.) == bhi_body_cap(tier, 1e9));
    }

    /* Tidal stretch: exactly legacy for body_scale <= 0, capped otherwise. */
    CHECK(tidal_stretch(0.) == 1. && tidal_stretch(-1.) == 1.);
    CHECK(fabs(tidal_stretch(.28) - BH_TIDAL_STRETCH_MAX) < 1e-12);
    CHECK(fabs(tidal_stretch(1.6) - .625) < 1e-12);
    CHECK(debris_count_scaled(BHI_STELLAR, 1., 1., 48, 0.) == debris_count(BHI_STELLAR, 1., 1., 48));
    CHECK(debris_count_scaled(BHI_STELLAR, 1., 1., 48, 1.6) == debris_count(BHI_STELLAR, 1., 1., 48));
    CHECK(debris_count_scaled(BHI_STELLAR, 1., 1., 48, .28) <= 48);
    /* A very small positive scale clamps to the cap; it never overflows the count. */
    CHECK(debris_count_scaled(BHI_STELLAR, 1., 1., 48, 1e-300) == 48);
    CHECK(debris_count_scaled(BHI_STELLAR, 1., 1., 48, 1e-12) == 48);

    /* scale-bodies=off (mass -1) reproduces the frozen pre-change code bit for bit:
     * every packed body, every tidal row and every debris sprite. */
    static const struct { uint32_t seed; int profile, cap, tcap; double time, mass, strength; } cases[] = {
        {42, BHI_STELLAR, 32, 24, 3., 10., 1.},
        {7, BHI_STELLAR, 64, 64, 40., 10., 1.5},
        {99, BHI_INTERMEDIATE, 48, 48, 17., 1e3, 1.},
        {123, BHI_INTERMEDIATE, 20, 24, 60., 5e4, 0.},
        {892773, BHI_SUPERMASSIVE, 64, 64, 12., 4.3e6, 1.},
        {5, BHI_SUPERMASSIVE, 39, 48, 100., 6.5e9, 1.5},
        {1, BHI_SUPERMASSIVE, 64, 8, .2, 1e11, 1.},
    };
    static const double roll[BHI_CLASSES] = {1.2, .7, 1.5, .3, 2.};
    unsigned all = bhi_class_mask("all");
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++)
        for (int use_roll = 0; use_roll < 2; use_roll++) {
            static float lp[BHI_MAX][BHI_TEXELS][4], lt[BHI_MAX][BHI_TEXELS][4];
            static float np[BHI_MAX][BHI_TEXELS][4], nt[BHI_MAX][BHI_TEXELS][4];
            static float ld[BH_TIDAL_DEBRIS_MAX][BHI_TEXELS][4], nd[BH_TIDAL_DEBRIS_MAX][BHI_TEXELS][4];
            memset(lp, 0, sizeof lp); memset(lt, 0, sizeof lt); memset(ld, 0, sizeof ld);
            memset(np, 0, sizeof np); memset(nt, 0, sizeof nt); memset(nd, 0, sizeof nd);
            int lcount = -1;
            bhl_run(cases[i].seed, cases[i].profile, cases[i].cap, all, 1.5, use_roll ? roll : NULL,
                    cases[i].time, cases[i].mass, cases[i].strength, cases[i].tcap, lp, lt, ld, &lcount);
            BhiPopulation pop;
            bhi_init(&pop, cases[i].seed, cases[i].profile, cases[i].cap, all, 1.5, use_roll ? roll : NULL, -1.);
            bhi_update(&pop, cases[i].time);
            bhi_pack(&pop, np);
            int ncount = bhi_pack_tidal(&pop, cases[i].mass, cases[i].strength, cases[i].tcap, nt, nd);
            CHECK(pop.body_scale == 1.0);
            CHECK(ncount == lcount);
            CHECK(memcmp(lp, np, sizeof lp) == 0);
            CHECK(memcmp(lt, nt, sizeof lt) == 0);
            CHECK(memcmp(ld, nd, sizeof ld) == 0);
        }
    /* The parity cases must actually exercise tidal debris, or the debris check is vacuous. */
    {
        float t[BHI_MAX][BHI_TEXELS][4], d[BH_TIDAL_DEBRIS_MAX][BHI_TEXELS][4];
        int total = 0;
        for (uint32_t seed = 1; seed <= 200; seed++) {
            BhiPopulation pop;
            bhi_init(&pop, seed, BHI_STELLAR, 48, all, 1., NULL, -1.);
            bhi_update(&pop, 30.);
            total += bhi_pack_tidal(&pop, 10., 1.5, 48, t, d);
        }
        CHECK(total > 0);
    }

    /* Auto scaling does something and scales sizes by body_scale; the RNG stream is the
     * same, so the uniform draws behind each body are identical. */
    for (int mi = 0; mi < 5; mi++) {
        static const double masses[] = {10., 1e3, 1e6, 4.3e6, 6.5e9};
        BhiPopulation off, scaled;
        bhi_init(&off, 42, BHI_STELLAR, BHI_MAX, all, 1., NULL, -1.);
        bhi_init(&scaled, 42, BHI_STELLAR, BHI_MAX, all, 1., NULL, masses[mi]);
        CHECK(fabs(scaled.body_scale - bhi_body_scale(masses[mi])) < 1e-15 && scaled.mass == masses[mi]);
        CHECK(scaled.cap == off.cap);
        for (int i = 0; i < off.cap; i++) {
            CHECK(scaled.bodies[i].kind == off.bodies[i].kind);
            CHECK(scaled.bodies[i].r == off.bodies[i].r);
            if (off.bodies[i].kind != BHI_STREAM) /* streams clamp their radius to >= 5 */
                CHECK(fabs(scaled.bodies[i].radius - off.bodies[i].radius * scaled.body_scale) <= 1e-12 * off.bodies[i].radius);
        }
    }
    BhiPopulation zero;
    bhi_init(&zero, 42, BHI_STELLAR, BHI_MAX, all, 1., NULL, 0.);
    CHECK(zero.body_scale == bhi_body_scale(1e9));
    bhi_set_scale(&zero, -1.);
    CHECK(zero.body_scale == 1.0 && zero.mass == -1.);
    puts("Body scale function, caps and off-parity passed");
}

/* Review 2026-12-03 regressions: mass scaling must size the victim on every
 * axis (strain deforms it, scaling does not), the TDE sprites must follow the
 * packer's scaled count and radius, and NaN mass must equal the off sentinel. */
static void review_regression_tests(void)
{
    /* 4: with a 10 Msun hole the pre-strain victim is a sphere. */
    double hole = 10., bs = bhi_body_scale(hole);
    CHECK(bs > 1.5);
    BhSceneCfg on = {.scene=BH_SC_TDE, .seed=42, .tidal_strength=1., .body_scale=bs};
    on.tidal_ratio = tidal_radius_ratio(hole, 1., 1.);
    on.tidal_regime = tidal_regime(BHI_STELLAR, on.tidal_ratio);
    BhSceneCfg off = on;
    off.body_scale = 0.;
    int pre = 0, strained = 0;
    for (double t = 0.; t < 400.; t += .25) {
        BhSceneFrame a, b;
        bh_scene_frame(&on, t, &a);
        bh_scene_frame(&off, t, &b);
        if (a.tidal[0] <= 0.) continue;
        /* axis ratio longitudinal / transverse is the strain alone, scaled or not */
        CHECK(fabs(a.tde3[0] / a.tidal[3] - b.tde3[0] / b.tidal[3]) < 1e-5 * (b.tde3[0] / b.tidal[3]));
        if (a.tde3[0] == 1.f) {
            pre++;
            CHECK(a.tidal[3] == 1.f);
            CHECK(a.tde3[0] / a.tidal[3] == 1.f);
        } else strained++;
        /* mass scaling sets the radius on every axis */
        if (b.tde[3] > 0.) CHECK(fabs(a.tde[3] / b.tde[3] - bs) < 1e-5 * bs);
        else CHECK(a.tde[3] == 0.f);
    }
    CHECK(pre > 0 && strained > 0);

    /* 5: the TDE sprites follow the same count and radius as the packer. */
    BhSceneCfg tde = {.scene=BH_SC_TDE, .seed=42, .tidal_strength=1.};
    tde.tidal_ratio = tidal_radius_ratio(1e6, 1., 1.);
    tde.tidal_regime = tidal_regime(BHI_INTERMEDIATE, tde.tidal_ratio);
    double bs6 = bhi_body_scale(1e6);
    tde.body_scale = bs6;
    BhSceneFrame fr;
    bh_scene_frame(&tde, 40., &fr);
    CHECK(fr.tde2[0] > -1.5 && fr.tde2[1] > 0.);
    static float rows_on[BH_TIDAL_DEBRIS_MAX][BHI_TEXELS][4], rows_off[BH_TIDAL_DEBRIS_MAX][BHI_TEXELS][4];
    int n_on = bh_tde_debris_rows(&fr, tde.tidal_regime, 1., bs6, 48, rows_on);
    int n_off = bh_tde_debris_rows(&fr, tde.tidal_regime, 1., 0., 48, rows_off);
    CHECK(n_off == debris_count(tde.tidal_regime, fr.tidal_beta, 1., 48));
    CHECK(n_on == debris_count_scaled(tde.tidal_regime, fr.tidal_beta, 1., 48, bs6));
    CHECK(n_on > 0 && n_off > 0);
    for (int i = 0; i < n_off; i++) {
        double u = (i / 2 + .5) / ((n_off + 1) / 2);
        CHECK(rows_off[i][0][3] == (float)(1.5 + 2. * (1. - u)));  /* legacy radius exactly */
    }
    for (int i = 0; i < n_on; i++) {
        double u = (i / 2 + .5) / ((n_on + 1) / 2);
        CHECK(rows_on[i][0][3] == (float)tidal_sprite_radius(u, bs6));
    }
    /* a light hole sheds fewer-but-larger clumps than the legacy count's radius */
    CHECK(tidal_sprite_radius(0., 1.6) > tidal_sprite_radius(0., 0.) && tidal_sprite_radius(0., .28) < tidal_sprite_radius(0., 0.));
    CHECK(tidal_sprite_radius(.3, 0.) == tidal_sprite_radius(.3, -1.) && tidal_sprite_radius(.3, NAN) == tidal_sprite_radius(.3, 0.));

    /* 6: NaN mass is the off sentinel everywhere, so both packs agree. */
    BhiPopulation pn, pm;
    float dn[BHI_MAX][BHI_TEXELS][4], dm[BHI_MAX][BHI_TEXELS][4];
    float xn[BH_TIDAL_DEBRIS_MAX][BHI_TEXELS][4], xm[BH_TIDAL_DEBRIS_MAX][BHI_TEXELS][4];
    memset(xn, 0, sizeof xn); memset(xm, 0, sizeof xm);
    memset(dn, 0, sizeof dn); memset(dm, 0, sizeof dm);
    bhi_init(&pn, 42, BHI_STELLAR, 32, bhi_class_mask("all"), 1., NULL, NAN);
    bhi_init(&pm, 42, BHI_STELLAR, 32, bhi_class_mask("all"), 1., NULL, -1.);
    CHECK(pn.mass == -1. && pm.mass == -1. && pn.body_scale == pm.body_scale);
    bhi_update(&pn, 3.); bhi_update(&pm, 3.);
    int cn = bhi_pack_tidal(&pn, 10., 1., 48, dn, xn);
    int cm = bhi_pack_tidal(&pm, 10., 1., 48, dm, xm);
    CHECK(cn == cm && cn > 0);
    CHECK(memcmp(dn, dm, sizeof dn) == 0);
    CHECK(memcmp(xn, xm, sizeof xn) == 0);
    bhi_set_scale(&pn, 10.);
    bhi_set_scale(&pn, NAN);
    CHECK(pn.mass == -1.);
    puts("Review regressions (victim axes, TDE sprites, NaN mass) passed");
}

int main(void)
{
    orbit_tests();
    population_tests();
    beam_tests();
    torus_tests();
    nucleus_tests();
    tidal_tests();
    scale_tests();
    review_regression_tests();
    return 0;
}
