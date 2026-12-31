/* SPDX-License-Identifier: Apache-2.0 */
/* bh_tde_gpu.h - the voxel tidal-disruption particle model, ported from
 * tools/tde-proto/tde.c and moved onto the GPU (design step A4.1,
 * docs/BLACKHOLE-VOXEL-DESIGN.md).
 *
 * What this is: a body built as particles from a Lane-Emden polytrope, put on a
 * parabolic orbit with penetration factor beta, and integrated around the hole
 * with a pseudo-Newtonian (Paczynski-Wiita) acceleration. The GPU program
 * integrates it with transform feedback (OpenGL ES 3.0 core, no extensions);
 * the CPU implementation below is the reference the tests hold the shader to
 * and the fallback on a software renderer.
 *
 * Two rules the code keeps:
 *
 * 1. The CPU substep and the vertex shader compute the SAME acceleration
 *    formula (btg_accel below, and BTG_ACCEL_GLSL in the shader). The test
 *    suite runs both and compares, so a change on one side without the other
 *    fails.
 * 2. Nothing here is drawn as voxels yet. Step A4.1 is judged on the physics,
 *    so the points path (btg_pack_points) is the whole renderer: position,
 *    density, and a dead flag. The voxel grid is step A4.2.
 *
 * Units follow the prototype: GM_bh = 1, tidal radius = 1, so the body has
 * radius R = q^(1/3) for mass ratio q = M_body/M_bh, and one dynamical time at
 * the body's surface is about 1. The horizon sits at rs (preset, in tidal
 * radii). A particle whose radius falls inside 1.02 rs is gone.
 *
 * Accuracy label: the body, the disruption and the precession are physical
 * (Lane-Emden polytrope, Paczynski-Wiita potential, energy classification);
 * the pseudo-Newtonian potential approximates the apsidal precession of a
 * Schwarzschild orbit, it is not a geodesic integrator, and no relativistic
 * Doppler shift, secondary image or light bending is applied to the debris in
 * this step. The design doc carries the same label.
 */
#ifndef BH_TDE_GPU_H
#define BH_TDE_GPU_H
#include <stdint.h>

/* Particle cap: the prototype's MAXN. The prototype defaults to 30000; the
 * design step measures the step at 30000, 100000 and 200000, and the cap has
 * to admit all three or the cost report cannot be produced. One particle's
 * state is 32 bytes (position, velocity, alive, density), so the two
 * ping-pong buffers are 12.8 MB at the cap, which every GPU in
 * docs/KNOWN-ISSUES.md holds; the scene still defaults to 30000. */
enum { BTG_MAXN = 200000 };
/* Self-gravitating core particles (the prototype's ncore). */
enum { BTG_CORE = 300 };
/* Lane-Emden table length (the prototype's 4000). */
enum { BTG_EMDEN = 4000 };
/* Entries in the enclosed-mass lookup table. */
enum { BTG_ETAB = 512 };
/* Fallback histogram bins. */
enum { BTG_FALLBACK_BINS = 64 };
/* Telemetry texels: four vec4s, matching the engine's texel packing. */
enum { BTG_TELEMETRY_TEXELS = 4 };

/* Acceleration models. BTG_PW is the Paczynski-Wiita form the shader runs;
 * BTG_NEWTON is the prototype's Newtonian limit, kept so the precession test
 * can show the difference rather than assert a number out of the air. */
enum { BTG_PW = 0, BTG_NEWTON = 1 };

/* Shape modes from the prototype: 0 hydrostatic, 1 potato, 2 angular rock. */
enum { BTG_SHAPE_SMOOTH = 0, BTG_SHAPE_POTATO = 1, BTG_SHAPE_ROCK = 2 };

/* The ten body types of tools/tde-proto/tde.c OBJ[]. n is the Lane-Emden
 * index, q the body/hole mass ratio, rs the horizon radius in tidal radii,
 * fcore the mass fraction held in a bound core, beta the default penetration
 * factor, gain the light gain, lo/hi the palette ends, shape the mode. */
typedef struct {
    const char *name;
    double n, q, rs, fcore, beta, gain;
    float lo[3], hi[3];
    int shape;
} BtgBody;

