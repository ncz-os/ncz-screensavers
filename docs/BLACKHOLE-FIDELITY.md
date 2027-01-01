# How real is NCZ Black Hole?

Short answer: in the ray-traced views the light is physically computed for a single black hole, and almost
everything around it is a visualization. The voxel renderer and the multi-hole scenes are illustrations. These are not photographs. The Event Horizon Telescope images of M87* and Sagittarius A* are
reconstructed from 1.3 mm radio data, not visible light, and the colors here are display choices, not
wavelengths mapped to RGB.

The per-effect table is in [BLACKHOLE-PHYSICS-STATUS.md](BLACKHOLE-PHYSICS-STATUS.md). This page is the summary.

## What is simulated as closely as we can

- **Light bending around one black hole.** Each pixel follows a ray of light backwards through the curved space.
  Non-spinning holes use Schwarzschild trajectories. Spinning holes use the Kerr geodesics where the Kerr image is
  active (Schwarzschild trajectories while it is being prepared or if it is unavailable), from the separated Carter
  equations, following Bardeen (1973) and Gralla and Lupsasca (2020). The shadow, the secondary images and the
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
  procedural galaxy. The dives to Sgr A* and to the holes in data/blackhole-dive.tsv are at true size (docs/design/galaxy-truescale/DESIGN.md); the dive into any
  other host still scales the galaxy down by many orders of magnitude.
- **Quasar and galactic nucleus.** Dust lanes, line-emitting clouds, the star cluster, synchrotron glow and jets
  are display models with no dust microphysics, gas dynamics or radiative transfer. See "The feeding quasar" below.
- **Color, exposure and motion.** Palettes (including the holiday ones), tone mapping, automatic exposure and
  motion blur are chosen for how they look. Times and distances are compressed so you can watch them.
