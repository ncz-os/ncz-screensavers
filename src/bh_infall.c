/* SPDX-License-Identifier: Apache-2.0 */
#include "bh_infall.h"
#include "blackhole_tidal.h"
#include <math.h>
#include <string.h>

static const double tau = 6.2831853071795864769;
static const char *const classes[] = {"stars", "clouds", "debris", "comets", "streams"};

const BhiProfile bhi_profiles[3] = {
    {"stellar", {8, 49, 33, 8, 2}, {12, 16, 22, 28}, 5, 36, .06, .19, .90, 1.1, {0x0f, 0x70, 0x8a, 0x81, 0x03}},
    {"intermediate", {76, 4, 10, 3, 7}, {12, 24, 48, 64}, 6, 50, .16, .08, .77, .9, {0x0d, 0x70, 0x8a, 0x81, 0x03}},
    {"supermassive", {49, 19, 18, 5, 9}, {12, 24, 48, 64}, 5, 58, .23, .16, 1, 1, {0x0f, 0x70, 0x8a, 0x81, 0x23}},
};

int bhi_profile(double mass, const char *override)
{
    for (int i = 0; i < BHI_OFF; i++)
        if (!strcmp(override, bhi_profiles[i].name)) return i;
    if (!strcmp(override, "off")) return BHI_OFF;
    if (mass <= 0) return BHI_SUPERMASSIVE;
    return mass < 100 ? BHI_STELLAR : mass < 1e5 ? BHI_INTERMEDIATE : BHI_SUPERMASSIVE;
}

static double smooth(double x)
{
    x = fmax(0, fmin(1, x));
    return x*x*(3-2*x);
}

/* Named log-mass anchors for the continuous body scale (see bhi_body_scale).
 * Numeric literals only: strict C11 forbids a function call in a static initializer. */
#define BHI_LM_MIN  0.69897000433601886 /* log10(5), 5 Msun */
#define BHI_LM_MID1 4.0                 /* 1e4 Msun */
#define BHI_LM_MID2 5.0                 /* 1e5 Msun */
#define BHI_LM_HIGH 10.0                /* 1e10 Msun */
#define BHI_LM_MAX  11.0                /* 1e11 Msun */

/* Continuous body-size scale, smooth in log10(mass) with documented anchors:
 *   ~1.6x near 5..20 Msun (light holes: large clumpy bodies)
 *   ~1.0x near 1e4..1e5 Msun (intermediate: the legacy size)
 *   ~0.35x at 1e10 Msun, falling to ~0.28x at 1e11 Msun (supermassive: fine specks)
 * The curve is flat near each anchor (smoothstep) so there are no steps or slope breaks
 * at the tier boundaries (100 Msun, 1e5 Msun). Negative mass is the sentinel for
 * scale-bodies=off and returns 1.0 exactly (legacy behaviour). mass == 0 is the
 * supermassive default (1e9 Msun). */
double bhi_body_scale(double mass)
{
    if (!(mass >= 0)) return 1.0;  /* scale-bodies=off sentinel (negative; NaN is treated alike) */
    if (mass == 0) mass = 1e9; /* supermassive default */
    double lm = fmax(BHI_LM_MIN, fmin(BHI_LM_MAX, log10(mass)));
    double s;
    if (lm <= BHI_LM_MID1)
        s = 1.6 - 0.6 * smooth((lm - BHI_LM_MIN) / (BHI_LM_MID1 - BHI_LM_MIN));
    else if (lm <= BHI_LM_MID2)
        s = 1.0;
    else if (lm <= BHI_LM_HIGH)
        s = 1.0 - 0.65 * smooth((lm - BHI_LM_MID2) / (BHI_LM_HIGH - BHI_LM_MID2));
    else
        s = 0.35 - 0.07 * smooth((lm - BHI_LM_HIGH) / (BHI_LM_MAX - BHI_LM_HIGH));
    return s;
}

/* Mass-scaled body cap: more bodies on heavier holes, within BHI_MAX.
 * Negative mass is the sentinel for scale-bodies=off: the tier cap is returned
 * unchanged. mass == 0 is the supermassive default (1e9 Msun). At 5..20 Msun the
 * tier cap is kept; near 1e9 and above the full BHI_MAX applies to every tier. */
