# Black Hole physics status

Radii use Schwarzschild radii (rs = 2GM/c²). Status describes the effect in isolation. Preset accuracy covers the whole image. The palette name is `thermal`. The earlier `faithful` value remains an alias.

| Effect | Status in this build | What the renderer does | CPU test | Option |
|---|---|---|---|---|
| Single-hole bending | FAITHFUL | Bakes Schwarzschild Binet trajectories or, in Kerr mode, the separated Carter equations. The optional sky boost changes the escape direction for display. | trajectory | lens-boost=1 |
| Schwarzschild shadow | FAITHFUL | Static-observer impact parameter and circular critical boundary. Unresolved inner strip is dark. | trajectory, physics | single scene |
| Secondary images | FAITHFUL | First opaque annulus crossing along the bent ray, including crossings after a turn. | physics | disk-outer |
| Higher orders | APPROXIMATE | Up to 12 Schwarzschild or three baked Kerr equatorial crossings. Kerr samples use the nearest texel for each crossing. Optional extra gain begins at order 2. | trajectory | images, photon-ring |
| Gravitational redshift | APPROXIMATE | Schwarzschild uses a static-emitter lapse ratio and a metric floor. Kerr uses the circular emitter four-velocity and the local zero-angular-momentum observer tetrad. | trajectory | thermal palette |
| Doppler and aberration | APPROXIMATE | Projects circular velocity onto the local photon direction on table rays and at thin disk crossings in the tidal and quasar scenes. Multiple-hole scenes retain only the transverse factor. Schwarzschild speed is capped at 0.5c inside 3 rs. Kerr uses the conserved photon angular momentum and frame dragging. Flight can aberrate the camera ray on the legacy path. | physics, flight | doppler, flight-aberration |
| Bolometric beaming | FAITHFUL | Local g⁴ for artistic disk intensity. Integrating an ideal shifted Planck spectrum over all frequencies gives the same law. | framebuffer | disk palette |
| Planck colour | APPROXIMATE | Shifted visible-band Planck spectrum mapped to the display in linear sRGB. The disk mean luminance supplies the reference and exposure is a display choice. | physics, framebuffer | palette=thermal, doppler-shift |
| EHT beam | APPROXIMATE | Normalized separable Gaussian telescope resolution in display space, before telemetry. The finite kernel caps the widest profiles. Off by default for the named holes (Sgr A*, M87*): the `eht-look` toggle asks for the 20 µas telescope beam, and an explicit `eht-beam` > 0 (advanced; captures pass 20) overrides it. Effective FWHM = eht-beam when set > 0, else 20 when eht-look is on, else 0 (sharp). Scenes without a known mass and distance ignore the beam. | beam, capture | eht-look, eht-beam |
| Infall orbit motion | FAITHFUL | Double precision test-particle Schwarzschild geodesics. The model omits hydrodynamics, gravitational radiation and self-gravity. | infall physics | infall |
| Infall image positions | FAITHFUL | Sprite centres solve primary and secondary light paths using the disk trajectory atlas. Size, limb shape and near-alignment smear use approximations. | capture | infall |
| Infall tides and heating | APPROXIMATE | Radius-based stretch along motion and heating near the inner disk. | capture | infall |
| Body appearance and population statistics | ARTISTIC | Seeded spectral and emission colours, appearance, lifetimes and cluster counts. The surrounding space is compressed for display. | infall physics, capture | environment |
| Nuclear cloud and star motion | FAITHFUL | Eccentric, circular, inflowing and outgoing test particles in Schwarzschild spacetime. Finite radial cloud tracks fade between replacements. Clocks are compressed for display. | infall physics | environment, infall-time-scale |
| Dusty torus and extinction lanes | ARTISTIC | Clumpy annular dust spans 3–6 outer disk radii. A thin outer layer adds lanes. Straight chords approximate outer dust geometry and stop at foreground emitters. Wavelength-dependent attenuation and warm tint are prescribed. | infall physics, nucleus capture | torus, torus-opening, torus-density |
| Line-emitting clouds | ARTISTIC | Compact fast clouds and larger slower polar clouds have seeded size, intensity and H-alpha, [O III] or mixed display colours. Disk illumination uses a distance and latitude rule. The shared g factor drives brightness and an approximate colour shift. | nucleus capture | clouds |
| Nuclear star cluster appearance | ARTISTIC | 150–1500 instanced points with individual colours and brightness. A straight projection places them in a compressed field with dust lanes. | infall physics | environment |
| Spin and ISCO | FAITHFUL in Kerr mode | Kerr rays use the prograde or retrograde equatorial ISCO. With Schwarzschild rays the edge is clipped to 1.001 rs. The flux shape rescales the Schwarzschild zero-torque profile in both modes. | physics, telemetry option | spin, spin-direction |
| Kerr shadow | FAITHFUL | Kerr capture boundary for the baked observer radius and inclination. The same rays supply thin equatorial disk crossings and escape directions. | Kerr trajectory, framebuffer | kerr, spin |
| Light travel time | APPROXIMATE | Single-hole table rays apply Schwarzschild coordinate delay at every emitting intersection, including after-turn paths. Kerr uses the integrated Boyer–Lindquist coordinate delay for each stored crossing. The pattern clock is calibrated to the local Keplerian rate. Jets and the radio volume use scene time. | physics, framebuffer | light-travel-time |
| Spectral hardening | APPROXIMATE | Colour temperature multiplier and inverse fourth-power dilution. Minimum and default 1. | framebuffer | hardening |
| Synchrotron | ARTISTIC | Bent-ray radio volume with density² emission in the thin limit, spectral index 1, g³ boost and grey absorption. EHT colours illustrate intensity. Jets are composited separately. | framebuffer | synchrotron |
| Disk shear | APPROXIMATE | Base pattern and spots already orbit. Optional differential rotation advects the turbulence coordinates. The CPU wraps coarse angular phases in float64 and the shader adds the residual angle and delay. | physics, framebuffer | disk-shear |
| Twisted disk | NOT MODELLED | NOT DONE. A radial warp needs intersections with a curved surface. The analytic crossing angle assumes one plane for all orders. | none | disk-tilt selects a plane |
| Multiple holes | ARTISTIC | Light quality uses thin lenses. Rich quality integrates a summed field. Neither solves a binary spacetime. | scene tests | scene, scene-quality |
| Motion blur | ARTISTIC | Finite screen-space shutter uses accepted TAA motion estimates. The filter skips rejected history and captures. | telemetry option (default) | shutter, taa |
| Exposure adaptation | ARTISTIC | One 4×4 readback from the clipped viewport on live frames. Captures meter the displayed pixels with the scene clock. Relative luminance target 0.18, 2 s time constant, gain 0.25–4. | physics, capture | adapt |
| Polarization | NOT MODELLED | The radio quadrature integrates scalar intensity. Polarized transfer requires field geometry and projected Stokes parameters. | none | none |
| Step-budget error | APPROXIMATE | The Schwarzschild and Kerr atlases have fixed resolutions across supported tiers. The march budget affects other scene paths. | trajectory, physics | quality |