- **Spins and viewing angles for named objects.** For M87*, Sagittarius A* and TON 618 these are illustrative model
  parameters (M87* uses 0.94 from the EHT paper's model set, not a measurement).
- **Scene, environment and camera choices** for every named object are ours.

## The feeding quasar

The quasar scene draws a steady inflow (`src/bh_feeding.h`, `feedGas` and `quasarJetLight` in the shader).

Kept from physics:

- The shadow and every image of the disk and of both jets come from the traced Schwarzschild light paths.
- Orbits are Keplerian at every radius: the angular speed falls as r^-1.5. The HUD states how much faster than
  nature they run. Heavier holes run slower on screen.
- Gas is redder and dimmer far out and hotter toward the hole, with Doppler and gravitational shift.
- At 6.6e10 solar masses the horizon is about 43 times as wide as Neptune's orbit and the shadow about 113 times.
  The mass is a single-epoch H-beta estimate, log M = 10.82 (Shemmer et al. 2004, ApJ 614, 547), uncertain by a
  factor of a few; the sizes scale with it.
- A Sun-like star reaches its tidal radius at 0.014 r_s for 6.6e10 solar masses, far inside the horizon, so it is
  swallowed whole. One solar mass must be spread over a giant of about 139 solar radii or more to be torn apart at
  2 r_s, the closest a passing parabolic orbit gets. The bodies drawn torn apart are giants and gas clouds. Small
  stars in the queue vanish whole.

Artistic license:

- **Jet length.** Observed hot spots and lobes lie 10^5 light-years out, far beyond any frame that shows the hole.
  `jet-length` sets where the drawn jets end. The edge-on preset brings the ends into view, the others do not.
- **Visible light.** The features below were imaged in radio, infrared and X-rays. The blue-white color stands for
  synchrotron light.
- **Knot speed.** Knots move outward at about 0.3 c on the clock of the disk, slower than in real jets, so that they
  can be followed.
- **Disruption rate.** Six bodies are always on their way in, one every 15 seconds or so of feeding time. Real
  disruptions are usually estimated at one per ten thousand years or more in a galaxy.
- **Body size.** A giant of 1000 solar radii would be 0.004 r_s across the 6.6e10 hole's surroundings. The drawn
  stars are 100 to 150 times larger.
- **Inflow speed.** Gas drifts inward within a few orbits. In a thin disk it takes many thousands.
- **Temperature.** The color ramp runs from about 1200 K to 20000 K for looks. Gas brightness is beamed as g^2.6
  in place of g^4.
- The glow around the nucleus and around the jets is drawn for effect.

### Jets: what was observed, and where

| Drawn | Observed in | Source |
|---|---|---|
| Two jets, nearly alike in brightness | Cygnus A, seen 74.5 degrees from the jet axis: jet and counter-jet both detected | Boccardi et al. 2016, A&A 585, A33 (arXiv:1509.06250) |
| Bright spine in a slower, fainter sheath; edges slightly brighter | Cygnus A, M87: limb brightening of jet and counter-jet | Boccardi et al. 2016; Walker et al. 2018, ApJ 855, 128 (arXiv:1802.06166) |
| Wall that widens as height^0.56, then a narrow cone | Cygnus A: r ~ z^0.55, about 10 degrees across near the base, about 3 degrees farther out. M87: r ~ z^0.58, then conical | Boccardi et al. 2016; Bach et al. 2008 (arXiv:0812.1662); Asada and Nakamura 2012, ApJ 745, L28 (arXiv:1110.1793) |
| Compact knots on a smooth, straight beam | 3C 273, M87 | Jester et al. 2007 (arXiv:0706.2564); Biretta et al. 1999, ApJ 520, 621 |
| Hot spot at the end, inside a diffuse lobe | Cygnus A | Perley, Dreher and Cowan 1984, ApJ 285, L35; Carilli and Barthel 1996 |

The view is 9 to 11 degrees above the disk plane, so the jets lie near the plane of the sky, as in Cygnus A. The
brightness ratio of the two sides is the physical one for a flow at Lorentz factor 2.5, the fastest layer in Cygnus A:
about 2.2 to 1 at 9 degrees and 2.6 to 1 at 11 degrees. It is not compressed. A faster jet would hide its partner.
Closer to the axis the approaching side is held at twice its rest brightness against overexposure.

**TON 618.** No image of two resolved jets from this object is known to us. It is a flat-spectrum radio source, and a
jet has been reported on scales of a few tens of milliarcseconds (Helmboldt et al. 2007, ApJ 658, 203, as cited by Li
et al. 2021, arXiv:2111.06409). The pair drawn here is modeled on the objects above.

## The scale reference

`scale-reference` (on by default) draws something familiar to scale inside the shadow. It is a flat size
comparison, not an object placed at the hole: it is not lensed. The scale is the drawn
shadow, 3 sqrt(3) r_s across for a distant observer. The count in the label is across the event horizon, 2 r_s, which is
the same around the equator at every spin. The dark disk on screen is the shadow, about 2.6 times as wide, and the last
label line says so ("shadow is 2.6x the horizon"; a little less with the Kerr image, whose shadow is narrower). With
several holes the label says which hole the count is for, and the corner readout gives the total mass and the
Schwarzschild radius of that hole. The reference is the largest of these that fits across the horizon
(`src/blackhole_scale.h`):

| Reference | Diameter | Used from |
|---|---|---|
| San Francisco | 11.3 km | 1.9 solar masses |
| Ceres | 939 km | 160 |
| The Moon | 3,475 km | 590 |
| The Earth | 12,742 km | 2,200 |
| The Sun | 1.39 million km | 240,000 |
| Mercury's orbit | 116 million km | 2.0e7 |
| Neptune's orbit | 9.0 billion km | 1.5e9 |

- With several holes it belongs to the heaviest, and the label says so.
- In the galaxy zoom it appears once the shadow is large enough to hold it. The galaxy itself has no reference: the
  dive compresses its distances, so no single scale is true.
- A hole with no mass (`mass=off`), a shadow too small on screen and the voxel fallback have none.
- A reference narrower than a pixel is drawn one pixel wide, and brackets mark it. The label gives the true count.
- The Kerr shadow differs from the Schwarzschild width by a few percent; the scale ignores this.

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


## Voxel render paths

`render=voxel` is an artistic view. Depth-tested cubes form disks, jets,
shadows, spiral arms and tidal debris. Binary, merger and three-body scenes
use the engine's existing orbital positions. The disk uses two density terms
from the ray shader and a blackbody color lookup at illustrative temperatures.
Scene composition and camera motion use compressed visual scales.

The tidal-disruption scene uses a Lane-Emden body and a pseudo-Newtonian
particle integrator. The HUD's fallback rate is a model value in simulation
units. The cube renderer applies a primary-image shift to the debris and draws
an artistic silhouette. `render=voxel-lensed` replaces the tidal-disruption
shader's analytic debris with the particle grid and composites its density
along the same bent segments as the ray-marched scene. The particle
hydrodynamics, temperatures and optical depths remain illustrative. The
lensed mode always requires an explicit setting.

The thermal fallback uses the cube renderer. It skips the ray-marched
scene and its post-processing passes. Enabled telemetry lists the active
thermal stage and labels the voxel view.
