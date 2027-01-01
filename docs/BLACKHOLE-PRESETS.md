# Black Hole presets

A preset is a named bundle of Black Hole options. Run one with `blackhole_gles3 --preset=ID`; list them with `blackhole_gles3 --list-presets` (id, name, accuracy, description); see what a run will use with `--print-config`.

Precedence, lowest to highest: built-in defaults, `blackhole.conf`, **the preset**, `NCZ_BLACKHOLE_<OPTION>` environment, command line. An explicit preset beats the saved defaults, and anything you set on the command line or in the environment still wins (`--preset=kerr --spin=0.7` is Kerr with spin 0.7). An unknown preset id is reported and ignored.

The scene is the exception. A preset that shows another scene than the one you chose is left out as a whole, because its mass, camera and colors belong to its own scene: with `scene=binary` and `preset=ton-618` in `blackhole.conf` you get the binary. The settings windows keep whichever of the two you picked last, so choosing a scene turns such a preset off and choosing the preset brings its scene. With nothing chosen the scene is random and no preset is used.

## Files

* Sources of truth: `assets/screensaver-chooser/options/presets/blackhole/<id>.conf`, installed to `/usr/share/ncz-screensavers/presets/blackhole/`. Also searched: `$NCZ_PRESET_DIR`, `~/.local/share/ncz-screensavers/presets/blackhole/`, so users can add their own.
* Format (key file): a `[preset]` section with `name`, `description`, `accuracy` (`faithful` or `artistic`) and `sources`; then a `[blackhole]` section of option values. The generator validates every value against `options/blackhole.tsv` (type, range, choices).
* `[preset]` section keys: the required `name`, `description`, `accuracy`, `sources`, `min-gpu-class` (`weak`, `mid` or `strong`) and `measured`; plus the optional `randomize=off`, which opts the preset out of the `randomize` catalogue roll (`preset_randomize_off` in `src/blackhole_randomize.c`; the explicit palette presets ember and frost declare it), and the optional `alias=<id>`, which marks a legacy id of the canonical preset `<id>` (saved settings keep resolving, the chooser lists the scene once, `tools/generate-catalog.py` skips alias rows). `tools/tests/test_blackhole_presets_doc.py` pins this key set.
* Catalog rows: `tools/generate-catalog.py` writes `assets/screensaver-chooser/presets.tsv` (installed to `/usr/share/ncz-screensavers/` and `/usr/share/ncz-screensaver-chooser/`), 9 tab-separated columns: `id` (row id, `blackhole_gles3--<preset>`), `title` ("Black Hole: M87*"), `group`, `hack` (binary id), `args` (`--preset=<id>`), `accuracy`, `description`, `min_gpu_class` (`weak`, `mid` or `strong`), `measured` (fps on the reference GPUs). `hacks.tsv` has five columns (including audio); a launcher or chooser lists these rows next to the hack rows and starts `hack args`, so each preset can be picked individually, put in the random pool or a playlist. A build test regenerates the file and fails on drift.

## Current validation limits

The measurements below predate the current physics changes. See [physics status](BLACKHOLE-PHYSICS-STATUS.md) for the validated quantities.

The `measured=` line in `sagittarius-a-star.conf` and `m87-star.conf` predates the beam and infall changes; it is left as recorded rather than re-measured. The EHT telescope blur (`eht-beam`) is off by default in both presets (maintainer decision, 2026-12-03); set `eht-beam=20` or turn on the `eht-look` toggle for the telescope-resolution look.

## Accuracy labels

Preset accuracy covers the whole scene. Radio false colour, procedural structures and cinematic settings carry the artistic label. For measurements, sources and caption controls, see the [named object library](BLACKHOLE-OBJECTS.md).

**About the EHT numbers.** The quoted Sgr A* and M87* figures (masses, shadows, inclinations) come from the Event Horizon Telescope, whose images are *reconstructed interferometric radio observations at a 1.3 mm wavelength*, not visible-light photographs. The presets are visualisations **inspired by those observations and by the models they constrain**, not renderings of the radio data; the rendered colours are a display choice, not physical wavelengths mapped to RGB. The same applies to the `ton-618` and `quasar*` luminosity and mass claims: they are quoted from the literature to set scale and are labelled `artistic`, so nothing in the rendering is a measurement.