#define BTG_BODIES 10
extern const BtgBody btg_bodies[BTG_BODIES];

/* The simulation. Arrays are allocated by btg_init and freed by btg_free. */
typedef struct {
    /* parameters (btg_init) */
    int n;
    int preset;
    double beta;
    double potential;
    uint64_t seed;

    /* body model, derived from the preset */
    double r_star, m_star, rs, fcore;
    int shape;
    double lane_xi[BTG_EMDEN], lane_f[BTG_EMDEN], lane_rho[BTG_EMDEN];
    int lane_n;
    double xi1;
    double etab[BTG_ETAB + 1];

    /* particles: pos/vel are 3*n, rho/r0/alive are n */
    float *pos, *vel, *rho, *r0;
    unsigned char *alive;
    int core[BTG_CORE];
    int ncore;

    /* core frame: the mean of the live core particles, as in the prototype */
    double core_x, core_y, core_z;
    double core_vx, core_vy, core_vz;

    /* time and bookkeeping */
    double t;
    double dt;             /* last substep used, for telemetry */
    uint64_t steps;
    uint64_t rand_state;

    /* classification and fallback telemetry (btg_classify / btg_fallback) */
    double bound_mass;     /* fraction of the body still bound to the hole */
    double unbound_mass;   /* fraction escaping */
    double lost_mass;      /* fraction swallowed or dead */
    double core_mass;      /* fraction in the live core particles */
    double fallback_peak;
    double fallback_peak_t;
    double fallback_index; /* fitted log-log slope after the peak (-5/3 physical) */
} BtgState;

/* Solve the Lane-Emden equation for index n and fill the state's tables. */
int btg_lane_emden(BtgState *s, double n);
/* Build the body for preset/beta and put it on the parabolic orbit. Returns 0
 * on success, -1 on bad arguments or allocation failure. The same seed and
 * parameters always produce the same particles. */
int btg_init(BtgState *s, int preset, double beta, int n, uint64_t seed, int potential);
/* The same with an explicit body/hole mass ratio q in place of the preset's:
 * the body radius is q^(1/3) tidal radii. */
int btg_init_ratio(BtgState *s, int preset, double beta, int n, uint64_t seed,
                   int potential, double q);
/* Rebuild with the state's current parameters (the prototype's space bar). */
int btg_restart(BtgState *s);
void btg_free(BtgState *s);

/* One leapfrog substep (kick-drift-kick) with the core frame frozen, which is
 * what the vertex shader does. btg_step runs substeps of it and moves the core
 * frame between them the way the prototype does. dt is in tidal radii per
 * sqrt(GM) (the prototype's dt is 0.0006 * clamp(rc, .2, 6)^1.5). */
void btg_substep(BtgState *s, double dt);
/* Advance the body's center (a tracer on the infall orbit) one step. */
void btg_advance_center(BtgState *s, double dt);
/* Advance the center, then one substep, repeated: the CPU's clock. */
void btg_step(BtgState *s, double dt, int substeps);
/* The adaptive step the prototype uses at the core's radius: smaller near the
 * hole (a particle on a 4-tidal-radius orbit and one at pericenter need
 * different steps), clamped so a whole pass does not take a million steps. */
double btg_adaptive_dt(const BtgState *s);

/* The acceleration the shader and the CPU step share. core_c may be NULL (no
 * self-gravity); core_mass is the self-gravitating mass in body masses
 * (s->m_star). rs and the potential come from the state. a is written in
 * place. Returns the specific force magnitude, for tests. */
double btg_accel(const BtgState *s, const double x[3], const double core_c[3],
                 double core_mass, double a[3]);

/* Specific orbital energy in the PW potential, v^2/2 - 1/(r - rs). Returns 0
 * for a dead particle and for the center itself this is the COM energy. */
