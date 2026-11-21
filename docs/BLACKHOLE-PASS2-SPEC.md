# Single-hole look and temporal sampling, 2026-11-08

The renderer remains a Schwarzschild thin-disk illustration, not a fluid or
Kerr simulation. All new visible scene structure is evaluated in the shader.
The single-hole trajectory tables remain the sole source of shadow, disk
crossings and escaped sky directions. No Milky Way image or particle sprites
are used.

## Thin-disk source

Let r = R/rs, x = sqrt(2r), x0 = sqrt(6), a = sqrt(3). The zero-torque
Schwarzschild Page–Thorne flux shape implemented here is

    I(x) = x - x0 - a/2 log[(x-a)(x0+a)/((x+a)(x0-a))]
    F(x) = max(I(x), 0) / [x^5 (x^2 - 3)]
    f(r) = F(x) / 0.0001146
    T(r) / T_peak = f(r)^(1/4)

This follows by integrating (E - Omega L) dL/dx = (x²-6)/(x²-3), with
zero torque at x0. Source: Page & Thorne, 1974, *Disk-Accretion onto a Black
Hole. Time-Averaged Structure of Accretion Disk*, ApJ 191, 499–506,
[reprinted in Page's Caltech thesis](https://thesis.caltech.edu/7179/1/Page_dn_1976.pdf).
The normalization is a display/exposure convention, approximately unit peak
at r=4.775. Flux and temperature vanish at r=3; asymptotically F ~ r^-3
and T ~ r^-3/4. The shader normalizes palette luminance, multiplies by f,
then applies the shared g^4 transport. Density and advected detail modulate
the source; `temperature` remains the existing colour-temperature knob, not
an absolute accretion-rate measurement. `temperature-profile=legacy` retains
the old radial colour law and palette luminosity. Cost: one sqrt, one log,
one fourth-root and scalar arithmetic per visible disk crossing; no texture.
The GLSL test compares 256 radii to independent conservation-integral
quadrature (4097 points each) and checks zero ISCO flux.

## Sky and detail

`stars=spectral` (default), `star-density=1`, `bright-stars=1`: two cube-sky
cell grids with deterministic seed hashes, a B–V-inspired blue/white/red
colour ramp and slow bounded twinkle. The ramp is a display proxy, not a
stellar atmosphere spectrum. Dim tier occupancy is 0.012*density; the coarse
bright tier is rarer per solid angle. Each pixel evaluates only its own cell
in each tier, with no star search loop. Fixed sky-space radii permit genuine
trajectory magnification into arcs; there is no screen-space ring mask.
Cost: two cell hashes plus jitter/colour hashes, cube projection, two compact
radial kernels, and up to two sine evaluations; no star texture fetches.
`stars=off` skips both tiers; density zero also skips them. Cube boundaries
and subpixel stars can alias; capture accumulation and TAA reduce, but do not
eliminate, this. `nebula=0` is the new dark-sky default.

`disk-detail=filaments` stretches the existing noise domain fourfold in the
radial direction. The existing r^-3/2 phase advection and periodic reseeding
windows supply differential shear. No extra noise calls or textures are
introduced. `disk-detail=legacy` restores the original domain. Existing
`baked-noise=off` computes the noise procedurally; the existing bake remains
available on the normal path.

## Framing and telemetry

`framing=close` selects a slowly orbiting default camera with ten-degree
elevation, lens 2.5 unless explicitly supplied, and distance 8.5*lens rs.
At its default R=21.25 this gives a critical shadow diameter about 30% of
frame height. `inclination` and `distance-min` override elevation/distance;
`framing=legacy` restores the random path. Explicit flybys/director retain
their paths, with the subject clamp always outside 3.2 rs. A still capture
omits presentation fades: time zero on equatorial and other wrapped paths
previously multiplied the entire image by zero.

Telemetry obtains the final shader camera distance with a one-pixel
RGBA32F query at its existing 4 Hz refresh, before tracing rays. If this
attachment is unsupported it omits the new values. Cost is one tiny draw and
synchronous readback per refresh; this can stall a tiled GPU. `telemetry=false`
(telemetry is on by default since 0.8.20) removes that cost. Single-hole geometry displays
z=1/sqrt(1-1/R)-1 and dTau/dt=sqrt(1-1/R), for a static observer versus infinity.
The screen scale is H*lens/2. The critical shadow radius is this scale times
tan(asin(3*sqrt(3)/2*sqrt(1-1/R)/R)). `hor geo` is the geometric projected
rs sphere, scale/sqrt(R²-1), **not a visible event-horizon outline**. Pixel
values use render-buffer pixels and the nominal rectilinear lens; small
artistic arrival distortion is excluded. They are not measured image edges.
The inherited font reader was corrected from bit 31 to bit 28, matching the
five stored bits in each top byte; a slashed-zero shape regression prevents
column clipping. Four lines replace the older geometry fields only when a single-hole observer
is available. Other scenes retain the older fields.

## Temporal pass and budget

`taa=auto|on|off`, default auto: enabled on weak and mid GPU classes. Captures
bypass the temporal pass and retain their own jitter/linear accumulation.
The runtime uses one RGBA8 current target and one RGBA8 history texture, one
additional fullscreen resolve, then one framebuffer-to-history copy. Persistent
history costs 4 bytes/pixel; current scratch another 4. At 1080p the two
textures occupy about 15.8 MiB (3.96 MiB at half linear scale).

Reprojection is image based: a regularized 2x2 Lucas–Kanade solve over the
3x3 luma neighbourhood estimates local motion; it includes the known jitter
delta. This avoids incorrectly applying a flat-space world projection to
lensed rays. Cost: 9 current and 9 history neighbourhood samples plus one
reprojected history sample, YCoCg conversion, variance bounds and a small
matrix solve. History is clipped to mean +/- 1.25 sigma in YCoCg and rejected
for motion above two pixels, out-of-frame projection, or a large luma residual.
Moving regions get less history weight. Resize, cycle change, fade, backward
time, or a gap above 250 ms invalidates history. A cut with a large image
residual rejects per pixel. This is not depth/trajectory-aware reprojection:
aperture ambiguity, repeated filaments, rotating disk features and very rapid
camera motion can still blur or shimmer. The tests cover stale bright history,
disocclusion and explicit reset, not an unconditional absence of ghosting.

The standalone render-scale governor may lower its floor from 11/32 to 1/4
when TAA is selected; user ceiling and adaptive hysteresis remain unchanged.
The external feed chooses its supplied buffer dimensions independently.
Mali-G720/O6N performance and long-run temporal quality remain unmeasured.
The requested 1080p/30 fps is a target, not a measured result.

## Blackbody lookup experiment

`tools/bh-parity/gpu_eval.py` generates 1024 RGBA16F knots using the actual
analytic GLSL over 1000–40000 K, compares 65,536 temperatures using bilinear
lookup, and measures 30 synchronized 256x256 draws after warm-up. Acceptance
requires maximum absolute RGB error below 0.005 and no target-GPU slowdown.
The local llvmpipe experiment measured 0.012207 maximum error. One run
measured approximately 0.160 ms for either path; another, during concurrent
CPU work, measured 0.795 ms analytic / 0.502 ms LUT. These host timings are
load-sensitive and establish no target-GPU speedup. The discontinuity in the existing analytic proxy
near 6600 K dominates interpolation error. The analytic path is retained;
there is no new lookup texture in the shipping renderer. These are proxy
RGB errors, not a comparison to a spectral Planck integral or Mali timings.

## Evidence harness

Run `python3 tools/bh-parity/render.py --binary build/blackhole_gles3`.
It produces nine 960x540, seed-42, t=20 captures (classic/stylized, kipthorne,
cygnus; close 10 degrees, medium 20 degrees, face-on), plus the reference
contact sheet. Dependencies: Python, NumPy, Pillow, surfaceless GLES3.
The default capture is 3x3 subpixel accumulation. Use `--samples=5` to check
convergence, `--flybys-only` for every time-zero flyby regression, or
`--skip-flybys` when revising just the contact sheet. No cross-engine pixel
error is claimed. Numeric gates isolate the disk-free shadow and sky; the
foreground disk can physically cover part of a full-scene shadow. The raw
floating-point capture path fails on NaN/Inf before tone mapping/PNG encoding.

Software rendering is allowed only for explicit headless capture with
NCZ_ALLOW_SOFTWARE=1, even if unavailable hardware is detected. Interactive
and feed renderer guard policy remains unchanged. Each capture log states
that the software run is not hardware performance evidence.
