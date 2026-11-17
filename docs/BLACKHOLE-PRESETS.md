# Black Hole presets

A preset is a named bundle of Black Hole options. Run one with `blackhole_gles3 --preset=ID`; list them with `blackhole_gles3 --list-presets` (id, name, accuracy, description); see what a run will use with `--print-config`.

Precedence, lowest to highest: built-in defaults, `blackhole.conf`, **the preset**, `NCZ_BLACKHOLE_<OPTION>` environment, command line. An explicit preset beats the saved defaults, and anything you set on the command line or in the environment still wins (`--preset=kerr --spin=0.7` is Kerr with spin 0.7). An unknown preset id is reported and ignored.

## Files

* Sources of truth: `assets/screensaver-chooser/options/presets/blackhole/<id>.conf`, installed to `/usr/share/ncz-screensavers/presets/blackhole/`. Also searched: `$NCZ_PRESET_DIR`, `~/.local/share/ncz-screensavers/presets/blackhole/`, so users can add their own.
* Format (key file): a `[preset]` section with `name`, `description`, `accuracy` (`faithful` or `artistic`) and `sources`; then a `[blackhole]` section of option values. The generator validates every value against `options/blackhole.tsv` (type, range, choices).
* Catalog rows: `tools/generate-catalog.py` writes `assets/screensaver-chooser/presets.tsv` (installed to `/usr/share/ncz-screensavers/` and `/usr/share/ncz-screensaver-chooser/`), 9 tab-separated columns: `id` (row id, `blackhole_gles3--<preset>`), `title` ("Black Hole: M87*"), `group`, `hack` (binary id), `args` (`--preset=<id>`), `accuracy`, `description`, `min_gpu_class` (`weak`, `mid` or `strong`), `measured` (fps on the reference GPUs). `hacks.tsv` has five columns (including audio); a launcher or chooser lists these rows next to the hack rows and starts `hack args`, so each preset can be picked individually, put in the random pool or a playlist. A build test regenerates the file and fails on drift.

## Current validation limits

The accuracy labels below are historical catalog labels, not validation against EHT data. Fixed inclination claims are intended compositions; Stage 1 camera geometry and dark-lens preset application have separate fixes in flight. The Kerr edge is `3 - 1.4*spin`, reaching 1.6028 r_s at spin 0.998, not the physical Kerr ISCO near 0.6 r_s. No rendered appearance or performance table here has been revalidated for this audit. Thick-torus and RIAF now actually select volume emission; all disk-mode preset parameter defaults are retained.

## Accuracy labels

`faithful`: geometry, viewing angle and colors follow published measurements (numbers below). `artistic`: physically motivated but scaled or stylized for viewing; the description says how. In every case the ray tracing is Schwarzschild; the `spin` option changes the disk edge, speed and the single-hole analytic capture outline (an approximation, see the design doc).

**About the EHT numbers.** The quoted Sgr A* and M87* figures (masses, shadows, inclinations) come from the Event Horizon Telescope, whose images are *reconstructed interferometric radio observations at a 1.3 mm wavelength*, not visible-light photographs. The presets are visualisations **inspired by those observations and by the models they constrain**, not renderings of the radio data; the rendered colours are a display choice, not physical wavelengths mapped to RGB. The same applies to the `ton-618` and `quasar*` luminosity and mass claims: they are quoted from the literature to set scale and are labelled `artistic`, so nothing in the rendering is a measurement.

