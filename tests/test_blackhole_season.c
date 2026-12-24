/* SPDX-License-Identifier: Apache-2.0 */
#include <assert.h>
#include <stdio.h>

#include "blackhole_opts.h"
#include "blackhole_palette.h"

/* Independent conjunction estimate from the solar and lunar longitudes
 * in Meeus, Astronomical Algorithms, chapters 25 and 47. Sample at three-hour
 * intervals and keep the negative-to-positive crossing at new moon. */
static double lunar_elongation(double ordinal)
{
    const double rad = .017453292519943295;
    double t = (ordinal-730120.5)/36525.;
    double ls = 280.46646+36000.76983*t;
    double lm = 218.3164477+481267.88123421*t;
    double d = rad*(297.8501921+445267.1114034*t);
    double m = rad*(357.5291092+35999.0502909*t);
    double mp = rad*(134.9633964+477198.8675055*t);
    double f = rad*(93.2720950+483202.0175233*t);
    ls += 1.9146*sin(m)+.0200*sin(2*m);
    lm += 6.2888*sin(mp)+1.2740*sin(2*d-mp)+.6583*sin(2*d)
          +.2136*sin(2*mp)-.1851*sin(m)-.1143*sin(2*f)
          +.0588*sin(2*d-2*mp)+.0571*sin(2*d-m-mp)+.0533*sin(2*d+mp);
    return remainder(lm-ls,360.);
}

static int reference_moon(int first, int last, double offset, int latest)
{
    const double step = .125;
    double start = first-offset-step, previous = lunar_elongation(start);
    int observed = 0;
    for (double t = start+step; t <= last+1-offset+step; t += step) {
        double phase = lunar_elongation(t);
        if (previous < 0. && phase >= 0.) {
            double crossing = t-step*phase/(phase-previous);
            int day = (int)floor(crossing+offset-.001);
            if (day >= first && day <= last) {
                if (!latest) return day;
                observed = day;
            }
        }
        previous = phase;
    }
    return observed;
}

static void moving_dates(void)
{
    /* Gregorian Easter and US Thanksgiving: timeanddate.com holiday calendars.
     * Hanukkah evenings: hebcal.com/holidays/chanukah.
     * Lunar New Year: Hong Kong Observatory Gregorian-Lunar conversion tables.
     * Diwali: drikpanchang.com Diwali Puja dates for New Delhi.
     * Each entry is MMDD in the corresponding Gregorian year. */
    static const int known[][5] = {
        {405,1126,1204,217,1108}, {328,1125,1224,206,1029},
        {416,1123,1212,126,1017}, {401,1122,1201,213,1105},
        {421,1128,1220,203,1026}, {413,1127,1209,123,1114},
        {328,1125,1127,211,1102}, {417,1124,1216,131,1023},
        {409,1123,1206,219,1110}, {325,1122,1225,208,1030},
    };
    int max_lunar_error = 0;
    for (int y = 2026; y <= 2035; ++y) {
        int actual[] = {bh_easter_date(y),bh_thanksgiving(y),bh_hanukkah_start(y),
                        bh_lunar_new_year(y),bh_diwali(y)};
        for (int i = 0; i < 5; ++i) {
            int mmdd = known[y-2026][i];
            int day = bh_season_day(y,mmdd/100,mmdd%100);
            int error = abs(actual[i]-day);
            assert(error <= (i >= 3));
            if (i >= 3 && error > max_lunar_error) max_lunar_error = error;
        }
        assert(abs(actual[3]-reference_moon(bh_season_day(y,1,21),
                                            bh_season_day(y,2,20),8./24.,0)) <= 1);
        assert(abs(actual[4]-reference_moon(bh_season_day(y,10,15),
                                            bh_season_day(y,11,15),(5.5-18.)/24.,1)) <= 1);
    }
    printf("30 exact holiday dates, 20 lunar dates within %d day(s).\n", max_lunar_error);
}

