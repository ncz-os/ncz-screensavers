# Black Hole presets

A preset is a named bundle of Black Hole options. Run one with `blackhole_gles3 --preset=ID`; list them with `blackhole_gles3 --list-presets` (id, name, accuracy, description); see what a run will use with `--print-config`.

Precedence, lowest to highest: built-in defaults, `blackhole.conf`, **the preset**, `NCZ_BLACKHOLE_<OPTION>` environment, command line. An explicit preset beats the saved defaults, and anything you set on the command line or in the environment still wins (`--preset=kerr --spin=0.7` is Kerr with spin 0.7). An unknown preset id is reported and ignored.

## Files

* Sources of truth: `assets/screensaver-chooser/options/presets/blackhole/<id>.conf`, installed to `/usr/share/ncz-screensavers/presets/blackhole/`. Also searched: `$NCZ_PRESET_DIR`, `~/.local/share/ncz-screensavers/presets/blackhole/`, so users can add their own.
* Format (key file): a `[preset]` section with `name`, `description`, `accuracy` (`faithful` or `artistic`) and `sources`; then a `[blackhole]` section of option values. The generator validates every value against `options/blackhole.tsv` (type, range, choices).
* Catalog rows: `tools/generate-catalog.py` writes `assets/screensaver-chooser/presets.tsv` (installed to `/usr/share/ncz-screensavers/` and `/usr/share/ncz-screensaver-chooser/`), 9 tab-separated columns: `id` (row id, `blackhole_gles3--<preset>`), `title` ("Black Hole: M87*"), `group`, `hack` (binary id), `args` (`--preset=<id>`), `accuracy`, `description`, `min_gpu_class` (`weak`, `mid` or `strong`), `measured` (fps on the reference GPUs). `hacks.tsv` has five columns (including audio); a launcher or chooser lists these rows next to the hack rows and starts `hack args`, so each preset can be picked individually, put in the random pool or a playlist. A build test regenerates the file and fails on drift.

## Current validation limits

The measurements below predate the current physics changes. See [physics status](BLACKHOLE-PHYSICS-STATUS.md) for the validated quantities.

## Accuracy labels

Preset accuracy covers the whole scene. Radio false colour, procedural structures and cinematic settings carry the artistic label.

**About the EHT numbers.** The quoted Sgr A* and M87* figures (masses, shadows, inclinations) come from the Event Horizon Telescope, whose images are *reconstructed interferometric radio observations at a 1.3 mm wavelength*, not visible-light photographs. The presets are visualisations **inspired by those observations and by the models they constrain**, not renderings of the radio data; the rendered colours are a display choice, not physical wavelengths mapped to RGB. The same applies to the `ton-618` and `quasar*` luminosity and mass claims: they are quoted from the literature to set scale and are labelled `artistic`, so nothing in the rendering is a measurement.