int bhi_body_cap(int tier_cap, double mass)
{
    tier_cap = (int)fmax(0, fmin(BHI_MAX, tier_cap));
    if (!(mass >= 0)) return tier_cap;  /* scale-bodies=off: legacy tier cap */
    if (mass == 0) mass = 1e9;
    double lm = fmax(BHI_LM_MIN, fmin(BHI_LM_MAX, log10(mass)));
    int cap = (int)(tier_cap + (BHI_MAX - tier_cap) * smooth((lm - BHI_LM_MIN) / (BHI_LM_MAX - BHI_LM_MIN)));
    return (int)fmin(BHI_MAX, fmax(tier_cap, cap));
}

unsigned bhi_class_mask(const char *list)
{
    unsigned mask = 0;
    while (*list) {
        size_t n = strcspn(list, ",");
        if (n == 3 && !strncmp(list, "all", n)) return (1u << BHI_CLASSES) - 1;
        for (int i = 0; i < BHI_CLASSES; i++)
            if (strlen(classes[i]) == n && !strncmp(classes[i], list, n)) mask |= 1u << i;
        list += n;
        if (*list) list++;
    }
    return mask;
}

static double uniform(BhiPopulation *pop)
{
    uint32_t x = pop->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    pop->rng = x;
    return ((double)x + .5) / 4294967296.;
}

/* Darwin's anomaly parameterizes both radial turning points exactly.
 * p is in units of M, r and the integration clock are in units of 2M. */
void bhi_bound(BhiBody *b, double p, double e, double chi)
{
    b->p = p;
    b->e = e;
    b->chi = chi;
    b->r = .5 * p / (1 + e * cos(chi));
    b->energy = sqrt(((p - 2) * (p - 2) - 4 * e * e) / (p * (p - 3 - e * e)));
    b->angular = .5 * p / sqrt(p - 3 - e * e);
}

static double anomaly_rate(const BhiBody *b, double chi)
{
    double r = .5 * b->p / (1 + b->e * cos(chi));
    return b->angular / (r * r) * (1 - 1 / r) / b->energy *
           sqrt(fmax(0, (b->p - 6 - 2 * b->e * cos(chi)) / b->p));
}

double bhi_radial_velocity(const BhiBody *b)
{
    double r = b->r, f = 1 - 1 / r;
    if (b->plunge)
        return -b->plunge*sqrt(fmax(0, b->energy * b->energy - f * (1 + b->angular * b->angular / (r * r))));
    return .5 * b->p * b->e * sin(b->chi) / pow(1 + b->e * cos(b->chi), 2) *
           anomaly_rate(b, b->chi) * b->energy / f;
}

typedef struct { double q, phi, proper; } Rate;

static Rate rate(const BhiBody *b, double q)
{
    double r = b->plunge ? q : .5 * b->p / (1 + b->e * cos(q));
    double clock = (1 - 1 / r) / b->energy;
    double dq = b->plunge ?
        -b->plunge * clock * sqrt(fmax(0, b->energy * b->energy -
                           (1 - 1 / r) * (1 + pow(b->angular / r, 2)))) :
        anomaly_rate(b, q);
    return (Rate){dq, clock * b->angular / (r * r), clock};
}

void bhi_advance(BhiBody *b, double coordinate_time)
{
    double q = b->plunge ? b->r : b->chi;
    while (coordinate_time > 0 && b->active) {
        Rate a = rate(b, q);
        double limit = b->plunge ? .03 * fmax(q - 1, .001) / fmax(fabs(a.q), 1e-8)
                                 : .035 / fmax(a.phi, 1e-8);
        double h = fmin(coordinate_time, limit);
        Rate c = rate(b, q + .5*h*a.q);
        Rate d = rate(b, q + .5*h*c.q);
        Rate e = rate(b, q + h*d.q);
        q += h*(a.q + 2*c.q + 2*d.q + e.q)/6;
        b->phi += h*(a.phi + 2*c.phi + 2*d.phi + e.phi)/6;
        b->proper += h*(a.proper + 2*c.proper + 2*d.proper + e.proper)/6;
        coordinate_time -= h;
        if (b->plunge > 0 && q < 1.001) b->active = 0;
    }
    b->phi = remainder(b->phi, tau);
    if (b->plunge) b->r = q;
    else {
        b->chi = remainder(q, tau);
        b->r = .5 * b->p / (1 + b->e * cos(q));
    }
}