| Preset | Accuracy | What it shows | Numbers used |
|---|---|---|---|
| sagittarius-a-star | artistic | orange crescent from approximate radio emission, nominally 30 degrees from the pole | 4.297e6 solar masses at 8,277 pc in the preset, shadow about 52 microarcseconds in EHT 2022, mass and distance from GRAVITY 2022 |
| m87-star | artistic | approximate radio crescent and jet, nominally 17 degrees from the disk normal | 6.5e9 solar masses, 16.8 Mpc and emission-ring diameter about 42 microarcseconds (EHT 2019). Spin 0.94 and nominal jet inclination 17° follow the model library and viewing geometry in [EHT Paper V](https://doi.org/10.3847/2041-8213/ab0f43). |
| ton-618 | artistic | hyperluminous quasar: feeding disk, two bright jets, infalling gas and giant stars torn apart (a Sun-like star is swallowed whole at this mass), the Solar System to scale | published mass and luminosity estimates motivate the display scale. The preset uses the estimated published mass |
| cygnus-x-1 | artistic | hot disk and faint jet around a stellar black hole | black hole mass and orbital inclination from Miller-Jones et al. 2021 |
| phoenix-a | artistic | quasar scene inspired by the active nucleus of the Phoenix cluster | McDonald et al. 2012 |
| gw150914 | artistic | inspiral, merger and ringdown | remnant mass 63.1, remnant spin 0.69 and progenitor mass ratio 30.6/35.6 from GWTC-1 (2019); the detection itself from the 2016 paper |
| quasar | artistic | gas spiraling into a bright disk, bodies torn apart, two jets, seen from just above the disk plane | unified model (Antonucci 1993, Urry and Padovani 1995) |
| quasar-edge-on | artistic | the same nucleus almost edge-on from farther away: two jets ending in hot spots and lobes | same |
| blazar | artistic | jet pointing at us, strong beaming, disk face-on | Urry and Padovani 1995 |
| microquasar | artistic | stellar-mass hole, small hot disk, faint jet; the blue supergiant companion and its gas stream are opt-in with `--companion=1` | Cygnus X-1: 21.2 and 40.6 solar masses, inclination 27 degrees, 2.2 kpc, period 5.6 d (Miller-Jones 2021); the real system is wind fed, so the stream is drawn for effect; with `--companion=1` the star and stream are traced along the same bent rays as the disk |
| kerr | artistic | Faithful thin-disk ray geometry and shadow with Kerr enabled. Flux and composition stay artistic. | Prograde ISCO at 0.619 rs. Weak auto mode uses the Schwarzschild shadow and a 1.001 rs edge. |
| binary | artistic | two holes with minidisks inside a circumbinary ring, mutual lensing, gravitational-wave ripples | Kepler orbit; see `BLACKHOLE-SCENES-DESIGN.md` |
| binary-quasars | artistic | a feeding supermassive pair in faithful colors, mass ratio 0.35, seen from above | OJ 287 as the motivating candidate |
| merger | artistic | inspiral, coalescence of the shadows, ringdown, the disk refilling; no flash (vacuum mergers emit no light) | Peters 1964 inspiral, GW150914 energy budget |
| tidal-disruption | artistic | a star with a boiling surface is drawn out toward the hole, a tongue of gas running ahead of it, and is torn apart at pericenter into a turbulent stream of hot gas and grains; the big fragments are solid tumbling bodies of rock, ice and half-molten metal, lit from the hole and crumbling as they near it, the small ones glowing knots, each on its own orbit with a trail along its path; the stream winds into a new spiral disk | Barker's equation, fallback ~ t^(-5/3); debris colour by temperature; the turbulence, the fragment orbits and their materials are art direction |
| swirl | artistic | a large disk that reads as gas spiralling in: two bright log-spiral arms of fine wound strands with dark lanes between them, dust mottling toward the rim and a hot core, in the hue of the selected palette (ember burns orange) | logarithmic-spiral arm geometry (pitch angle), art direction; not a resolved disk simulation |
| cinematic-disk | artistic | a disk that reads like a rendered still: a blackbody spectrum at the observed temperature, a white-hot inner core, a narrow emissive photon ring, two independent noise layers and a finite slab thickness so grazing views hold together | Planck spectrum and the CIE 1931 observer for the colour table; Page-Thorne thin-disk flux for the radial temperature profile; a thin-slab path-length approximation at grazing angles. Not a radiative-transfer solution |
| galaxy-zoom | artistic | a dive from a whole spiral galaxy to the hole in its nucleus | exponential disk, logarithmic arms, Gaussian bulge |
| three-body | artistic | three equal holes on the figure-eight choreography | Moore 1993, Chenciner and Montgomery 2000 |
| pulsar | artistic | a flight through the filaments of a wind nebula, past its ring, torus and jets, to a spinning neutron star with two beams, and back out; cells only | Crab pulsar: Weisskopf et al. 2000, Hester 2008, Kirk, Lyubarsky and Petri 2009; star surface after Beloborodov 2002 |
| magnetar | artistic | field lines of a neutron star twist, snap and reconnect in a giant flare; hot plasma stays trapped on them and turns with the star; cells only | SGR 1806-20: Hurley et al. 2005, Palmer et al. 2005; Thompson and Duncan 1995 |
| xray-binary | artistic | Cygnus X-1 as cells: a blue supergiant pulled into a teardrop, its focused wind, the gas stream over the inner Lagrange point, a lensed disk and small jets. With `--render=raymarch` the close view of the hole alone | masses 21.2 and 40.6 solar masses, separation 0.244 au, star radius 22.3 solar radii, period 5.6 d (Miller-Jones et al. 2021); hole and disk drawn about 13,000 times too large against the star |
| precessing-jets | artistic | SS 433 as cells: two jets that swing around and draw a corkscrew, the tilted disk, the donor star, threads of the W50 nebula | jet speed 0.26 c, cone 20 degrees, precession 162.4 d, nodding 6.3 d (Margon 1984, Eikenberry et al. 2001); light travel time as in Hjellming and Johnston 1981; disk, star and nebula not to one scale |
| colliding-winds | artistic | WR 104 as cells: hot dust from the shock between two stellar winds, wound into a spiral; no black hole | period 241.5 d, dust speed 1,220 km/s (Tuthill et al. 2008); infrared shown as visible color |
| colliding-winds-wr-140 | artistic | WR 140 as cells: nested dust shells, one for each close passage of the two stars; no black hole | period 7.93 yr, eccentricity 0.90 (Lau et al. 2022, Thomas et al. 2021); infrared shown as visible color |
| supernova-remnant | artistic | a flight into and through the shell of an exploded star: threads and knots of gas, green oxygen, red sulfur, gold silicon, violet iron, inside a broken blue outer shock; one second is one year. Fine-cell renderer only | Cassiopeia A: about 340 years old and 11,000 light-years away (Reed et al. 1995, Fesen et al. 2006, DeLaney et al. 2010, Hwang et al. 2004); element colors, contrast and the pattern itself are art direction |
| type-ia | artistic | a white dwarf draws gas from a companion through a disk, detonates off center, and the lopsided, filamentary ejecta sweep over the companion, which is stripped and survives; time runs faster as the blast grows. Fine-cell renderer only | single-degenerate channel (Whelan and Iben 1973), Roche lobe (Eggleton 1983), companion impact and the cone behind it (Marietta et al. 2000, Kasen 2010); other channels exist (two white dwarfs); colors and pace are art direction |
| wormhole | artistic | **hypothetical, never observed**: a different sky seen through the throat, then a passage to it. Ray marcher only | null geodesics of the Ellis (1973) and Morris and Thorne (1988) metric; both skies and the 2 km throat are art direction |
| core-collapse | artistic | a massive star cut open to its iron core, the collapse, the stalled shock and the explosion, down to the neutron star or black hole it leaves. Fine-cell renderer only | Burning stages, collapse and neutrino heating: Woosley and Janka 2005, Janka 2012. Shock travel time: Kistler et al. 2013. Shell thickness, element colors and pace are artistic. |
| grb | artistic | two narrow jets leave what is likely a new black hole, long or short burst, pointing in a random direction; the angle and how faint it looks are shown. Fine-cell renderer only | Collapsar: MacFadyen and Woosley 1999. Beaming: Frail et al. 2001, Guetta et al. 2005, Goldstein et al. 2016, Rouco Escorial et al. 2023. Off-axis brightness: Granot et al. 2002. Sizes and colors are artistic. |
| grb-far | artistic | a gamma-ray burst as observers see it: a short flash in a distant galaxy and a fading glow. Fine-cell renderer only | Hosts: Fruchter et al. 2006, Fong and Berger 2013. Supernova: Cano et al. 2017. Kilonova: Villar et al. 2017. The galaxy is a model. |
| grb-221009a | artistic | the brightest gamma-ray burst on record, seen from inside its jet: a swell of light, then an afterglow that cools from blue to red. Fine-cell renderer only | Burns et al. 2023, Malesani et al. 2025, LHAASO Collaboration 2023, Blanchard et al. 2024. The picture is a model; the light is held far below its real strength. |
| grb-170817a | artistic | two neutron stars merge, seen 20 degrees off the jet: gamma rays 1.7 seconds later, a kilonova from blue to red, a late afterglow. Fine-cell renderer only | Abbott et al. 2017, Mooley et al. 2018, Villar et al. 2017, Makhathini et al. 2021. The picture is a model. |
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

## Catalog object presets

The remaining objects of the [named object library](BLACKHOLE-OBJECTS.md) are
generated by `tools/bh_objects_gen.py` from `data/blackhole-objects.tsv`; do not
edit the table by hand. Scene, environment and camera are illustrative, and a
preset with no catalog mass leaves the mass off.

<!-- bh_objects_gen:begin -->
| Preset | Accuracy | What it shows | Numbers used |
|---|---|---|---|
| ngc-4889 | artistic | NGC 4889 in the Coma cluster hides a quiet black hole of roughly 20 billion suns, with a wide error bar. | 21000000000 solar masses in the preset |
| ngc-1277 | artistic | NGC 1277's black hole was once called overweight; later measurements disagree, from about 1 to 17 billion suns. | no catalog mass; mass off |
| holm-15a | artistic | Holm 15A's black hole was weighed by its stars at about 22 billion suns, among the heaviest measured. | 21600000000 solar masses in the preset |
| s5-0014-81 | artistic | S5 0014+81 is a distant blazar. A revised disk model suggests about 7.5 billion solar masses. | 7500000000 solar masses in the preset |
| oj-287 | artistic | OJ 287 flares about every 12 years; one model sees two black holes in orbit, but their masses are disputed. | no catalog mass; mass off |
| 3c-273 | artistic | 3C 273 was the first quasar identified. Its broad-line gas suggests a mass of about 260 million suns. | 260000000 solar masses in the preset |
| centaurus-a | artistic | Centaurus A, about 12 million light-years away, holds a black hole of roughly 55 million suns behind its dust lane. | 55000000 solar masses in the preset |
| ngc-1068 | artistic | NGC 1068's black hole, about 8 million suns, is hidden behind a thick dusty ring imaged in infrared. | 8000000 solar masses in the preset |
| cygnus-a | artistic | Cygnus A, a famous radio galaxy, blows two giant lobes from a black hole of about 2.5 billion suns. | 2500000000 solar masses in the preset |
| m31-star | artistic | Andromeda's black hole, about 140 million suns, is ringed by a tiny disk of young blue stars. | 140000000 solar masses in the preset |
| m104 | artistic | The Sombrero Galaxy's bright bulge hides a black hole of about 660 million suns, weighed by its stars. | 660000000 solar masses in the preset |
| uhz1 | artistic | UHZ1, seen about 470 million years after the Big Bang, may hold an early black hole; the X-ray detection is disputed. | no catalog mass; mass off |
| ghz9 | artistic | GHZ9, seen about 470 million years after the Big Bang, may host a black hole estimated at tens of millions of suns. | 48000000 solar masses in the preset |
| j0529-4351 | artistic | J0529-4351, the brightest quasar known: a black hole of about 17 billion suns, estimated to gain about a sun per day. | 17400000000 solar masses in the preset |
| poniuaena | artistic | Poniua'ena: a quasar seen 700 million years after the Big Bang, with a black hole of about 1.5 billion suns. | 1500000000 solar masses in the preset |
| apm-08279 | artistic | APM 08279+5255, a lensed quasar 12 billion years back; light echoes suggest about 10 billion suns. | 10000000000 solar masses in the preset |
| 4c-37-11 | artistic | 4C +37.11 holds two black hole cores about 24 light-years apart, slowly orbiting over an estimated 30,000 years. | no catalog mass; mass off |
| ngc-4258 | artistic | M106's black hole, about 40 million suns, is weighed by a thin disk of natural masers that also anchors cosmic distances. | 40000000 solar masses in the preset |
| ngc-4261 | artistic | NGC 4261 shows a dark dust disk around a black hole of about 1.7 billion suns, feeding two radio jets. | 1670000000 solar masses in the preset |
| ansky | artistic | Ansky woke up in 2019 and now flashes in X-rays every few days; its black hole is estimated at about a million suns. | 1000000 solar masses in the preset |
| mrk-421 | artistic | Markarian 421 aims its jet almost at Earth; its black hole is estimated at a few hundred million suns. | no catalog mass; mass off |
| ngc-1275 | artistic | Perseus A's black hole, very roughly a billion suns, blows bubbles in the hot gas of its cluster. | 800000000 solar masses in the preset |
| hercules-a | artistic | Hercules A's jets drove a shock through its cluster; the black hole behind them has not been weighed. | no catalog mass; mass off |
| ms0735 | artistic | MS 0735 holds bubbles each about 650,000 light-years wide, carved by its black hole's jets. | no catalog mass; mass off |
| ngc-3842 | artistic | NGC 3842's black hole, about 10 billion suns, outweighs what its galaxy's stars predict. | 9700000000 solar masses in the preset |
| ic-1101 | artistic | IC 1101 is one of the largest galaxies known; its black hole has never been weighed, only inferred. | no catalog mass; mass off |
| ngc-4151 | artistic | NGC 4151, a bright active galaxy, has a black hole of a few tens of millions of suns by several methods. | 37600000 solar masses in the preset |
| ulas-j1120 | artistic | ULAS J1120+0641 shines from 770 million years after the Big Bang, powered by about 1.5 to 2 billion suns. | 1520000000 solar masses in the preset |
| smss-j2157 | artistic | J2157-3602, a brilliant early quasar, holds an estimated 34 billion suns of black hole. | 34000000000 solar masses in the preset |
| h1821-643 | artistic | H1821+643, a quasar inside a galaxy cluster, has a black hole of billions of suns spinning at a moderate rate. | no catalog mass; mass off |
| cid-947 | artistic | CID-947's black hole, about 7 billion suns, weighs roughly a tenth of its whole galaxy. | 6900000000 solar masses in the preset |
| m60-ucd1 | artistic | M60-UCD1, a tiny galaxy perhaps stripped from a bigger one, seems to hold a black hole of about 21 million suns. | 21000000 solar masses in the preset |
| ngc-6240 | artistic | NGC 6240 is two galaxies merging, with two active black holes less than a few thousand light-years apart. | no catalog mass; mass off |
| m32 | artistic | M32, Andromeda's small companion, holds a black hole of about 2.5 million suns, weighed by its stars. | 2500000 solar masses in the preset |
| v404-cyg | artistic | V404 Cygni: a black hole of about 9 Suns whose 2015 outburst sent jets swinging in new directions within minutes. | 9 solar masses in the preset |
| grs-1915 | artistic | GRS 1915+105: a black hole of about 12 Suns, 28,000 light-years away, that fires blobs which seem to outrun light. | 12.4 solar masses in the preset |
| gx-339-4 | artistic | GX 339-4: a black hole of uncertain mass (about 2 to 10 Suns) that cycles through outbursts every few years. | no catalog mass; mass off |
| a0620-00 | artistic | A0620-00: a black hole of about 6.6 Suns roughly 3,457 light-years away, among the closest known. | 6.6 solar masses in the preset |
| xte-j1118 | artistic | XTE J1118+480: a black hole of roughly 7 to 8.5 Suns circled by a small star every 4 hours. | no catalog mass; mass off |
| gro-j1655 | artistic | GRO J1655-40: a black hole of about 6 Suns whose 1994 jets may or may not have looked faster than light, depending on its distance. | 6.3 solar masses in the preset |
| lmc-x1 | artistic | LMC X-1: a black hole of about 11 Suns in a neighboring galaxy, feeding on a giant star every 3.9 days. | 10.91 solar masses in the preset |
| m33-x7 | artistic | M33 X-7: an eclipsing black hole in another galaxy, recently re-estimated at about 11 Suns instead of 16. | no catalog mass; mass off |
| ic10-x1 | artistic | IC 10 X-1: a black hole orbiting a Wolf-Rayet star; its once-famous 30-solar-mass estimate is no longer trusted. | no catalog mass; mass off |
| ss-433 | artistic | SS 433: a probable black hole firing twin jets at about a quarter of light speed, wobbling in a 162-day corkscrew. | no catalog mass; mass off |
| maxi-j1820 | artistic | MAXI J1820+070: a black hole of about 6 to 9 Suns that flared brightly in 2018, roughly 9,700 light-years away. | no catalog mass; mass off |
| gaia-bh1 | artistic | Gaia BH1: a quiet black hole of about 8.7 Suns, 1,560 light-years away, betrayed only by the Sun-like star circling it. | 8.69 solar masses in the preset |
| gaia-bh2 | artistic | Gaia BH2: an unseen black hole of about 9 Suns tugging a red giant around a 3.5-year orbit. | 8.9 solar masses in the preset |
| gaia-bh3 | artistic | Gaia BH3: a dormant black hole of about 31 Suns, 1,900 light-years away, with an ancient star on a 12-year orbit. | 31.11 solar masses in the preset |
| xte-j1550 | artistic | XTE J1550-564: a black hole of about 9 Suns with a small companion on a 37-hour orbit. | 9.1 solar masses in the preset |
| grs-1124 | artistic | Nova Muscae 1991: a black hole of about 11 Suns whose 1991 outburst lasted eight months. | 11 solar masses in the preset |
| cyg-x3 | artistic | Cygnus X-3: a compact object, black hole or neutron star, buried in the wind of a Wolf-Rayet star. | 2.4 solar masses in the preset |
| gs-2000 | artistic | GS 2000+25: a black hole of roughly 5.5 to 9 Suns stripping a small orange star. | no catalog mass; mass off |
| 1e-1740 | artistic | 1E 1740.7-2942: a probable black hole near the Galaxy's center with twin radio jets. | no catalog mass; mass off |
| gro-j0422 | artistic | GRO J0422+32: possibly one of the lightest black holes known, about 3 to 4 Suns, though estimates vary. | no catalog mass; mass off |
| ogle-2011-blg-0462 | artistic | OGLE-2011-BLG-0462: a lone black hole of about 6 to 8 Suns, found only by how it bent a distant star's light. | 7.15 solar masses in the preset |
| xte-j1650 | artistic | XTE J1650-500: a black hole of perhaps 4 to 7 Suns with a companion on a 7.7-hour orbit. | no catalog mass; mass off |
| 4u-1543 | artistic | 4U 1543-47: a black hole of about 8 to 10 Suns orbiting a hot A-type star about every 27 hours. | no catalog mass; mass off |
| v4641-sgr | artistic | V4641 Sgr: a black hole of about 6.4 Suns paired with a hot blue giant star. | 6.4 solar masses in the preset |
| igr-j17091 | artistic | IGR J17091-3624: a likely black hole whose X-rays pulse in a steady 'heartbeat' rhythm. | no catalog mass; mass off |
| sn-1997d | artistic | SN 1997D: a faint supernova that may have left a black hole behind; none has been seen directly. | no catalog mass; mass off |
| w49b | artistic | W49B: a young supernova remnant that may hide a black hole, or may have come from a white dwarf explosion. | no catalog mass; mass off |
| cxou-j132527 | artistic | In Centaurus A, a brief X-ray flare that may mark a black hole feeding on a hidden companion. | no catalog mass; mass off |
| gro-j1719 | artistic | GRO J1719-24: a black hole of about 6 Suns, its orbit recently measured at 6.7 hours. | 6.4 solar masses in the preset |
| lb-1 | artistic | LB-1 appears to pair a stripped star with a Be star. The black hole shown is hypothetical. | no catalog mass; mass off |
| lmc-x3 | artistic | LMC X-3: a black hole of about 7 Suns in the Large Magellanic Cloud, spinning slowly by current estimates. | 6.98 solar masses in the preset |
| ngc300-x1 | artistic | NGC 300 X-1: a black hole of perhaps 17 Suns orbiting a Wolf-Rayet star in another galaxy; mass still uncertain. | 17 solar masses in the preset |
| maxi-j1659 | artistic | MAXI J1659-152: a black hole of roughly 3 to 7.5 Suns with a companion whipping around every 2.4 hours. | no catalog mass; mass off |
| gs-1354 | artistic | GS 1354-64: a black hole confirmed by its companion's orbital motion, which repeats every 2.5 days. | no catalog mass; mass off |
| gw151226 | artistic | A lighter pair, about 14 and 8 suns, whose signal chirped for about a second and hinted that at least one hole was spinning. | 20.5 solar masses in the preset |
| gw170104 | artistic | Two black holes of about 31 and 20 suns merged about a gigaparsec away; their spins were probably not both aligned. | 48.9 solar masses in the preset |
| gw170608 | artistic | One of the lightest black hole pairs seen merging, about 11 and 8 suns, similar to black holes found in our own galaxy. | 17.8 solar masses in the preset |
| gw170814 | artistic | Black holes of about 30.5 and 25.3 suns merged in the first such event seen by three detectors. | 53.2 solar masses in the preset |
| gw190412 | artistic | A lopsided pair: a black hole of about 30 suns swallowed one of about 8, and the signal carried extra higher harmonics. | 37.3 solar masses in the preset |
| gw190521 | artistic | A brief burst from black holes of an estimated 85 and 66 suns that formed a hole of about 140 suns; the masses depend on the model used. | 142 solar masses in the preset |
| gw190814 | artistic | Objects of about 23.2 and 2.59 suns merged. The lighter one could be a neutron star or a black hole. | 25.6 solar masses in the preset |
| gw230529 | artistic | Objects of about 3.6 and 1.4 suns merged, probably a low-mass black hole and a neutron star. | no catalog mass; mass off |
| gw231123 | artistic | Two likely fast-spinning black holes of about 137 and 101 suns merged. The masses depend on the waveform model. | 222 solar masses in the preset |
| gw250114 | artistic | Black holes of about 34 and 32 suns merged. The signal let researchers test Hawking's horizon area law. | 62.7 solar masses in the preset |
| hlx-1 | artistic | A flaring X-ray source in another galaxy, likely a black hole of thousands of suns, though its mass is still uncertain. | no catalog mass; mass off |
| omega-cen-imbh | artistic | Seven stars racing near the heart of Omega Centauri suggest a black hole of at least 8,200 suns sits there unseen. | no catalog mass; mass off |
| m82-x1 | artistic | X-ray flickers from a source in galaxy M82 suggest a black hole of about 400 suns, if the timing scales as assumed. | no catalog mass; mass off |
| ngc205-imbh | artistic | The core of Andromeda's small companion M110 may hold a black hole of a few thousand suns; the evidence is still weak. | no catalog mass; mass off |
| g1-imbh | artistic | A giant star cluster in Andromeda might hide a black hole of about 20,000 suns, but other studies dispute it. | no catalog mass; mass off |
| at2022cmc | artistic | A star torn apart by a distant giant black hole launched a jet pointed nearly at Earth, seen from redshift about 1.2. | no catalog mass; mass off |
| tde-first-context | artistic | In 1988 Martin Rees predicted that stars wandering too close to giant black holes would be torn apart and briefly light up. | no catalog mass; mass off |
| sdss-j1201-30 | artistic | A flare in a quiet galaxy is consistent with a star torn apart. Dips may indicate a second black hole. | no catalog mass; mass off |
| pg1302-102 | artistic | A quasar that seemed to brighten every five years, possibly two giant black holes in a tight orbit; newer data cast doubt. | no catalog mass; mass off |
| sdss-j1502-1115 | artistic | Two merging galaxies each host an active black hole; a claimed third, very close companion may be just jet hotspots. | no catalog mass; mass off |
| gaia-bh4 | artistic | Gaia BH4: a dormant black hole of about 8.9 Suns, 2,460 light-years away, orbited by a Sun-like star every 1.9 days. | 8.89 solar masses in the preset |
| gaia-bh5 | artistic | Gaia BH5: a dormant black hole of about 12.8 Suns, 4,630 light-years away, orbited by a red dwarf every 3.2 years. | 12.84 solar masses in the preset |
| gaia-bh6 | artistic | Gaia BH6: a dormant black hole of about 9.8 Suns, 2,610 light-years away, orbited by a hot subdwarf every 8.1 years. | 9.8 solar masses in the preset |
| gaia-bh7 | artistic | Gaia BH7: a dormant black hole of about 14.3 Suns, 6,910 light-years away, orbited by a Sun-like star every 5.0 years. | 14.3 solar masses in the preset |
| gaia-bh8 | artistic | Gaia BH8: a dormant black hole of about 11.0 Suns, 4,970 light-years away, orbited by a Sun-like star every 5.0 years. | 11.01 solar masses in the preset |
| gaia-bh9 | artistic | Gaia BH9: a dormant black hole of about 10.2 Suns, 8,580 light-years away, orbited by an orange dwarf every 3.7 years. | 10.23 solar masses in the preset |
| gaia-bh10 | artistic | Gaia BH10: a dormant black hole of about 8.9 Suns, 7,430 light-years away, orbited by a hot subdwarf every 5.0 years. | 8.88 solar masses in the preset |
| gaia-bh11 | artistic | Gaia BH11: a dormant black hole of about 7.9 Suns, 3,720 light-years away, orbited by an orange dwarf every 164.1 days. | 7.87 solar masses in the preset |
| gaia-bh12 | artistic | Gaia BH12: a dormant black hole of about 9.4 Suns, 1,790 light-years away, orbited by a Sun-like star every 4.9 years. | 9.4 solar masses in the preset |
| gaia-bh13 | artistic | Gaia BH13: a dormant black hole of about 6.0 Suns, 7,030 light-years away, orbited by a star every 3.1 years. | 6.03 solar masses in the preset |
| gaia-bh14 | artistic | Gaia BH14: a dormant black hole of about 9.7 Suns, 5,880 light-years away, orbited by a star every 3.4 years. | 9.74 solar masses in the preset |
| gaia-bh15 | artistic | Gaia BH15: a dormant black hole of about 37.4 Suns, 8,840 light-years away, orbited by a red giant every 7.2 years. | 37.4 solar masses in the preset |
| gaia-bh16 | artistic | Gaia BH16: a dormant black hole of about 7.6 Suns, 2,640 light-years away, orbited by an orange dwarf every 2.5 years. | 7.59 solar masses in the preset |
| gaia-bh17 | artistic | Gaia BH17: a dormant black hole of about 7.8 Suns, 2,550 light-years away, orbited by a star every 21.6 days. | 7.82 solar masses in the preset |
| gaia-bh18 | artistic | Gaia BH18: a dormant black hole of about 17.2 Suns, 3,620 light-years away, orbited by a Sun-like star every 5.2 years. | 17.23 solar masses in the preset |
| gaia-bh19 | artistic | Gaia BH19: a dormant black hole of about 7.0 Suns, 3,970 light-years away, orbited by an orange dwarf every 622.0 days. | 7.05 solar masses in the preset |
| gaia-bh20 | artistic | Gaia BH20: a dormant black hole of about 7.8 Suns, 3,920 light-years away, orbited by an orange dwarf every 586.0 days. | 7.82 solar masses in the preset |
| gaia-bh21 | artistic | Gaia BH21: a dormant black hole of about 10.2 Suns, 649 light-years away, orbited by a white dwarf every 172.8 days. | 10.24 solar masses in the preset |
| gaia-bh22 | artistic | Gaia BH22: a dormant black hole of about 12.1 Suns, 3,120 light-years away, orbited by an orange dwarf every 104.2 days. | 12.14 solar masses in the preset |
| gaia-bh23 | artistic | Gaia BH23: a dormant black hole of about 7.5 Suns, 4,470 light-years away, orbited by an orange dwarf every 5.9 years. | 7.49 solar masses in the preset |
| gaia-bh24 | artistic | Gaia BH24: a dormant black hole of about 9.2 Suns, 4,910 light-years away, orbited by a Sun-like star every 5.8 years. | 9.16 solar masses in the preset |
| gaia-bh25 | artistic | Gaia BH25: a dormant black hole of about 7.4 Suns, 4,730 light-years away, orbited by an orange dwarf every 3.8 years. | 7.37 solar masses in the preset |
| gaia-bh26 | artistic | Gaia BH26: a dormant black hole of about 8.1 Suns, 960 light-years away, orbited by an orange dwarf every 5.4 years. | 8.13 solar masses in the preset |
| maxi-j1305 | artistic | MAXI J1305-704: a black hole of about 9 Suns, 24,000 light-years away, circled by an early K star every 9.5 hours. | 8.9 solar masses in the preset |
| xte-j1859 | artistic | XTE J1859+226: a black hole of about 8 Suns, 41,000 light-years away, circled by a K dwarf every 6.6 hours. | 7.8 solar masses in the preset |
| grs-1009 | artistic | GRS 1009-45: a black hole of at least 4 Suns, 12,000 light-years away, circled by a K dwarf every 6.8 hours. | no catalog mass; mass off |
| h1705-250 | artistic | H 1705-250: a black hole of roughly 5 to 8 Suns, 28,000 light-years away, circled by a K dwarf every 12.5 hours. | no catalog mass; mass off |
| gaia-bh27 | artistic | Gaia BH27 is an unconfirmed black hole candidate with a white dwarf. The discovery report and independent reanalysis await peer review. | 8.9 solar masses in the preset |
| maxi-j1744-294 | artistic | MAXI J1744-294: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j151857-0-572147 | artistic | Swift J151857.0-572147: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j1727-8-1613 | artistic | Swift J1727.8-1613: a black hole confirmed by its companion's orbit, at least 3.1 times the mass of the Sun. | no catalog mass; mass off |
| maxi-j1803-298 | artistic | MAXI J1803-298: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| at-2019wey | artistic | AT 2019wey: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| maxi-j0637-430 | artistic | MAXI J0637-430: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| maxi-j1348-630 | artistic | MAXI J1348-630: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j1728-9-3613 | artistic | Swift J1728.9-3613: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| maxi-j1810-222 | artistic | MAXI J1810-222: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| maxi-j1631-479 | artistic | MAXI J1631-479: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| maxi-j1813-095 | artistic | MAXI J1813-095: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j1658-2-4242 | artistic | Swift J1658.2-4242: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| maxi-j1535-571 | artistic | MAXI J1535-571: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| igr-j17454-2919 | artistic | IGR J17454-2919: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| igr-j17451-3022 | artistic | IGR J17451-3022: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| maxi-j1828-249 | artistic | MAXI J1828-249: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j1753-7-2544 | artistic | Swift J1753.7-2544: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j174510-8-262411 | artistic | Swift J174510.8-262411: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j1910-2-0546 | artistic | Swift J1910.2-0546: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| maxi-j1836-194 | artistic | MAXI J1836-194: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| maxi-j1543-564 | artistic | MAXI J1543-564: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j1357-2-0933 | artistic | Swift J1357.2-0933: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1752-223 | artistic | XTE J1752-223: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1652-453 | artistic | XTE J1652-453: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j1539-2-6227 | artistic | Swift J1539.2-6227: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j1842-5-1124 | artistic | Swift J1842.5-1124: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j174540-2-290005 | artistic | Swift J174540.2-290005: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| igr-j17497-2821 | artistic | IGR J17497-2821: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1817-330 | artistic | XTE J1817-330: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1726-476 | artistic | XTE J1726-476: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1818-245 | artistic | XTE J1818-245: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j1753-5-0127 | artistic | Swift J1753.5-0127: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| igr-j17098-3628 | artistic | IGR J17098-3628: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1720-318 | artistic | XTE J1720-318: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1908 | artistic | XTE J1908+094: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| sax-j1711-6-3808 | artistic | SAX J1711.6-3808: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j2012 | artistic | XTE J2012+381: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1748-288 | artistic | XTE J1748-288: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1755-324 | artistic | XTE J1755-324: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| grs-1737-31 | artistic | GRS 1737-31: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| grs-1739-278 | artistic | GRS 1739-278: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1856 | artistic | XTE J1856+053: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| grs-1730-312 | artistic | GRS 1730-312: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| gs-1734-275 | artistic | GS 1734-275: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| exo-1846-031 | artistic | EXO 1846-031: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| slx-1746-331 | artistic | SLX 1746-331: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| h-1743-322 | artistic | H 1743-322: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| 3a-1524-617 | artistic | 3A 1524-617: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| 4u-1755-338 | artistic | 4U 1755-338: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| 4u-1630-472 | artistic | 4U 1630-472: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| cen-x-2 | artistic | Cen X-2: an X-ray transient that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| grs-1758-258 | artistic | GRS 1758-258: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| maxi-j1727-203 | artistic | MAXI J1727-203: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1812-182 | artistic | XTE J1812-182: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| igr-j18175-1530 | artistic | IGR J18175-1530: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1901 | artistic | XTE J1901+014: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| maxi-j1848-015 | artistic | MAXI J1848-015: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| igr-j18539-0727 | artistic | IGR J18539+0727: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| 4u-1957-115 | artistic | 4U 1957+115: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| mwc-656 | artistic | MWC 656 was called the first Be star with a black hole; newer spectra point to a hot star of about 1.5 Suns instead. | no catalog mass; mass off |
| cl-cam | artistic | Cl Cam: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| igr-j11321-5311 | artistic | IGR J11321-5311: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1637-498 | artistic | XTE J1637-498: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j1713-4-4219 | artistic | Swift J1713.4-4219: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| igr-j17177-3656 | artistic | IGR J17177-3656: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| swift-j1729-5-3223 | artistic | Swift J1729.5-3223: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| xte-j1719-291 | artistic | XTE J1719-291: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| igr-j17285-2922 | artistic | IGR J17285-2922: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| ks-1739-304 | artistic | KS 1739-304: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| 1a-1742-289 | artistic | 1A 1742-289: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| cxou-j174805-0-244643 | artistic | CXOU J174805.0-244643: an X-ray binary that is a candidate black hole, with no measured mass yet. | no catalog mass; mass off |
| gaia18ajz | artistic | Gaia18ajz: a candidate lone black hole of about 5 Suns, 1.14 kpc (3,718 light-years) away, found only by microlensing. | 4.9 solar masses in the preset |
| ngc-1600 | artistic | NGC 1600, a fairly isolated galaxy, hosts a black hole of about 17 billion suns. | 17000000000 solar masses in the preset |
| ngc-6166 | artistic | NGC 6166 rules the Abell 2199 cluster, but its black hole's mass is unsettled. | no catalog mass; mass off |
| abell-1201-bcg | artistic | Abell 1201: a lensed background galaxy bends near a black hole of roughly 33 billion suns. | 32700000000 solar masses in the preset |
| abell-2261-bcg | artistic | Abell 2261's huge flat core hints at a 10 billion sun black hole no one has found. | 10000000000 solar masses in the preset |
| cosmic-horseshoe | artistic | The Cosmic Horseshoe's galaxy bends starlight into a ring and hides about 36 billion suns. | 36300000000 solar masses in the preset |
| j0313-1806 | artistic | J0313-1806: already 1.6 billion suns heavy 670 million years after the Big Bang. | 1600000000 solar masses in the preset |
| ulas-j1342 | artistic | ULAS J1342+0928: about 780 million suns, 690 million years after the Big Bang. | 780000000 solar masses in the preset |
| j0100-2802 | artistic | J0100+2802: a very bright quasar with about 10 billion suns less than 1 billion years in. | 10000000000 solar masses in the preset |
| j1148-5251 | artistic | J1148+5251: a redshift 6.4 quasar with about 3 billion suns, shining near its limit. | 3000000000 solar masses in the preset |
| gn-z11 | artistic | GN-z11 at redshift 10.6 may hold a 1.6 million sun black hole feeding very fast. | 1580000 solar masses in the preset |
| ceers-1019 | artistic | CEERS 1019 at redshift 8.7 holds a black hole of about 9 million suns, feeding fast. | 8900000 solar masses in the preset |
| m81-star | artistic | M81*, a nearby quiet nucleus of about 80 million suns with a small jet that wobbles. | 80000000 solar masses in the preset |
| circinus-nucleus | artistic | Circinus hides a 1.7 million sun black hole in a warped, edge-on disk of water masers. | 1700000 solar masses in the preset |
| ngc-4649 | artistic | M60 in Virgo holds a black hole of about 4.7 billion suns, weighed by its stars. | 4700000000 solar masses in the preset |
| ngc-3115 | artistic | NGC 3115's black hole, about 890 million suns, is where X-rays first traced inflow. | 890000000 solar masses in the preset |
| m84 | artistic | M84's black hole, about 850 million suns, weighed from a small spinning gas disk. | 850000000 solar masses in the preset |
| 3c-279 | artistic | 3C 279 aims its jet almost straight at us, so blobs seem to move faster than light. | 790000000 solar masses in the preset |
| ngc-4395 | artistic | NGC 4395's small active black hole: 10 thousand or 400 thousand suns? Still argued. | no catalog mass; mass off |
| 47-tuc-imbh | artistic | 47 Tucanae's black hole: one claim says 2,300 suns, star motions say under 578. | no catalog mass; mass off |
| irs-13e | artistic | IRS 13E, a tight clump of hot stars near our central black hole, may hide a small one. | no catalog mass; mass off |
| 3xmm-j2150 | artistic | An off-center star cluster lit up when a black hole of tens of thousands of suns fed. | no catalog mass; mass off |
| swift-j1644 | artistic | Swift J1644+57: a shredded star fed a dormant black hole that fired a jet at us. | no catalog mass; mass off |
| asassn-14li | artistic | ASASSN-14li: a nearby torn-apart star whose X-rays flickered every 131 seconds. | 1900000 solar masses in the preset |
| at2019dsg | artistic | AT2019dsg: a shredded star that may have sent a high-energy neutrino our way. | 30000000 solar masses in the preset |
| at2018hyz | artistic | AT2018hyz: a torn star built a disk fast, then launched a radio outflow two years later. | 3550000 solar masses in the preset |
| ps1-10jh | artistic | PS1-10jh: a black hole of about 2 million suns stripped a helium-rich star core. | 1900000 solar masses in the preset |
| vfts-243 | artistic | VFTS 243: a quiet black hole of about 10 suns circling a hot young star in the LMC. | 10.1 solar masses in the preset |
| ngc-3201-bh1 | artistic | NGC 3201 BH1: at least 4.5 suns, unseen, swinging a sun-like star every 167 days. | no catalog mass; mass off |
| ngc-3201-bh2 | artistic | NGC 3201 BH2: at least 7.7 suns, unseen, whipping a small star round every 2.2 days. | no catalog mass; mass off |
| gw230814 | artistic | Black holes of about 34 and 30 suns merged in one of the loudest signals yet heard. | 59.2 solar masses in the preset |
<!-- bh_objects_gen:end -->

## Screenshots

`docs/blackhole/presets-*.jpg`: the eight original presets at four times each.

## GPU classes and measured performance

Every preset declares `min-gpu-class` (the weakest GPU class that still runs it at the bar of 30 fps with a 95th percentile frame time under 40 ms) and `measured`. Classes: `weak` (Intel UHD 630 reference), `mid` (Mali-G720 reference), `strong` (Radeon Pro 5500M, RTX 2060 class). The class comes from `NCZ_GPU_CLASS` when the launcher sets it (from its calibration), otherwise from GL_RENDERER (Intel and CPU renderers weak, Mali mid, everything else strong).

Weak-class defaults (used unless the user sets the options): render scale 0.5 (960x540 upscaled to 1080p by the compositor), the ray-step budget at its lowest, no bloom, half the nebula and star density, torus opacity x0.6. Measured on laptop-b (Intel UHD 630, Mesa iris, 1920x1080, clean timing, 26 s per run, no readbacks):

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

The eight original presets and Black Hole itself clear the bar on the weakest reference GPU at the weak-class defaults, so all are `weak`. The five presets added in Stages 3-4 (`dark-lens`, `riaf`, `thick-torus`, `m87-jet`, `no-doppler`) are **unmeasured**: the volumetric flow they add (or their jet/doppler paths) is per-step ray work that has not yet been measured on the weak reference GPU, so they are `unmeasured` in every cell of the table above. They are opt-in and not defaults. Each inherits the blackhole renderer's requirements, and none becomes a default until it has been measured on the reference GPUs. The RTX 2060 was not measured here. The `kerr` row was measured **before Kerr ray tracing**; Kerr-on frame time on Mali/Panthor and T2 (including the `NCZ_SAVER_AUTO_FPS` 15 fps lock-screen case) has not been measured, so the 60 fps claim does not carry over to Kerr-on runs. The observer readback Kerr adds now rides the bake cadence instead of a 0.5 s timer, and the bake itself is load-independent (no wall-clock budget for captures; calibrated interactive budget; prompt cancellation on dismissal). Scene presets (2026-09-29, `--scene`). On laptop-b these were measured with the weak-class light mode; on Mali-G720 (the Sky1 board, mali_kbase) with the rich mode that the mid class uses, with light mode for comparison; and on the RTX 2060 via per-process PRIME offload. Runs were 26 s with seed 42 and no readbacks. The merger, TDE and galaxy runs start 35, 40 and 30 s into their cycle, so they cover the heavy phases:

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
| lilac | Violet-white rim and indigo sky. Inclination 70 and spin 0.6. |
| halloween | Burnt orange and purple with green sparks. Inclination 70 and spin 0.6. |
| winter | Ice blue with gold and red rim accents. Inclination 70 and spin 0.6. |
| valentine | Rose and magenta with a pink-white rim. Inclination 70 and spin 0.6. |
| stpatrick | Green and gold with dark emerald edges. Inclination 70 and spin 0.6. |
| independence | Red, white and blue radial bands. Inclination 70 and spin 0.6. |
| pride | Artistic radial spectrum. Inclination 70 and spin 0.6. |
| lunarnew | Red and gold. Inclination 70 and spin 0.6. |
| diwali | Saffron and gold with warm sparks. Inclination 70 and spin 0.6. |
| thanksgiving | Amber, brown and deep red. Inclination 70 and spin 0.6. |
| easter | Muted lilac, mint and butter-yellow. Inclination 70 and spin 0.6. |
| hanukkah | Deep blue and silver-white. Inclination 70 and spin 0.6. |
| christmas | Deep green, red and gold. Inclination 70 and spin 0.6. |
| cygnus | The `cygnus` palette (NCZ-OS 26.10 magenta #E0309E and cyan #22D3EE on violet-black #0B0714) with the enhanced bundle above it and the director camera. Same cost as `enhanced`: the palette only changes colours. |
| cinematic | The opt-in post chain as one bundle: `hdr=on` (a half-float linear scene target, so disk and ring values above 1.0 survive to the curve), `bloom-mode=karis` (a six-level luma-weighted bloom chain, strength from `bloom`), `auto-exposure-mode=histogram` (a log-luminance histogram held at a fixed key), `tonemap=agx` (a filmic shoulder that rolls hot highlights off while desaturating them) and `grade=0.35` (a light vignette and deterministic per-frame grain). Every one of those options defaults to the pre-post path, so this preset is the only way to reach the chain by name; a GPU without a renderable float target keeps the legacy path. Artistic: a post pipeline, not a measured camera or display response. See [Cinematic post](BLACKHOLE_OPTIONS.md#cinematic-post). |