| Preset | Accuracy | What it shows | Numbers used |
|---|---|---|---|
| sagittarius-a-star | faithful | small hot flow, orange crescent, thin photon ring, seen 30 degrees from the pole | 4.3e6 solar masses, 8.28 kpc, shadow about 52 microarcseconds (EHT 2022, GRAVITY 2019); r_s = 2.95 km per solar mass = 1.27e7 km |
| m87-star | faithful | bright ring, brighter on one side, long jet, 17 degrees from the pole | 6.5e9 solar masses, 16.8 Mpc, shadow about 42 microarcseconds (EHT 2019); r_s about 130 AU |
| ton-618 | artistic | hyperluminous quasar: enormous disk, twin jets, dusty torus | about 4e10 solar masses (estimates 4 to 6.6e10), r_s about 790 AU, luminosity about 4e40 W; scene scaled |
| quasar | artistic | bright disk, dusty torus, twin jets, viewed 25 degrees off the pole | unified model (Antonucci 1993, Urry and Padovani 1995) |
| quasar-edge-on | artistic | the same nucleus seen through the torus plane: disk hidden, jets to the sides | same |
| blazar | artistic | jet pointing at us, strong beaming, disk face-on | Urry and Padovani 1995 |
| microquasar | artistic | stellar-mass hole, small hot disk, faint jet; the blue supergiant companion and its gas stream are opt-in with `--companion=1` | Cygnus X-1: 21.2 and 40.6 solar masses, inclination 27 degrees, 2.2 kpc, period 5.6 d (Miller-Jones 2021); the real system is wind fed, so the stream is drawn for effect; with `--companion=1` the star and stream are traced along the same bent rays as the disk |
| kerr | artistic | near-maximal spin: disk edge close to the horizon, strongly beamed; since 2026-09-29 the shadow follows the analytic Kerr outline (Bardeen 1973) for the spin and viewing angle | Bardeen, Press and Teukolsky 1972 (ISCO 3 r_s at spin 0 to about 0.6 r_s at 0.998, prograde) |
| binary | artistic | two holes with minidisks inside a circumbinary ring, mutual lensing, gravitational-wave ripples | Kepler orbit; see `BLACKHOLE-SCENES-DESIGN.md` |
| binary-quasars | artistic | a feeding supermassive pair in faithful colors, mass ratio 0.35, seen from above | OJ 287 as the motivating candidate |
| merger | artistic | inspiral, coalescence of the shadows, ringdown, the disk refilling; no flash (vacuum mergers emit no light) | Peters 1964 inspiral, GW150914 energy budget |
| tidal-disruption | artistic | a star torn apart at pericenter; the debris wraps into a flaring disk | Barker's equation, fallback ~ t^(-5/3) |
| galaxy-zoom | artistic | a dive from a whole spiral galaxy to the hole in its nucleus | exponential disk, logarithmic arms, Gaussian bulge |
| three-body | artistic | three equal holes on the figure-eight choreography | Moore 1993, Chenciner and Montgomery 2000 |
| psychedelic | artistic | the psychedelic palette cross-fading to synthwave | art direction |
| corona | artistic | single hole with a hot, optically thin corona halo around the inner flow, disk kept; faithful palette | Comptonisation above thin disks (Sunyaev and Titarchuk 1980, Titarchuk 1994); procedural Gaussian in ISCO units, not a plasma simulation |

`inclination` in the files is the elevation above the disk plane, so "30 degrees from the pole" is 60. New extras used by presets: `disk-outer` (disk size in r_s), `jet-length`, `torus` (opacity of the dusty ring, a straight-ray approximation) and `companion` (a hot blue supergiant on a tidally stretched orbit and its Roche-lobe stream into the disk edge, lensed and occluded with the rest of the scene; artistic; off by default in every preset, including microquasar). The `eht` palette (Event Horizon Telescope false color) is the seventh palette.

## Geometry presets

## Accretion-flow presets

| Preset | Accuracy | Notes |
|---|---|---|
| thick-torus | artistic | **Grounded** in qualitative geometrically thick accretion flows; its Gaussian volume is an **approximation**, while thickness, palette balance, and rendering are **artistic**. Uses flow=torus, disk-brightness 1.1, inclination 55 degrees. |
| riaf | artistic | **Grounded** in the qualitative radiatively inefficient accretion flow picture; its emissivity and thickness are **approximations**, while palette and visual balance are **artistic**. Uses faithful colors, inclination 50 degrees, and beaming 0.7. |
| dark-lens | artistic | **Grounded** in the Schwarzschild capture shadow and gravitational lensing already rendered by the shader. Background stars and their presentation are procedural; suppressing the flow is an artistic choice. Sets `disk-emission=0`, leaving the shadow and lensed star field visible without a disk silhouette. |