static int choose_class(BhiPopulation *pop)
{
    double sum = 0;
    for (int i = 0; i < BHI_CLASSES; i++)
        if (pop->classes & (1u << i)) sum += pop->weight[i];
    double x = sum * uniform(pop);
    for (int i = 0; i < BHI_CLASSES; i++)
        if (pop->classes & (1u << i)) {
            x -= pop->weight[i];
            if (x < 0) return i;
        }
    return BHI_STAR;
}

static void spawn(BhiPopulation *pop, BhiBody *b, int initial)
{
    static const float colors[][3] = {
        {.36,.64,1}, {1,.83,.56}, {1,.42,.12}, {.60,.23,.055},
        {1,.075,.16}, {.055,1,.70}, {.95,.12,1}, {.12,.72,1}
    };
    const BhiProfile *profile = &bhi_profiles[pop->profile];
    *b = (BhiBody){.active=1, .birth=pop->time, .expiry=pop->time+80+100*uniform(pop)};
    b->kind = choose_class(pop);
    if (initial) b->birth -= 3;
    unsigned mask = profile->colors[b->kind], choices[8], count = 0;
    for (unsigned i = 0; i < 8; i++) if (mask & (1u << i)) choices[count++] = i;
    unsigned color = choices[(unsigned)(count * uniform(pop))];
    b->temperature = 2400 + 16000 * uniform(pop);
    {
        /* The colour of a glowing body is that of its temperature, as for a star: red through
         * yellow-white to blue-white. A quarter of the class colour stays as a hint of what it is.
         * The picks used to come straight from the table: pink, cyan, violet and green orbs. */
        double t = b->temperature / 100.0, bb[3];
        bb[0] = t <= 66 ? 1.0 : fmin(1.0, fmax(0.0, 1.292936186 * pow(t - 60, -0.1332047592)));
        bb[1] = t <= 66 ? fmin(1.0, fmax(0.0, 0.3900815788 * log(t) - 0.6318414438))
                        : fmin(1.0, fmax(0.0, 1.129890861 * pow(t - 60, -0.0755148492)));
        bb[2] = t >= 66 ? 1.0 : t <= 19 ? 0.0 : fmin(1.0, fmax(0.0, 0.5432067892 * log(t - 10) - 1.196254089));
        /* Softer than before (was .83 to 1). Still one draw per channel, so a body consumes the
         * same number of random values as it did and the stream does not drift; the temperature is
         * now drawn before the three channel draws, so which value lands on which channel differs
         * from the old order (colours changed anyway, by design). */
        for (int j = 0; j < 3; j++)
            b->color[j] = (float)((.75 * bb[j] + .25 * colors[color][j]) * (.55 + .12 * uniform(pop)));
    }
    b->radius = profile->size * pop->body_scale * exp(log(60.) * pow(uniform(pop), 3.4));
    if (b->kind == BHI_STREAM) b->radius = fmax(b->radius, 5.);
    double u1 = uniform(pop);
    double u2 = uniform(pop);
    double normal = sqrt(-2 * log(u1)) * cos(tau * u2);
    b->luminosity = profile->luminosity * pop->body_scale * exp(fmax(-4.5, fmin(4.5, 2.1 * normal))) * .35;
    b->flicker = tau * uniform(pop);
    double node = tau * uniform(pop), inc = 2 * uniform(pop) - 1;
    double a = cos(node), s = sin(node), h = sqrt(1 - inc * inc);
    b->plane[0][0] = a; b->plane[0][1] = s;
    b->plane[1][0] = -s*inc; b->plane[1][1] = a*inc; b->plane[1][2] = h;
    b->phi = tau * uniform(pop);
    b->plunge = b->kind == BHI_STREAM || b->kind == BHI_COMET ||
                uniform(pop) < profile->plunge;
    if (b->plunge) {
        b->r = initial ? 5 + 24*uniform(pop) : profile->outer*(.65+.35*uniform(pop));
        b->energy = 1.005 + .035 * uniform(pop);
        b->angular = .9 + .99 * uniform(pop);
    } else {
        double r = profile->inner + (profile->outer-profile->inner) * pow(uniform(pop), 1.7);
        if (b->kind == BHI_STAR && uniform(pop) < profile->halo) r = 60 + 48*uniform(pop);
        double e = .55 * uniform(pop);
        bhi_bound(b, fmax(6.2+2*e, 2*r*(1-e*e)), e, initial ? tau*uniform(pop) : tau/2);
    }
}