double btg_energy(const BtgState *s, int i);
/* The energy of the body's center (the tracer) in the hole's frame. */
double btg_com_energy(const BtgState *s);
/* Energy of a particle in the BODY's frame: |v - v_center|^2/2 minus the
 * body's own potential at the particle (the polytropic enclosed mass over the
 * separation, softened at 0.12 R). Negative means still bound to the body.
 * This, not the hole-frame energy, is the disruption measure: a star on a
 * marginally bound orbit has particles straddling zero in the hole's frame
 * from the velocity dispersion alone. The classification and the fallback
 * rate use it. */
double btg_energy_rel(const BtgState *s, int i);
/* Fill bound/unbound/lost/core mass fractions from the current state, using
 * the center-relative energy (unbound = escaping the body). */
void btg_classify(BtgState *s);

/* Fallback: the mass of bound debris whose orbital period is t, per unit time
 * (dm/dt from the sorted periods). btg_fallback_profile fills n samples
 * log-spaced in t between t_min and t_max and returns the peak; pass t_min or
 * t_max <= 0 to use the debris' own period range (which is where the scene
 * gets its return times from). */
double btg_fallback_rate(const BtgState *s, double t);
double btg_fallback_profile(BtgState *s, double t_min, double t_max,
                            double *t, double *rate, int n);
/* Least-squares slope of log(rate) against log(t) over [t0, t1]; the physical
 * value after the peak is -5/3. */
double btg_fallback_slope(const BtgState *s, double t0, double t1, int n);

/* Telemetry: [time, bound, unbound, fallback], [beta, core, peak, index],
 * [r_star, rs, dt, steps], [preset, n, potential, seed-hi]. The engine's
 * telemetry path reads texels, so the shape is fixed here. */
void btg_pack_telemetry(const BtgState *s, float out[BTG_TELEMETRY_TEXELS][4]);
/* Points packing for the physics-only draw: x, y, z, density for every live
 * particle in index order, then the dead ones with w = 0. Returns the number of
 * floats written (4 * n) or -1 if cap is too small. */
int btg_pack_points(const BtgState *s, float *out, int cap);

/* Total mechanical energy and the z angular momentum, for the conservation
 * tests and the telemetry. Sums over live particles. */
double btg_total_energy(const BtgState *s);
double btg_angular_momentum_z(const BtgState *s);

/* The GPU program. OpenGL ES 3.0 core: transform feedback with interleaved
 * attributes (position, velocity, alive, density), ping-pong buffers, and a
 * separate point program for the draw. btg_gpu_init uploads the state and
 * compiles both programs; it returns 0 on success and -1 with glGetError
 * information in err (may be NULL) otherwise. The GL context must be current.
 */
typedef struct {
    unsigned integrate, draw;
    unsigned vao[2], buf[2];
    int src, dst;
    int n;
    int ready;
    /* Uniform locations of the feedback program, looked up once: the per-frame
     * path sets six uniforms and must not ask the driver for them again. A
     * location of -1 (the compiler removed the uniform) is a glUniform no-op. */
    int u_dt, u_core, u_rs, u_rstar, u_enc, u_potential;
    /* Uniform locations of the draw program, cached at link time for the same
     * reason: the frame sets seven uniforms and must not ask the driver for
     * them again. A location of -1 is a glUniform no-op, never an error. */
    int d_u_rot, d_u_center, d_u_invw, d_u_aspect, d_u_size, d_u_lo, d_u_hi;
} BtgGpu;

int btg_gpu_init(BtgGpu *g, const BtgState *s, char *err, int errlen);
/* One GPU pass with the CPU clock's ordering: the center advances, then the
 * transform-feedback substep runs. */
int btg_gpu_step(BtgGpu *g, BtgState *s, double dt);
/* Read the integrated state back into s (pos, vel, alive, rho). Callers use
 * this for tests, captures and the CPU fallback; the render path never needs
 * it. */
int btg_gpu_download(BtgGpu *g, BtgState *s);
void btg_gpu_destroy(BtgGpu *g);

/* Shader sources, exposed so the GL test and the build's shader checks can see
 * them without a context. */
const char *btg_integrate_vertex_shader(void);
const char *btg_draw_vertex_shader(void);
const char *btg_draw_fragment_shader(void);
/* The varying names of the integrate program, in buffer order. */
const char *const *btg_varyings(int *count);

#endif