The torus, RIAF, and spherical modes are procedural approximations, not GRMHD. Ray integration remains Schwarzschild-like. `turbulence` adds procedural, advected domain-warped noise to the flow's emission; it is a visual approximation, not a fluid simulation, and is disabled by default.

## Corona presets

The corona is its own component (not the disk, not a post-process bloom): the hot, optically thin gas above the inner flow, controllable independently via `corona`, `corona-extent` and `corona-temperature`.

| Preset | Accuracy | Notes |
|---|---|---|
| corona | artistic | **Grounded** in the qualitative picture of a Comptonising corona above a thin disk (Sunyaev and Titarchuk 1980; Titarchuk 1994; the coronal hard component is separable from the disk per NuSTAR reverberation, Zauderer et al. 2019). Its emissivity and extent are an **approximation** - a radial/vertical Gaussian in ISCO units with a blackbody-locus colour, not Comptonisation or any plasma simulation. Palette, inclination and camera are **artistic**. Single scene, faithful palette, corona 1, extent 0.8, temperature 1.8, disk kept. |

`corona` is a 0 to 2 multiplier (default 0, off) for the halo; `corona-extent` (0 to 4, default 0.6) its radial reach in ISCO units; `corona-temperature` (1 to 3, default 1.6) its colour temperature. Because the corona is a separate component it is not gated by `disk-emission`, but it is occluded by the capture shadow and attenuated by the disk it passes through, and it shares the exposure/tone-map path with the disk. `docs/BLACKHOLE-OPTIONS.md` documents the keys and their ranges.

Two presets added with the Stage 1 viewing-geometry handoff. Unlike the older presets they pin `disk-inclination` (and the disk position angle) instead of leaving the orientation on the per-launch draw, so a run is reproducible frame for frame.

| Preset | Accuracy label | How grounded | What it shows | Numbers used |
|---|---|---|---|---|
| schwarzschild | faithful | **grounded**: the metric, the shadow radius and the ISCO are exact for a non-rotating hole; only the disk emission is artistic | a non-rotating hole seen 60 degrees from the disk normal: round shadow, the lensed far side of the disk arching over it, Doppler-asymmetric brightness (the orbiting disk beams even at black-hole spin 0) | Schwarzschild 1916; shadow critical impact parameter 3√3/2 r_s; innermost stable circular orbit 3 r_s (Bardeen, Press and Teukolsky 1972). Spin is 0, so the spin-dependent edge and speed are exact rather than approximated. |
| thin-disk-relativistic | artistic | **approximation**: the disk model, beaming and redshift are the textbook relativistic ones, but the ray tracing is Schwarzschild and spin only moves the inner edge | a thin disk seen 75 degrees from the disk normal in the faithful palette: the approaching side bright and blue-shifted, the receding side dim and red, the lensed underside of the far disk visible above and below the shadow | Novikov and Thorne 1973 thin-disk model; Doppler beaming and gravitational redshift in the relativistic limit as in Luminet 1979. Spin 0.6 changes the artistic inner edge, rotation speed and capture outline (not full Kerr geodesics), which is why the label is artistic, not faithful. |

Neither preset touches `beaming` behaviour beyond setting the option value (`schwarzschild` 1, `thin-disk-relativistic` 1.8), and neither modifies any existing preset. `docs/BLACKHOLE-OPTIONS.md` documents the new keys, their ranges, their `-1` auto sentinel and exactly what auto reproduces.