The disk model omits limb darkening, line emission, a Compton corona spectrum, full radiative transfer and polarization. The separate galactic nucleus is an artistic display model with no dust microphysics, gas dynamics or radiative transfer. Exposure and tone mapping target human vision. The effective disk temperature and emitting material are prescribed. EHT radio colours have no blackbody interpretation.

- Galaxy backdrops model stationary logarithmic arms, stellar populations, and a near-flat rotation curve for disk stars. Dust is a separate lane population carried in the baked alpha channel; its column is applied to the composited galaxy light, not resolved per star, and the inclination path length lengthens it. Morphology, clump placement, scale, and timing are artistic.
- Ember and Frost use artistic Planck temperature ramps and reduced relativistic shifts. The neutral highlight sits outside the critical curve. Captured rays have a black background and retain foreground disk emission.
- The CPU transport test compares local, pre-tone-map luminance at equal disk radii, with the line of sight 70° from the disk normal. Its target is 2:1 to 4:1 for Ember, with a 4:1 ceiling from the velocity projection clamp, and 3:1 to 6:1 for Frost.
- The production capture test measures the median approaching-to-receding luma ratio after tone mapping and gamma, using mirrored disk pixels outside the photon ring in a fixed sweep frame. Its target is 1.2:1 to 1.5:1 in the sampled annulus.
- The former Ember preset's `inclination=72` set a camera elevation, measured above the disk plane. A 70° angle from the normal corresponds to a 20° elevation. In the former default launch view at t=0, setting either `inclination` or `disk-inclination` to 20°, 70°, or 72° produced identical capture bytes for each palette. Both revised presets use a narrow sweep around a 45° camera setting to keep disk coverage in range across seeds.
- Lilac and the holiday palettes are artistic hybrids with reduced transport, chosen colours, and a bounded disk luminance. They represent visual designs.
- Higher-order image gain does not model the approximately e^-pi demagnification per successive Schwarzschild photon-ring subring.

