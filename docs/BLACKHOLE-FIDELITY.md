# How real is the Black Hole screensaver?

Short answer: the light is physically computed for a single black hole, and almost everything around it is a
visualization. These are not photographs. The Event Horizon Telescope images of M87* and Sagittarius A* are
reconstructed from 1.3 mm radio data, not visible light, and the colors here are display choices, not
wavelengths mapped to RGB.

The per-effect table is in [BLACKHOLE-PHYSICS-STATUS.md](BLACKHOLE-PHYSICS-STATUS.md). This page is the summary.

## What is simulated as closely as we can

- **Light bending around one black hole.** Each pixel follows a ray of light backwards through the curved space.
  Non-spinning holes use Schwarzschild trajectories. Spinning holes use the Kerr geodesics (the separated Carter
  equations), following Bardeen (1973) and Gralla and Lupsasca (2020). The shadow, the secondary images and the
  photon ring come from these rays.
- **The shadow of a spinning hole** matches the Kerr capture boundary, tested against the published Bardeen curve.
- **Orbits of infalling bodies and cloud and star motion** are test-particle Schwarzschild geodesics in double
  precision. The model leaves out hydrodynamics, gravitational radiation and self-gravity.
- **Disk brightness asymmetry** follows relativistic beaming (the g^4 law), and the innermost stable orbit follows
  the Kerr value when the spin is set.

## What is approximate

Gravitational redshift, Doppler shift, light travel time, higher-order images, color from a shifted Planck
spectrum, the telescope-resolution blur, tidal stretching and heating of infalling bodies, and the disk's
differential rotation are all physically motivated but simplified. The disk is a thin, prescribed model: no limb
darkening, no corona spectrum, no full radiative transfer.

## Where we take artistic license

- **Everything with more than one black hole.** The binary, merger and three-body scenes superpose single-hole
  lensing. That is not a solution of general relativity, and none of them solves a two-body or three-body
  spacetime. The merger chirp follows a quadrupole inspiral law (Peters 1964) and a damped ringdown, compressed
  in time. The three-body scene is a fitted figure-eight curve, not an N-body integration.
- **Tidal disruption and galaxy zoom.** Analytic stand-ins: a parabolic orbit with a t^(-5/3) fallback rate, and a
  procedural galaxy scaled down by many orders of magnitude.
- **Quasar and galactic nucleus.** Dust lanes, line-emitting clouds, the star cluster, synchrotron glow and jets
  are display models with no dust microphysics, gas dynamics or radiative transfer.
- **Color, exposure and motion.** Palettes (including the holiday ones), tone mapping, automatic exposure and
  motion blur are chosen for how they look. Times and distances are compressed so you can watch them.
- **Spins and viewing angles for named objects.** For M87*, Sagittarius A* and TON 618 these are illustrative model
  parameters (M87* uses 0.94 from the EHT paper's model set, not a measurement).
- **Scene, environment and camera choices** for every named object are ours.

## What is not modelled

Twisted or tilted disks and polarization.

## Where the data comes from

- **Named objects:** 94 entries in [data/blackhole-objects.tsv](../data/blackhole-objects.tsv), each with mass,
  distance or redshift, spin, inclination, a confidence label and a caveat. They come from published papers (for
  example GRAVITY 2019, the EHT papers, Miller-Jones et al. 2021 for Cygnus X-1, LIGO and Virgo 2016 for GW150914).
  The 181 citations are in [data/blackhole-sources.tsv](../data/blackhole-sources.tsv). The labels are honest about
  the state of the science: 28 measured, 21 estimated, 15 model-dependent, 24 disputed and 6 candidates. TON 618 is labelled disputed because its mass rests on one
  virial estimate with a factor-of-a-few uncertainty and a lower value circulates; Phoenix A is disputed because only a
  speculative figure exists. A few
  citations are marked "citation only" where we confirmed them from an abstract or a search excerpt without reading
  the full paper.
- **On-screen facts:** 163 short statements in `data/blackhole-facts-*.tsv`, each with a source link.
- **Sagittarius A\* mass:** 4.297 million solar masses at R0 = 8277 pc (GRAVITY 2022) in the preset, the catalog and
  the on-screen caption. An earlier preset used the 2019 value (4.154 million); it was updated to match the catalog.
- **Generated files** (`assets/.../presets/blackhole/` and `src/blackhole_objects_gen.h`) are produced from the
  catalog by `tools/bh_objects_gen.py`.
- **Graphics-card speed table** (used to choose scenes and render size): approximate throughput figures from
  vendors' published specifications, adjusted by hand and checked only on an Apple M1 Max and an Intel Iris Xe.
  Treat the numbers as estimates.

## Reporting errors

If a number or claim is wrong, open an issue on the project with the source you are using. Corrections to the
catalog go through the catalog file and the generator, not the generated files.