static void windows(void)
{
    static const struct { int year, start, finish, palette; } cases[] = {
        {2026,1018,1101,BH_PALETTE_HALLOWEEN}, {2028,1210,102,BH_PALETTE_WINTER},
        {2028,207,214,BH_PALETTE_VALENTINE}, {2028,310,317,BH_PALETTE_STPATRICK},
        {2028,701,704,BH_PALETTE_INDEPENDENCE}, {2028,601,630,BH_PALETTE_PRIDE},
        {2028,121,205,BH_PALETTE_LUNARNEW}, {2026,1105,1111,BH_PALETTE_DIWALI},
        {2026,1121,1128,BH_PALETTE_THANKSGIVING}, {2026,329,406,BH_PALETTE_EASTER},
        {2026,1204,1212,BH_PALETTE_HANUKKAH},
    };
    for (unsigned i = 0; i < sizeof cases/sizeof *cases; ++i) {
        int y = cases[i].year, start = cases[i].start, finish = cases[i].finish;
        int end_year = y+(finish < start);
        int first = bh_season_day(y,start/100,start%100);
        int last = bh_season_day(end_year,finish/100,finish%100);
        int palette = cases[i].palette;
        assert(bh_season_active_day(y,first-1) != palette);
        assert(bh_season_active_day(y,first) == palette);
        assert(bh_season_active_day(end_year,last) == palette);
        assert(bh_season_active_day(end_year,last+1) != palette);
    }
    assert(bh_season_active(2028,2,29) == BH_SEASON_NONE);
    assert(bh_season_day(2028,3,1)-bh_season_parse_date("2028-02-29") == 1);
    assert(!bh_season_parse_date("2027-02-29"));
    assert(!bh_season_parse_date("2026-11-31"));
    assert(!bh_season_parse_date("2026-1-05"));
    assert(!bh_season_parse_date("2026-11-28 "));
    assert(bh_season_active(2032,11,27) == BH_PALETTE_HANUKKAH);
    assert(bh_season_active(2035,12,23) == BH_PALETTE_WINTER);
    assert(bh_season_active(2035,12,24) == BH_PALETTE_CHRISTMAS);
    assert(bh_season_active(2035,12,25) == BH_PALETTE_CHRISTMAS);
    assert(bh_season_active(2035,12,26) == BH_PALETTE_WINTER);
    assert(bh_season_active(2035,12,10) == BH_PALETTE_WINTER);
    assert(bh_season_active(2036,1,2) == BH_PALETTE_WINTER);
    assert(bh_season_active(2036,1,3) == BH_SEASON_NONE);
    printf("%zu holiday windows checked at both endpoints and adjacent days.\n",
           sizeof cases/sizeof *cases);
}