## Kerr observer and validation

The Kerr atlas uses (G=c=M=1) internally and converts scene radii
from rs to M. The eye is a local zero-angular-momentum observer outside
the photon region at the baked radius and inclination. A 352 × 352
nonuniform grid stores the signed radial-potential minimum for capture,
closest approach, sky direction and the first three equatorial crossings.
Each crossing stores radius, azimuth, coordinate delay and Mino time.
The thin surface uses the first crossing in the emitting annulus.
The capture boundary and crossings follow the same Carter potentials.
See [Gralla and Lupsasca (2020)](https://doi.org/10.1103/PhysRevD.101.044032)
and Bardeen's 1973 Kerr geodesic chapter.

The reference Bardeen curve at (a/M=0.998), inclination 90° and infinity
spans `\alpha=-2.110887795M` to `\alpha=+6.996666271M`.
The horizontal midpoint is **+2.442889238 M**, and the width-to-height
ratio is **0.876375**. Positive `\alpha` labels retrograde photon angular
momentum under `\alpha=-\lambda/\sin\theta_o`. In an edge-on prograde
disk view, the Doppler-bright emitter side lies across from that shift.
Reversing the disk rotation reverses the beaming asymmetry while the
shadow still follows the hole's spin. The finite-radius software fixture
uses a width-to-height bound of 0.94 at about 33 M.

Kerr mode covers the thin equatorial disk and sky. The display still
uses prescribed emission, approximate jet chords and optional sky boost.
The radio volume, thick flow, corona, explicit infall and nucleus
components, tilted disks, an explicitly chosen flight plan and other scenes keep
their previous ray paths. The atlas covers inward rays within about
±99 M on each celestial axis. Schwarzschild handles the rest.

Live rendering starts with Schwarzschild and switches when a matching
Kerr atlas is ready. The geometry tolerance is 2% in radius and 1° in
inclination, with a half-second observer probe and at least two seconds
between bake starts. Bake failure or geometry outside tolerance uses
Schwarzschild. Fixed inclinations work with orbit, slow-orbit and drift.
For moving views with steep changes in radius or inclination the fallback
can be visible. Axis-on views are evaluated at 0.25° from the pole.

The M87* and Sagittarius A* presets retain approximate radio transport.
M87* uses spin 0.94 as a model parameter and a nominal 17° jet viewing
angle. EHT Paper V uses the 17° viewing angle from Walker et al. (2018)
and tests GRMHD models with high spin. Sagittarius A* retains spin 0.9
and nominal inclination 30°, close to the low-inclination, prograde
models examined in EHT Paper V. These values define preset models.
[EHT M87* Paper V](https://doi.org/10.3847/2041-8213/ab0f43)
[EHT Sagittarius A* Paper V](https://doi.org/10.3847/2041-8213/ac6672)

## Thermal display exposure

The LUT evaluates visible-band radiance at the observed temperature
`T_obs = g × T_em` with the default Doppler settings. Hardening multiplies
that temperature and dilutes the radiance by its inverse fourth power.
The thermal shading path applies the shifted spectrum once. Artistic disk
palettes use the separate bolometric g⁴ transport.

A single gain applies to the thermal disk in the frame. The renderer
integrates the visible-band luminance of the face-on disk between its inner
edge and the outer radius, area-weighted, at the redshifted and unhardened
observed temperature, and sets the gain so that mean equals a fixed target
(0.03, capped at 92). The target is a linear radiance value before the
display tonemapper; it is calibrated against the final capture luma. For the
smooth analytic profile of a face-on disk seen from infinity, the
mean does not depend on spin or on the base temperature while the gain stays
below its cap; the integral omits the outer edge ramp, the finite observer
lapse, procedural noise and the Doppler-off settings, so frame luma still
varies a little with those. Linear radiance ratios between disk elements are
kept below the 40000 K table limit. The target was calibrated against capture luma on one GPU class and
needs re-measuring on others. Kerr uses the same display exposure calibration. Chromaticity comes from the shifted Planck
spectrum. The temperature profile, weighting, and tone mapping are prescribed
display choices.

## CPU measurements

At 320 × 240 on llvmpipe, the Kerr bake took 0.945 s for spin 0.998,
inclination 60° and an observer at 33.132 M. With the thermal disk and
light travel time enabled, 28 warmed synchronized draws were 1.10/1.17 ms
p50/p95 for Schwarzschild and 1.42/1.57 ms for Kerr. Draw timings exclude
baking, observer readback and image output. The bake caps at two seconds.

At 320×180 on llvmpipe with seed 12345 and `inclination=70`, thermal has
display mean luma 0.220 and p99 0.781 at spin 0. Prograde spin 0.9 retains
53% of that mean. The software tests count a pixel as clipped if any channel
reaches full scale.

The ring fixture uses an observer at infinity looking along the disk normal at a narrow ring at 6 rs. Direct RK4 gives impact parameters 6.481343442 and 2.862569375 rs. Errors below are fractions of the critical shadow radius. The shadow column includes the width of the deliberately unresolved strip, exp(−16). The measured RK4 critical impact error alone is 3.08e−12.

| Static tier | Nominal march steps | Shadow bound | Primary error | Secondary error |
|---|---:|---:|---:|---:|
| Low | 80 | 1.13e−7 | 2.49e−6 | 9.61e−8 |
| Medium | 139 | 1.13e−7 | 2.49e−6 | 9.61e−8 |
| High | 199 | 1.13e−7 | 2.49e−6 | 9.61e−8 |
| Ultra | 260 | 1.13e−7 | 2.49e−6 | 9.61e−8 |

At an observer radius of 30 rs, primary and secondary paths to a face-on source at 3 rs differ by 0.2184525 orbital periods in direct integration. The delay table gives 0.2184604. The weak-field test checks the excess above geometric travel time separately.

## Added rendering cost

- Kerr adds one 7.56 MiB RGBA32F array. It uses three metadata fetches for interpolated shadow coverage and sky direction, and up to three crossing fetches. The Schwarzschild path starts with six trajectory fetches and adds four per tested crossing. Legacy textures remain available for fallback.
- Thermal emission uses one filtered texture lookup per thermal palette endpoint. Spectral integration and thermal shader code are enabled only when a palette sequence includes thermal.
- Retarded time adds an optional 8 MiB atlas on single-hole table-ray scenes with thermal or art-directed surfaces. The radio path skips this atlas. Each emitting crossing uses two interpolated lookups, three after a turn, each with four texel fetches. There is no new per-ray delay loop.
- The radio volume takes 12 light or 24 rich midpoint samples, with four inverse-atlas fetches per sample and two forward-atlas lookups per ray (four texel fetches each: the camera start and the outer edge). This replaces opaque disk shading in the four radio presets.
- Turbulence shear changes the phase before two existing trigonometric evaluations. Shutter blur takes two extra texture samples on accepted moving pixels. Live exposure metering downsamples the viewport and reads 16 pixels in one transfer.
- Contrast reads one clipped rectangle per visible corner and averages up to 64 grid-cell centres. Transfer size is four bytes per pixel in the rectangle.

These are operation counts. Hardware frame times and visual acceptance have not been measured for this revision.


## Infall rendering

The renderer uploads a small body texture once per frame. A seven-pixel GPU
probe shares the current scene camera with an instanced sprite pass. The
sprite vertices solve the impact parameter on monotonic and turning
Schwarzschild paths, then map the local ray through the same camera
projection. They reject opaque disk crossings before the sprite centre
and apply the same g⁴ bolometric transport used by the disk. The sprites
approximate the finite source shape and occultation near their edges.
This keeps body work out of the full-screen ray loop. Plasma volumes
can be added on the visible atlas segment before the existing jet and
flow integrals.

Captures accumulate sprites in linear radiance. Live sprites use bounded
display compositing before temporal AA and the optional telescope beam.
The telescope beam uses two passes after scene compositing. Captures share
those passes when a float framebuffer is available. The GPU beam shader stores
`BH_BEAM_RADIUS + 1 = 101` weight floats (26+ uniform vectors) in the fragment
stage; OpenGL ES 3.0 (Table 6.32) guarantees a minimum of 224
`GL_MAX_FRAGMENT_UNIFORM_VECTORS`, so the program links on every compliant
GLES3 driver. The only devices below that floor are non-compliant ones, which
fall back to the CPU separable pass (link failure clears `beam_program`, so no
retry loop is issued).


At 640×360 on llvmpipe with seed 12345 and low quality, 23 warmed captures
measured 11.93/13.15 ms p50/p95 synchronized draw time with infall off and
12.12/12.69 ms with the 12-body light tier. These timings exclude image
encoding and readback. The Mali-G720 and Navi14 live measurements are pending.

At a semimajor axis of 60 rs and eccentricity 0.3, the exact Schwarzschild
periapsis advance is 0.18011 rad per radial period. The leading weak-field
term gives 0.17261 rad. The orbit test uses the exact quadrature at this radius.

## Tidal stretching and debris

The tidal radius is `r_t = R (M_bh/m)^(1/3)` for a body of radius `R` and
mass `m`. The horizon radius `r_s` grows linearly with black hole mass, so
`r_t/r_s` falls as `M_bh^(-2/3)` for the same body. A parabolic orbit with its
periapsis inside the marginally bound orbit (`2 r_s` without spin) plunges, so
the model disrupts a body only when `r_t > 2 r_s`. For a Sun-like star the
Newtonian tidal radius then gives a limit of about 40 million solar masses.
Spin, orbit inclination, stellar structure and relativistic tides move the real
limit (published estimates reach about 100 million solar masses and more for
spinning holes) and are omitted from this calculation.

The strain is `s = (M_bh/m)(R/r)^3`. Above unity, radial elongation grows
with strain up to 12×. Each of the two transverse axes scales as the inverse
square root of elongation, preserving apparent volume. Captured bodies can
show slight deformation close to the horizon.

The visuals are stylised. Stellar-mass holes produce more fragments, longer
and thinner streams, and brighter disks. The intermediate regime has a
returning stream. Below that limit a supermassive hole produces a stream
and a rising flare with a `t^(-5/3)` fallback tail. Above it the star
plunges with zero tidal fragments and at most a short dim flash.
The penetration factor `beta = r_t/r_p` sets the debris fraction, small
below 0.6 and full by 1. The scene sends roughly half the debris into a bound
stream and half outward. It compresses encounter distances and time, enlarges
the star, and uses representative physical sizes and masses for infall body
classes. The fallback envelope is a visual approximation.