void bhi_init(BhiPopulation *pop, uint32_t seed, int profile, int cap,
              unsigned classes_mask, double rate_multiplier, const double *class_roll, double mass)
{
    *pop = (BhiPopulation){.rng=seed ? seed : 1, .profile=profile,
        .cap=classes_mask && profile<BHI_OFF ? (int)fmax(0, fmin(cap, BHI_MAX)) : 0,
        .classes=classes_mask, .rate=rate_multiplier, .mass=mass, .body_scale=1.};
    bhi_set_scale(pop, mass);
    if (profile < BHI_OFF)
        for (int i = 0; i < BHI_CLASSES; i++)
            pop->weight[i] = bhi_profiles[profile].weight[i] * (class_roll ? class_roll[i] : 1);
    for (int i = 0; i < pop->cap; i++) spawn(pop, &pop->bodies[i], 1);
    pop->next = pop->rate > 0 ? -log(uniform(pop))/pop->rate : INFINITY;
}

void bhi_set_scale(BhiPopulation *pop, double mass)
{
    /* NaN is the same "off" as the negative sentinel: store the sentinel so every
     * reader (pack_tidal's pop->mass < 0 test included) sees one value. */
    if (!(mass >= 0)) mass = -1.;
    pop->mass = mass;
    pop->body_scale = bhi_body_scale(mass);
}

void bhi_update(BhiPopulation *pop, double time)
{
    if (!pop->cap || time <= pop->time) return;
    while (pop->time < time) {
        double end = fmin(time, pop->next);
        for (int i = 0; i < pop->cap; i++) {
            BhiBody *b = &pop->bodies[i];
            if (b->active) bhi_advance(b, 24 * (end - pop->time));
            if (end >= b->expiry && pop->rate > 0) b->active = 0;
        }
        pop->time = end;
        if (end == pop->next) {
            pop->arrivals++;
            for (int i = 0; i < pop->cap; i++) {
                if (!pop->bodies[i].active) {
                    spawn(pop, &pop->bodies[i], 0);
                    break;
                }
            }
            pop->next += -log(uniform(pop))/pop->rate;
        }
    }
}

void bhi_pack(const BhiPopulation *pop, float data[BHI_MAX][BHI_TEXELS][4])
{
    for (int i = 0; i < pop->cap; i++) {
        const BhiBody *b = &pop->bodies[i];
        double c = cos(b->phi), s = sin(b->phi);
        double metric = fmax(1e-5, 1 - 1/b->r);
        double vr = bhi_radial_velocity(b)/b->energy;
        double vt = sqrt(metric)*b->angular/(b->r*b->energy);
        for (int j = 0; j < 3; j++) {
            double radial = c*b->plane[0][j] + s*b->plane[1][j];
            double tangent = -s*b->plane[0][j] + c*b->plane[1][j];
            data[i][0][j] = b->r*radial;
            data[i][1][j] = vr*radial + vt*tangent;
            data[i][2][j] = b->color[j];
        }
        double fade = fmin(1, fmax(0, (b->r-1.)*3.)) *
                      fmin(1, (pop->time-b->birth)/2.);
        if (pop->rate > 0) fade *= fmin(1, fmax(0, (b->expiry-pop->time)/3.));
        double flicker = b->kind == BHI_DEBRIS ? .73+.27*sin(4*pop->time+b->flicker) : 1;
        data[i][0][3] = b->radius;
        data[i][1][3] = b->kind;
        data[i][2][3] = b->active ? b->luminosity*fade*flicker : 0;
        data[i][3][0] = b->temperature;
        for (int j = 1; j < 4; j++) data[i][3][j] = 0;
    }
}