The `kerr` and `thin-disk-relativistic` presets describe prograde physics (the ISCO and the beaming asymmetry assume the disk orbits with the spin), but the per-launch orbital direction is an equiprobable `auto` draw. Pin `spin-direction=prograde` (e.g. `--preset=kerr --seed=7 --spin-direction=prograde`) for reproducible prograde runs; `retrograde` forces the opposite for comparison shots.

## Screenshots

`docs/blackhole/presets-*.jpg`: the eight original presets at four times each.

## GPU classes and measured performance

Every preset declares `min-gpu-class` (the weakest GPU class that still runs it at the bar of 30 fps with a 95th percentile frame time under 40 ms) and `measured`. Classes: `weak` (Intel UHD 630 reference), `mid` (Mali-G720 reference), `strong` (Radeon Pro 5500M, RTX 2060 class). The class comes from `NCZ_GPU_CLASS` when the launcher sets it (from its calibration), otherwise from GL_RENDERER (Intel and CPU renderers weak, Mali mid, everything else strong).

Weak-class defaults (used unless the user sets the options): render scale 0.5 (960x540 upscaled to 1080p by the compositor), the ray-step budget at its lowest, no bloom, half the nebula and star density, torus opacity x0.6. Measured on the test host (Intel UHD 630, Mesa iris, 1920x1080, clean timing, 26 s per run, no readbacks):

| Preset | weak (UHD 630) fps, p95 | mid (Mali-G720, 1080p) | strong (Navi14) | min-gpu-class |
|---|---|---|---|---|
| default (no preset) | 49, 21.5 ms | 59 | 60 | weak |
| sagittarius-a-star | 54, 18.6 ms | 60 | 60 | weak |
| m87-star | 54, 18.7 ms | 60 | 60 | weak |
| ton-618 | 49, 20.6 ms | 60 | 60 | weak |
| quasar | 48, 20.9 ms | 60 | 60 | weak |
| quasar-edge-on | 50, 20.1 ms | 60 | 60 | weak |
| blazar | 49, 20.7 ms | 60 | 60 | weak |
| microquasar | 52, 19.6 ms | 60 | 60 | weak |
| kerr | 53, 19.2 ms | 60 | 60 | weak |
| dark-lens | unmeasured | unmeasured | unmeasured | unmeasured |
| riaf | unmeasured | unmeasured | unmeasured | unmeasured |
| thick-torus | unmeasured | unmeasured | unmeasured | unmeasured |
| m87-jet | unmeasured | unmeasured | unmeasured | unmeasured |
| no-doppler | unmeasured | unmeasured | unmeasured | unmeasured |

The eight original presets and Black Hole itself clear the bar on the weakest reference GPU at the weak-class defaults, so all are `weak`. The five presets added in Stages 3-4 (`dark-lens`, `riaf`, `thick-torus`, `m87-jet`, `no-doppler`) are **unmeasured**: the volumetric flow they add (or their jet/doppler paths) is per-step ray work that has not yet been measured on the weak reference GPU, so they are `unmeasured` in every cell of the table above. They are opt-in and not defaults. Each inherits the blackhole renderer's requirements, and none becomes a default until it has been measured on the reference GPUs. The RTX 2060 was not measured here. Scene presets (2026-09-29, `--scene`). On the test host these were measured with the weak-class light mode; on Mali-G720 (mali_kbase) with the rich mode that the mid class uses, with light mode for comparison; and on the RTX 2060 via per-process PRIME offload. Runs were 26 s with seed 42 and no readbacks. The merger, TDE and galaxy runs start 35, 40 and 30 s into their cycle, so they cover the heavy phases:

| Preset | weak (UHD 630, 960x540, light) fps, p95 | mid (Mali-G720, 1080p, rich) fps, p95 | strong (RTX 2060) | min-gpu-class |
|---|---|---|---|---|
| binary | 60, 16.8 ms | 52, 19.9 ms (light 60) | 60 | weak |
| binary-quasars | 60, 16.8 ms | 53, 19.5 ms (light 60) | 60 | weak |
| merger | 60, 16.9 ms | 56, 19.7 ms (light 60) | 60 | weak |
| tidal-disruption | 37, 33.5 ms | 60, 16.7 ms | 60 | weak |
| galaxy-zoom | 45, 33.5 ms | 58, 18.7 ms | 60 | weak |
| three-body | 60, 16.8 ms | 46, 22.4 ms (light 60) | 60 | weak |
| psychedelic | 52, 33.5 ms | 60, 16.7 ms | 60 | weak |

Every scene clears the weak bar at the weak-class defaults, so none is strong-only (the design-doc estimate was strong-only). Forcing the rich mode on the UHD 630 fails for the multi-hole scenes: about 42 fps, but p95 is 50 ms. At native 1080p on the UHD 630 the tidal disruption (10 fps) and the galaxy zoom (18 fps) fail; the weak class always renders at scale 0.5. `tiers.tsv` carries the preset rows (`tools/measure-tiers.py`, merged per id).

## Companion star cost

`--companion` adds a per-step test of the star and the stream to the ray loop, only when the option is on (no cost otherwise). Measured on a Radeon 780M (Mesa radeonsi) in capture mode, 200 ray steps, median GPU time per frame: 3840x2160 3.7 ms without, 4.4 to 4.5 ms with the companion (about +0.7 ms, +20 percent), also with the star near the camera; 1920x1080 about 0.5 ms with a difference inside the measurement noise (0.1 to 0.2 ms). Frame-to-frame change (strobe metric, 30 steps per second) is 0.0004 with and without the companion. Mali-class GPUs were not measured for this change; they keep the existing render-scale auto behaviour.

## Doppler and jet presets

| Preset | Notes |
|---|---|
| m87-jet | **Grounded** in the observed M87 jet direction and high inclination. **Approximation**: rendered conical outflow is straight-ray and not MHD. |
| no-doppler | **Artistic** diagnostic preset: faithful palette with the Doppler colour shift and asymmetry disabled. |

The Doppler factor is a procedural approximation because the shader does not calculate a relativistic orbital β. Jets are not MHD.

## Inclination sweep

| Preset | Notes |
|---|---|
| sweep | **Artistic** camera preset: the sweep is a camera path (fixed azimuth and distance, cosine-eased inclination from about 15 to 90 degrees), not a physical model; **Grounded** in the existing Schwarzschild shadow, lensing and faithful-palette disk, which stay physically motivated. The disk keeps its own orientation while the sky rotates around it, so the same system is seen from many viewing angles in one cycle. Uses flyby=sweep, sweep-range 75, duration 60, distance 13 to 20, faithful palette. |

`flyby=sweep` sweeps the observer inclination continuously (one full cycle per `duration`, 60 s here) with the disk orientation fixed by the per-launch draw. With `disk-inclination` left at auto the disk follows the camera as it always has; pin `disk-inclination` to freeze the disk and sweep the camera around it.
The shader computes a clamped Schwarzschild circular-orbit speed, but projects it using disk azimuth rather than the local observer direction. Jets are not MHD.
## Palette and enhancement presets

| Preset | Notes |
|---|---|
| enhanced | The single hole with the rendering improvements bundled: `style=enhanced` (director camera, luminance tone map, disk hot spots and spiral wave, photon ring, bright stars, precessing and duty-cycled jets, burn-in drift) with the four-corner telemetry overlay on. Cost is the enhanced look, not a new scene: measured 52 fps, p95 33.6 ms on the UHD 630 at the weak-class defaults and 60 fps on Mali-G720 and RTX 2060. |
| cygnus | The `cygnus` palette (NCZ-OS 26.10 magenta #E0309E and cyan #22D3EE on violet-black #0B0714) with the enhanced bundle above it and the director camera. Same cost as `enhanced`: the palette only changes colours. |