static void selection(void)
{
    ncz_opts options;
    assert(!ncz_opts_init(&options,BH_OPTS,sizeof BH_OPTS/sizeof *BH_OPTS));
    assert(!strcmp(ncz_opts_get(&options,"seasonal"),"off"));
    char *args[] = {"blackhole","--seasonal=off","--palette=stylized"};
    assert(!ncz_opts_apply_argv(&options,3,args,args[0]));
    assert(!strcmp(ncz_opts_get(&options,"seasonal"),"off"));
    assert(ncz_opts_is_set(&options,"palette"));
    char choice[64];
    args[1] = choice;
    for (int id = BH_PALETTE_LILAC; id < BH_PALETTE_COUNT; ++id) {
        const char *name = bh_new_palette(id)->name;
        snprintf(choice,sizeof choice,"--seasonal=%s",name);
        assert(!ncz_opts_apply_argv(&options,2,args,args[0]));
        assert(!strcmp(ncz_opts_get(&options,"seasonal"),name));
    }
    ncz_opts_free(&options);

    int active = BH_SEASON_NONE;
    assert(bh_season_override(getenv("NCZ_BLACKHOLE_DATE"),&active));
    assert(active == BH_PALETTE_HALLOWEEN);
    assert(bh_season_override("2028-02-29",&active) && active == BH_SEASON_NONE);
    assert(!bh_season_override("2029-02-29",&active));

    int count = 0;
    for (uint32_t seed = 0; seed < 2000; ++seed) {
        int in = BH_PALETTE_HALLOWEEN, none = BH_SEASON_NONE, auto_mode = BH_SEASON_AUTO;
        int chosen = bh_season_select(auto_mode,0,in,seed,2);
        assert(chosen == bh_season_select(auto_mode,0,in,seed,2));
        assert(chosen == none || chosen == in);
        count += chosen == in;
        assert(bh_season_select(auto_mode,0,none,seed,2) == none);
        assert(bh_season_select(auto_mode,1,in,seed,2) == none);
        assert(bh_season_select(none,0,in,seed,2) == none);
        assert(bh_season_select(in,1,none,seed,2) == in);
    }
    assert(count >= 900 && count <= 1100);
    printf("Seasonal auto selected %d of 2000 seeds.\n",count);
}

static void transitions(void)
{
    /* The fade gate compares the cycle-selected palette against the previous
     * endpoint. These properties pin that comparison: with no seasonal
     * injection the auto stream is constant, so entry and exit are the only
     * moments it can change; a pinned seasonal palette never injects on a
     * normal (none) cycle. */
    uint32_t seed = 7;
    int none = BH_SEASON_NONE, in = BH_PALETTE_HALLOWEEN, auto_mode = BH_SEASON_AUTO;
    int k0 = bh_season_select(auto_mode,0,none,seed,0);
    for (uint32_t c = 1; c < 64; ++c)
        assert(bh_season_select(auto_mode,0,none,seed,c) == k0);
    /* A pinned seasonal palette returns itself only when it is the active
     * injection, never on a normal cycle. */
    for (uint32_t c = 0; c < 64; ++c)
        assert(bh_season_select(in,0,none,seed,c) == in);
    /* Auto with an active palette is deterministic per cycle index. */
    int both = 0, neither = 0;
    for (uint32_t c = 0; c < 1000; ++c) {
        int a = bh_season_select(auto_mode,0,in,seed,c);
        assert(a == bh_season_select(auto_mode,0,in,seed,c));
        assert(a == none || a == in);
        both += a == in;
        neither += a == none;
    }
    assert(both > 0 && neither > 0);
    printf("Seasonal stream transition invariants hold (%d injected of 1000).\n",
           both);
}

static void cached_gate(void)
{
    /* init_blackhole resolves the launch-day window exactly once from
     * NCZ_BLACKHOLE_DATE (falling back to the wall clock) and caches it in
     * g_b_season_active; bh_today_season() only returns that cache, and
     * bh_uses_new_palettes() gates the seasonal shader branches on it. These
     * invariants pin the cached boundary without a GL context: a valid
     * window date parses to its palette, an inactive date parses to none,
     * and a malformed date rejects. */
    static const struct { const char *date; int palette; } cases[] = {
        {"2026-10-31",BH_PALETTE_HALLOWEEN},
        {"2027-01-01",BH_PALETTE_WINTER},
        {"2026-12-24",BH_PALETTE_CHRISTMAS},
        {"2026-12-25",BH_PALETTE_CHRISTMAS},
        {"2026-12-26",BH_PALETTE_WINTER},
        {"2026-06-15",BH_PALETTE_PRIDE},
        {"2026-08-15",BH_SEASON_NONE},
    };
    for (unsigned i = 0; i < sizeof cases/sizeof *cases; ++i) {
        int active;
        assert(bh_season_override(cases[i].date,&active)
               && active == cases[i].palette);
    }
    assert(!bh_season_override("2026-13-01",&(int){BH_SEASON_NONE}));
    assert(!bh_season_override("2026-1-5",&(int){BH_SEASON_NONE}));
    /* The shader-variant gate is pure in the cached value: active windows
     * compile the seasonal branches, inactive launches omit them. */
    int auto_mode = BH_SEASON_AUTO;
    int injected = 0;
    for (uint32_t c = 0; c < 1000; ++c)
        injected += bh_season_select(auto_mode,0,BH_PALETTE_HALLOWEEN,7,c)
                    != BH_SEASON_NONE;
    assert(injected > 0);
    for (uint32_t c = 0; c < 1000; ++c)
        assert(bh_season_select(auto_mode,0,BH_SEASON_NONE,7,c) == BH_SEASON_NONE);
    printf("Cached seasonal gate: 4 window dates, 2 malformed rejections, "
           "%d injected of 1000 active-stream cycles.\n", injected);
}