int bhi_pack_tidal(const BhiPopulation *pop, double mass, double strength, int cap,
                   float data[BHI_MAX][BHI_TEXELS][4], float debris[][BHI_TEXELS][4])
{
    bhi_pack(pop, data);
    if (strength <= 0 || mass <= 0) return 0;

    /* Representative physical bodies. Sprite size is an independent draw. */
    static const double masses[] = {1., .01, 1e-9, 1e-12, .1};
    static const double radii[] = {1., .2, .0002, .00001, .45};
    if (cap > BH_TIDAL_DEBRIS_MAX) cap = BH_TIDAL_DEBRIS_MAX;
    /* scale-bodies=off (negative pop->mass) must reproduce the legacy debris exactly. */
    double tidal_scale = pop->mass < 0 ? 0. : pop->body_scale;
    int count = 0;
    for (int i = 0; i < pop->cap; i++) {
        const BhiBody *body = &pop->bodies[i];
        if (data[i][2][3] <= 0 || body->r <= 0) continue;
        double ratio = tidal_radius_ratio(mass, masses[body->kind], radii[body->kind]);
        int regime = tidal_regime(pop->profile, ratio);
        double beta = ratio / body->r;
        double stretch = stretch_factor(1., ratio, body->r, strength);
        if (regime == BH_TIDAL_CAPTURE)
            stretch += .18 * strength * pow(beta, 3.);
        if (stretch > 1.) data[i][3][2] = (float)stretch;
        double fraction = regime == BH_TIDAL_CAPTURE ? 0. : tidal_fraction(beta);
        float light = data[i][2][3];
        data[i][2][3] *= 1. - .9 * fraction;
        int fragments = debris_count_scaled(regime, beta, strength, cap - count, tidal_scale);
        for (int k = 0; k < fragments; k++) {
            float (*row)[4] = debris[count++];
            memcpy(row, data[i], sizeof debris[0]);
            int bound = k % 2 == 0;
            double u = (k / 2 + .5) / ((fragments + 1) / 2);
            /* The debris stream follows the hole's mass: heavy holes tear bodies into
             * long, thin filaments, light holes leave short, broad clumps. tidal_stretch
             * is 1/body_scale capped at BH_TIDAL_STRETCH_MAX, and exactly 1 when
             * scale-bodies=off (pop->mass < 0), which keeps the legacy trail. */
            double trail = (regime == BHI_STELLAR ? 2.2 : 1.3) * tidal_stretch(tidal_scale);
            double angle = body->phi + (bound ? 1 : -1) * trail * u;
            double r = body->r * (bound ? 1. + .65 * sin(tau * .5 * u) : 1. + trail * u);
            double c = cos(angle), s = sin(angle);
            for (int j = 0; j < 3; j++) {
                row[0][j] = r * (c * body->plane[0][j] + s * body->plane[1][j]);
                row[1][j] = .25 * (-s * body->plane[0][j] + c * body->plane[1][j]);
            }
            row[0][3] = fmin(6., fmax(1., body->radius * .35));
            row[1][3] = BHI_DEBRIS;
            row[2][3] = light * fraction * (1. - .8 * u) * (regime == BHI_STELLAR ? .65 : .4);
        }
    }
    return count;
}

void bhi_nucleus_caps(int tier, int quality, int *stars, int *clouds)
{
    static const int star_cap[] = {150, 500, BHI_NUCLEUS_MAX};
    static const int cloud_cap[] = {8, 20, BHI_LINE_MAX};
    static const int cloud_count[] = {0, 8, 24, BHI_LINE_MAX};
    tier = tier < 0 ? 0 : tier > 2 ? 2 : tier;
    quality = quality < 0 ? 0 : quality > 3 ? 3 : quality;
    *stars = star_cap[tier];
    *clouds = cloud_count[quality] < cloud_cap[tier] ? cloud_count[quality] : cloud_cap[tier];
}