| Preset | Accuracy | What it shows | Numbers used |
|---|---|---|---|
| sagittarius-a-star | artistic | orange crescent from approximate radio emission, nominally 30 degrees from the pole | 4.0e6 solar masses in the preset, shadow about 52 microarcseconds in EHT 2022, mass and distance estimates in GRAVITY 2019 |
| m87-star | artistic | approximate radio crescent and jet, nominally 17 degrees from the disk normal | 6.5e9 solar masses, 16.8 Mpc and emission-ring diameter about 42 microarcseconds (EHT 2019). Spin 0.94 and nominal jet inclination 17° follow the model library and viewing geometry in [EHT Paper V](https://doi.org/10.3847/2041-8213/ab0f43). |
| ton-618 | artistic | hyperluminous quasar: enormous disk, twin jets, dusty torus | published mass and luminosity estimates motivate the display scale. The renderer mass remains on auto |
| quasar | artistic | bright disk and twin jets, viewed above the disk plane | unified model (Antonucci 1993, Urry and Padovani 1995) |
| quasar-edge-on | artistic | the same nucleus seen through the torus plane: disk hidden, jets to the sides | same |
| blazar | artistic | jet pointing at us, strong beaming, disk face-on | Urry and Padovani 1995 |
| microquasar | artistic | stellar-mass hole, small hot disk, faint jet; the blue supergiant companion and its gas stream are opt-in with `--companion=1` | Cygnus X-1: 21.2 and 40.6 solar masses, inclination 27 degrees, 2.2 kpc, period 5.6 d (Miller-Jones 2021); the real system is wind fed, so the stream is drawn for effect; with `--companion=1` the star and stream are traced along the same bent rays as the disk |
| kerr | artistic | Faithful thin-disk ray geometry and shadow with Kerr enabled. Flux and composition stay artistic. | Prograde ISCO at 0.619 rs. Weak auto mode uses the Schwarzschild shadow and a 1.001 rs edge. |
| binary | artistic | two holes with minidisks inside a circumbinary ring, mutual lensing, gravitational-wave ripples | Kepler orbit; see `BLACKHOLE-SCENES-DESIGN.md` |
| binary-quasars | artistic | a feeding supermassive pair in faithful colors, mass ratio 0.35, seen from above | OJ 287 as the motivating candidate |
| merger | artistic | inspiral, coalescence of the shadows, ringdown, the disk refilling; no flash (vacuum mergers emit no light) | Peters 1964 inspiral, GW150914 energy budget |
| tidal-disruption | artistic | a star torn apart at pericenter; the debris wraps into a flaring disk | Barker's equation, fallback ~ t^(-5/3) |
| galaxy-zoom | artistic | a dive from a whole spiral galaxy to the hole in its nucleus | exponential disk, logarithmic arms, Gaussian bulge |
| three-body | artistic | three equal holes on the figure-eight choreography | Moore 1993, Chenciner and Montgomery 2000 |
| psychedelic | artistic | the psychedelic palette cross-fading to synthwave | art direction |
| corona | artistic | single hole with a hot, optically thin corona halo around the inner flow, disk kept; thermal palette | Comptonisation above thin disks (Sunyaev and Titarchuk 1980, Titarchuk 1994); procedural Gaussian in ISCO units, not a plasma simulation |

`inclination` in the files is the elevation above the disk plane, so "30 degrees from the pole" is 60. New extras used by presets: `disk-outer` (disk size in r_s), `jet-length`, `torus` (opacity of the dusty ring, a straight-ray approximation) and `companion` (a hot blue supergiant on a tidally stretched orbit and its Roche-lobe stream into the disk edge, lensed and occluded with the rest of the scene; artistic; off by default in every preset, including microquasar). The `eht` palette (Event Horizon Telescope false color) is the seventh palette.

## Accretion-flow presets

| Preset | Accuracy | Notes |
|---|---|---|
| thick-torus | artistic | **Grounded** in qualitative geometrically thick accretion flows; the preset uses the procedural radio volume with a thicker emission region and EHT false colour. It sets disk inclination to 55 degrees. |
| riaf | artistic | **Grounded** in the qualitative radiatively inefficient accretion flow picture; its emissivity and thickness are **approximations**, while palette and visual balance are **artistic**. Uses the procedural radio volume with a broad emission region and a disk inclination of 50 degrees. |
| dark-lens | artistic | **Grounded** in the Schwarzschild capture shadow and gravitational lensing already rendered by the shader. Background stars and their presentation are procedural; suppressing the flow is an artistic choice. Sets `disk-emission=0`, leaving the shadow and lensed star field visible without a disk silhouette. |

The torus, RIAF, and spherical modes are procedural approximations, not GRMHD. Ray integration remains Schwarzschild-like. `turbulence` adds procedural, advected domain-warped noise to the flow's emission; it is a visual approximation, not a fluid simulation, and is disabled by default.

## Corona presets

The corona is its own component (not the disk, not a post-process bloom): the hot, optically thin gas above the inner flow, controllable independently via `corona`, `corona-extent` and `corona-temperature`.

| Preset | Accuracy | Notes |
|---|---|---|
| corona | artistic | **Grounded** in the qualitative picture of a Comptonising corona above a thin disk (Sunyaev and Titarchuk 1980; Titarchuk 1994; the coronal hard component is separable from the disk per NuSTAR reverberation, Zauderer et al. 2019). Its emissivity and extent are an **approximation** - a radial/vertical Gaussian in ISCO units with a blackbody-locus colour, not Comptonisation or any plasma simulation. Palette, inclination and camera are **artistic**. Single scene, thermal palette, corona 1, extent 0.8, temperature 1.8, disk kept. |

`corona` is a 0 to 2 multiplier (default 0, off) for the halo; `corona-extent` (0 to 4, default 0.6) its radial reach in ISCO units; `corona-temperature` (1 to 3, default 1.6) its colour temperature. Because the corona is a separate component it is not gated by `disk-emission`, but it is occluded by the capture shadow and attenuated by the disk it passes through, and it shares the exposure/tone-map path with the disk. `docs/BLACKHOLE-OPTIONS.md` documents the keys and their ranges.

## Geometry presets

Two presets pin the viewing geometry. Unlike the older presets they pin `disk-inclination` (and the disk position angle) instead of leaving the orientation on the per-launch draw, so a run is reproducible frame for frame.

| Preset | Accuracy label | How grounded | What it shows | Numbers used |
|---|---|---|---|---|
| schwarzschild | artistic | **grounded**: the metric, the shadow radius and the ISCO are exact for a non-rotating hole; only the disk emission is artistic | a non-rotating hole seen 60 degrees from the disk normal: round shadow, the lensed far side of the disk arching over it, Doppler-asymmetric brightness (the orbiting disk beams even at black-hole spin 0) | Schwarzschild 1916; shadow critical impact parameter 3√3/2 r_s; innermost stable circular orbit 3 r_s (Bardeen, Press and Teukolsky 1972). Spin is 0, so the spin-dependent edge and speed are exact rather than approximated. |
| thin-disk-relativistic | artistic | **approximation**: the disk model, beaming and redshift are the textbook relativistic ones, but the ray tracing is Schwarzschild with a spin-dependent inner edge and pattern speed | a thin disk seen 75 degrees from the disk normal in the thermal palette: the approaching side bright and blue-shifted, the receding side dim and red, the lensed underside of the far disk visible above and below the shadow | Novikov and Thorne 1973 thin-disk model; Doppler beaming and gravitational redshift in the relativistic limit as in Luminet 1979. Spin 0.6 sets the prograde ISCO and increases pattern speed. The shadow stays circular. |

Both presets use the shifted Planck palette and single-hole coordinate delay.

Both spinning thin-disk presets pin prograde rotation.

## Screenshots

`docs/blackhole/presets-*.jpg`: the eight original presets at four times each.

## GPU classes and measured performance

Every preset declares `min-gpu-class` (the weakest GPU class that still runs it at the bar of 30 fps with a 95th percentile frame time under 40 ms) and `measured`. Classes: `weak` (Intel UHD 630 reference), `mid` (Mali-G720 reference), `strong` (Radeon Pro 5500M, RTX 2060 class). The class comes from `NCZ_GPU_CLASS` when the launcher sets it (from its calibration), otherwise from GL_RENDERER (Intel and CPU renderers weak, Mali mid, everything else strong).

Weak-class defaults (used unless the user sets the options): render scale 0.5 (960x540 upscaled to 1080p by the compositor), the ray-step budget at its lowest, no bloom, half the nebula and star density, torus opacity x0.6. Measured on PEGASUS (Intel UHD 630, Mesa iris, 1920x1080, clean timing, 26 s per run, no readbacks):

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
| kerr | 53, 19.2 ms (pre-Kerr) | 60 (pre-Kerr) | 60 (pre-Kerr) | weak |
| dark-lens | unmeasured | unmeasured | unmeasured | unmeasured |
| riaf | unmeasured | unmeasured | unmeasured | unmeasured |
| thick-torus | unmeasured | unmeasured | unmeasured | unmeasured |
| m87-jet | unmeasured | unmeasured | unmeasured | unmeasured |
| no-doppler | unmeasured | unmeasured | unmeasured | unmeasured |

The eight original presets and Black Hole itself clear the bar on the weakest reference GPU at the weak-class defaults, so all are `weak`. The five presets added in Stages 3-4 (`dark-lens`, `riaf`, `thick-torus`, `m87-jet`, `no-doppler`) are **unmeasured**: the volumetric flow they add (or their jet/doppler paths) is per-step ray work that has not yet been measured on the weak reference GPU, so they are `unmeasured` in every cell of the table above. They are opt-in and not defaults. Each inherits the blackhole renderer's requirements, and none becomes a default until it has been measured on the reference GPUs. The RTX 2060 was not measured here. The `kerr` row was measured **before Kerr ray tracing**; Kerr-on frame time on Mali/Panthor and T2 (including the `NCZ_SAVER_AUTO_FPS` 15 fps lock-screen case) has not been measured, so the 60 fps claim does not carry over to Kerr-on runs. The observer readback Kerr adds now rides the bake cadence instead of a 0.5 s timer, and the bake itself is load-independent (no wall-clock budget for captures; calibrated interactive budget; prompt cancellation on dismissal). Scene presets (2026-09-29, `--scene`). On PEGASUS these were measured with the weak-class light mode; on Mali-G720 (O6N, mali_kbase) with the rich mode that the mid class uses, with light mode for comparison; and on the RTX 2060 via per-process PRIME offload. Runs were 26 s with seed 42 and no readbacks. The merger, TDE and galaxy runs start 35, 40 and 30 s into their cycle, so they cover the heavy phases:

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
| m87-jet | M87-inspired spin-axis jet with a high initial camera elevation. The single-hole ray path samples a procedural jet. |
| no-doppler | **Artistic** diagnostic preset: thermal palette with the Doppler colour shift and asymmetry disabled. |

Single-hole Doppler shift uses the local orbital velocity and photon direction. Jet emission is procedural.

## Inclination sweep

| Preset | Notes |
|---|---|
| sweep | **Artistic** camera preset: the sweep is a camera path (fixed azimuth and distance, cosine-eased inclination from about 15 to 90 degrees), not a physical model; **Grounded** in the existing Schwarzschild shadow, lensing and thermal-palette disk, which stay physically motivated. The disk keeps its own orientation while the sky rotates around it, so the same system is seen from many viewing angles in one cycle. Uses flyby=sweep, sweep-range 75, duration 60, distance 13 to 20, thermal palette. |

`flyby=sweep` sweeps the observer inclination continuously (one full cycle per `duration`, 60 s here) with the disk orientation fixed by the per-launch draw. With `disk-inclination` left at auto the disk follows the camera as it always has; pin `disk-inclination` to freeze the disk and sweep the camera around it.
The shader computes a clamped Schwarzschild circular-orbit speed, and projects it onto the local photon direction for single-hole rays. Jets are not MHD.
## Palette and enhancement presets

| Preset | Notes |
|---|---|
| enhanced | The single hole with the 2026-09-29 review improvements bundled: `style=enhanced` (director camera, luminance tone map, disk hot spots and spiral wave, photon ring, bright stars, precessing and duty-cycled jets, burn-in drift) with the four-corner telemetry overlay on. Cost is the enhanced look, not a new scene: measured 52 fps, p95 33.6 ms on the UHD 630 at the weak-class defaults and 60 fps on Mali-G720 and RTX 2060. |
| ember | Warm blackbody hybrid with reduced Doppler and redshift, a black shadow, and visible foreground disk emission. A narrow camera sweep around a 45° setting, with spin 0.6. Select Ember explicitly as a preset, palette, or cycle entry. |
| frost | Cool blackbody hybrid with reduced Doppler and redshift, a black shadow, and visible foreground disk emission. A narrow camera sweep around a 45° setting, with spin 0.7 and disk streaks 0.6. |
| cygnus | The `cygnus` palette (NCZ-OS 26.10 magenta #E0309E and cyan #22D3EE on violet-black #0B0714) with the enhanced bundle above it and the director camera. Same cost as `enhanced`: the palette only changes colours. |