static int compare_luma(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x>y)-(x<y);
}

static double stop_luma(const float rgb[4])
{
    return .2126*rgb[0]+.7152*rgb[1]+.0722*rgb[2];
}

static void ramps(void)
{
    enum { RADII = 80, ANGLES = 64, N = RADII*ANGLES };
    double min_mean = 1., max_mean = 0., max_p99 = 0.;
    for (int id = BH_PALETTE_LILAC; id < BH_PALETTE_COUNT; ++id) {
        const BhPalette *p = bh_new_palette(id);
        float data[BH_PALETTE_PARAMS][4];
        bh_palette_uniforms(p,data);
        /* The voxel engine paints its disk with these stops. */
        for (int stop = 0; stop < 5; ++stop) assert(stop_luma(data[stop]) > 0.f);
        assert(data[5][3] > 0.f);
        assert(bh_new_palette_id(p->name) == id);
        if (id == BH_PALETTE_LILAC) {
            assert(p->inner_kelvin == 14000 && p->outer_kelvin == 7000);
            assert(fabs(p->transport-BH_FROST_TRANSPORT) < 1e-6);
        } else if (id != BH_PALETTE_WINTER && id != BH_PALETTE_INDEPENDENCE &&
                   id != BH_PALETTE_PRIDE) {
            for (int stop = 1; stop < 5; ++stop)
                assert(stop_luma(data[stop]) > stop_luma(data[stop-1]));
        }

        double samples[N], sum = 0.;
        for (int i = 0; i < RADII; ++i) {
            double fraction = (i+.5)/RADII, r = 2.5+9.5*fraction;
            double grav = sqrt(1.-1./r), transverse = sqrt(1.-.5/fmax(r-1.,2.));
            for (int j = 0; j < ANGLES; ++j) {
                double angle = j*6.283185307179586/ANGLES;
                double motion = (.30*cos(angle))*(p->inner_kelvin ? 1.2 : 1.);
                double dop = transverse/(1.-fmin(1./3.,fmax(-1./3.,motion)));
                double clump = pow(.5+.5*cos(9.*angle+5.*r),12.);
                double luma = bh_new_palette_luma(p,fraction,dop,grav,clump);
                samples[i*ANGLES+j] = luma;
                sum += luma;
            }
        }
        qsort(samples,N,sizeof *samples,compare_luma);
        double mean = sum/N, p99 = samples[99*N/100];
        assert(mean >= .08 && mean <= .30);
        assert(p99 < .88);
        min_mean = fmin(min_mean,mean);
        max_mean = fmax(max_mean,mean);
        max_p99 = fmax(max_p99,p99);
    }
    printf("Palette luma over %d samples each: mean %.3f to %.3f, max p99 %.3f.\n",
           N,min_mean,max_mean,max_p99);
}

int main(void)
{
    moving_dates();
    windows();
    selection();
    transitions();
    cached_gate();
    ramps();
    puts("Black Hole seasonal windows, dates, selection, transitions and 12 ramps passed.");
    return 0;
}