static void orbit_plane(double plane[2][3], double node, double cosine)
{
    double a = cos(node), s = sin(node);
    plane[0][0] = a;
    plane[0][1] = s;
    plane[0][2] = 0;
    plane[1][0] = -s*cosine;
    plane[1][1] = a*cosine;
    plane[1][2] = sqrt(1-cosine*cosine);
}

void bhi_nucleus_seed(uint32_t seed, BhiClusterStar *stars, int star_count,
                      BhiBody *clouds, int cloud_count, double disk_outer)
{
    static const float star_color[][3] = {{.48,.67,1}, {1,.88,.65}, {1,.54,.29}, {.8,.86,1}};
    /* Emission-line clouds: a hint of the line colour over the warm glow of heated gas. These were pure
     * red, green and violet, which read as coloured stage lights. */
    static const float line_color[][3] = {{1,.52,.40}, {.78,.86,.72}, {.74,.64,.92}};
    BhiPopulation rng = {.rng = seed ? seed : 1};
    for (int i = 0; i < star_count; i++) {
        BhiClusterStar *s = &stars[i];
        s->radius = fmax(5., disk_outer*(.55+5.5*pow(uniform(&rng), 2.)));
        s->phase = uniform(&rng)*tau;
        s->omega = sqrt(.5/pow(s->radius, 3));  /* circular Schwarzschild dphi/dt */
        double node = uniform(&rng)*tau;
        orbit_plane(s->plane, node, 2*uniform(&rng)-1);
        s->size = .8+2.6*pow(uniform(&rng), 4.);
        s->luminosity = .025+.7*pow(uniform(&rng), 4.);
        memcpy(s->color, star_color[i%4], sizeof s->color);
    }
    rng.rng = seed ^ 0x9ef425a9u;
    if (!rng.rng) rng.rng = 1;
    for (int i = 0; i < cloud_count; i++) {
        BhiBody *b = &clouds[i];
        int narrow = i%2;
        int lower = (i/2)%2;
        *b = (BhiBody){.active = 1, .kind = BHI_LINE_CLOUD, .temperature = i%3};
        double node = tau*uniform(&rng);
        orbit_plane(b->plane, node, .05+.30*uniform(&rng));
        /* Narrow-line clouds start near the polar extrema of inclined orbits. */
        b->phi = (lower ? -1 : 1)*(.25*tau + (uniform(&rng)-.5)*(narrow ? .8 : 1.7));
        double r = disk_outer*(narrow ? 1.65+1.6*uniform(&rng) : .40+.55*uniform(&rng));
        double e = (narrow ? .17 : .34)*uniform(&rng);
        bhi_bound(b, fmax(6.5+2*e, 2*r), e, tau*uniform(&rng));
        b->radius = (narrow ? 2.8 : .85)*(.65+1.2*uniform(&rng));
        b->luminosity = .6*(.32+1.35*pow(uniform(&rng), 2.));
        b->flicker = uniform(&rng)*tau;
        memcpy(b->color, line_color[i%3], sizeof b->color);
        if (i%12 == 0 || i%12 == 3) {
            b->plunge = narrow ? -1 : 1;
            b->r = narrow ? 1.65*disk_outer : fmax(4.2,.79*disk_outer);
            b->energy = narrow ? 1.004 : 1.012;
            b->angular = narrow ? .9 : 1.45;
            double endpoint = narrow ? 4.2*disk_outer : 3.25;
            BhiBody probe = *b;
            /* Time the finite emitting leg with the same integrator. */
            int steps = 0;
            while (steps < 1024 && probe.active &&
                   (narrow ? probe.r < endpoint : probe.r > endpoint)) {
                bhi_advance(&probe, 2.);
                steps++;
            }
            b->expiry = 2.*steps/24.;
            b->birth = b->expiry*uniform(&rng);
        }
    }
}

void bhi_nucleus_pack(const BhiClusterStar *stars, int star_count, BhiBody *clouds,
                      int cloud_count, double time, double dt, double disk_outer,
                      float data[][BHI_TEXELS][4])
{
    for (int i = 0; i < star_count+cloud_count; i++) {
        int is_star = i >= cloud_count;
        BhiBody orbit = {0};
        double fade = 1.;
        BhiBody *b = is_star ? &orbit : &clouds[i];
        if (is_star) {
            int star_index = i-cloud_count;
            const BhiClusterStar *s = &stars[star_index];
            b->r = s->radius;
            b->phi = s->phase + 96*s->omega*time;
            b->kind = BHI_CLUSTER_STAR;
            memcpy(b->plane, s->plane, sizeof b->plane);
            b->radius = s->size;
            b->luminosity = s->luminosity;
            b->temperature = 3500+2200*(star_index%4);
            memcpy(b->color, s->color, sizeof b->color);
        } else if (b->plunge) {
            // Fade each finite radial leg before a seeded replacement.
            if (b->expiry <= 0) {
                fade = 0.;
            } else {
                double phase = fmod(time+b->birth, b->expiry)/b->expiry;
                orbit = *b;
                b = &orbit;
                bhi_advance(b, 24*phase*b->expiry);
                fade = fmin(1., 8*fmin(phase,1-phase));
            }
        } else {
            bhi_advance(b, 24*dt);
        }
        double c = cos(b->phi), s = sin(b->phi);
        double metric = 1-1/b->r;
        double radial_speed = is_star ? 0 : bhi_radial_velocity(b)/b->energy;
        double tangential_speed = is_star ? sqrt(.5/(b->r-1)) :
                                  sqrt(metric)*b->angular/(b->r*b->energy);
        for (int j = 0; j < 3; j++) {
            double radial = c*b->plane[0][j]+s*b->plane[1][j];
            double tangent = -s*b->plane[0][j]+c*b->plane[1][j];
            data[i][0][j] = b->r*radial;
            data[i][1][j] = radial_speed*radial+tangential_speed*tangent;
            data[i][2][j] = b->color[j];
        }
        double height = data[i][0][2]/b->r;
        double distance = b->r/disk_outer;
        double illumination = (.24+.76*fabs(height))/(.22+distance*distance);
        if (!is_star && i%2) {
            double cone = fmax(0, fmin(1, (fabs(height)-.52)/.32));
            illumination *= cone*cone*(3-2*cone);
        }
        data[i][0][3] = b->radius;
        data[i][1][3] = b->kind;
        data[i][2][3] = b->luminosity*fade*(is_star ? 1 : illumination);
        data[i][3][0] = b->temperature;
        data[i][3][1] = is_star ? 0 : b->flicker;
        data[i][3][2] = data[i][3][3] = 0;
    }
}

double bhi_torus_depth(const double origin[3], const double direction[3],
                       double limit, double opening, double density, int samples)
{
    if (opening <= 0 || density <= 0 || limit <= 0 || samples <= 0) return 0;
    double middle = 0;
    for (int j = 0; j < 3; j++) middle -= origin[j]*direction[j];
    double impact2 = 0;
    for (int j = 0; j < 3; j++) {
        double near = origin[j]+middle*direction[j];
        impact2 += near*near;
    }
    double outer = sqrt(fmax(0, 36-impact2));
    double inner = sqrt(fmax(0, 9-impact2));
    double ends[] = {middle-outer, middle-inner, middle+inner, middle+outer};
    for (int i = 0; i < 4; i++) ends[i] = fmax(0, fmin(limit, ends[i]));
    double result = 0;
    for (int segment = 0; segment < 4; segment += 2) {
        double ds = (ends[segment+1]-ends[segment])/samples;
        for (int i = 0; i < samples && ds > 0; i++) {
            double t = ends[segment]+(i+.5)*ds;
            double r = sqrt(impact2+(t-middle)*(t-middle));
            double latitude = fabs(origin[2]+t*direction[2])/r;
            double angle = smooth((1-latitude/sin(opening))/.26);
            double rim = smooth((r-3)/.65)*(1-smooth((r-5.15)/.85));
            result += 3.4*ds*density*angle*rim;
        }
    }
    return result;
}
