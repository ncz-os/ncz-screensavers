# Black Hole options

The C option table and chooser schema are checked byte-for-byte by a compiled
CLI fixture in `tools/tests/test_blackhole_audit.py`. The tables below cover
all 197 Black Hole options, including capture and Cygnus. Generic rendering and
audio controls come from `ncz_harness_cfg.c`.
See [PASS 2 specification](BLACKHOLE-PASS2-SPEC.md) for the Page–Thorne formula,
new defaults, per-pixel costs, temporal limitations and parity harness.


Public installations open in Kip Thorne. The NCZ launcher starts on Cygnus and rotates palettes. See [color modes](blackhole/MODES.md).

In binary, merger and three-body scenes, each inner disk follows a seeded spin axis. Companion tides tilt and twist the outer annuli. Set `--disk-tilt=0` to keep the minidisks coplanar while preserving eccentricity and spiral waves. These are illustrative warps. After coalescence the camera sees the refilling single-hole disk in remnant mass units.

## Kerr views

`--kerr=auto` (the default, on every platform) uses the Kerr atlas only where
it is worth its cost. It never changes which engine draws: 3D cells, the
default, have no atlas, so it applies when the ray marcher runs. The scene must
allow it: a mid or strong GPU class, a single spinning hole, a thin disk, and
no infall bodies, populated environment, explicit flight, tilted disk, companion,
corona or synchrotron flow. Any camera may be used.

In a live run the host then decides frame by frame (`src/bh_kerr_auto.h`):

* the view has been still for two seconds (within 0.2 degrees and 0.4% in
  radius), and the viewer is not moving it. Autotour holds qualify;
* the spin would move the shadow by at least two drawn pixels
  (`spin * sin(angle) * shadow diameter / sqrt(27)`);
* the thermal level is below warm;
* the smoothed frame time is within 1.2 times the 60 fps budget (or the feed
  budget, if longer).

The table is baked on a worker thread and dissolves in over 0.75 s. A moving
view, heat, or slow frames dissolve it out over 0.4 s; no table is baked while
the view moves. Frames slower than 1.35 times the budget for three seconds with
the table on screen block it for a minute, and a second time for the launch.
Each change is logged as `[diag] blackhole kerr auto: ...`; the iPhone and iPad
diagnostics box shows the same state. With the tour off and an orbit at a fixed
disk inclination, the angle stays the configured one, as with `--kerr=on`.

Captures keep fixed rules so that a picture never depends on the host: the atlas
needs an orbit or slow orbit, a fixed viewing inclination, natural path
duration and no autotour. `--kerr=on` allows the atlas on any class and on
changing camera paths, without the live gate. `--kerr=off` and spin zero use the
original Schwarzschild shader.

In Kerr mode `--disk-inclination` is measured from the spin axis,
with 90° edge-on. If only `--inclination` is set, Kerr uses its complement
unless a spin-axis inclination is also set. Orbit, slow-orbit and drift
work with either fixed angle. An example is
`--flyby=orbit --disk-inclination=90 --spin=0.998 --kerr=on`.

A worker bakes the current geometry while live rendering uses the
Schwarzschild atlas. A change of more than 1° or 2% in radius requires
a new bake. Builds start at most once every two seconds. After a failed
bake or upload, the next attempt is delayed by eight seconds. Interactive
bakes keep a wall-clock budget (a four-second floor, extended from the
mean measured time of the first four rows so a loaded host stretches the
budget instead of losing Kerr, but capped at sixteen seconds so load can
never extend it without bound); a bake that exhausts it switches later
attempts to a 1.5× larger integration step. Two consecutive failures
disable Kerr for the launch. Offline captures and tests bake without any
wall-clock budget and wait for each newly started bake, so the captured
image never depends on host load. Dismissing the saver sets a cancel flag
the bake checks once per row, so exit never waits out a running bake.
The observer readback that feeds the bake rides the bake cadence instead
of a fixed timer, to avoid stalling tiled GPUs with frequent readbacks.
Radio and thick flows, corona, tilted disks, explicitly selected flight plan
flight, infall or a requested populated environment and other scenes
use their existing renderers when explicitly selected. Forcing Kerr in
an eligible scene omits implicit infall bodies, the supermassive
environment and the body camera, and uses the regular camera when flight
was automatic. The 352 × 352 atlas uses nearest-neighbor disk crossings,
which can produce visible steps along disk edges and textures. Telemetry
shows the spin, ISCO and the baked shadow width and height.

## Resolution and precedence

The engine resolves defaults < saved `[blackhole]` key file < selected preset
< environment < command line. A chosen scene is the exception: a saved preset that
shows another scene is not used (docs/BLACKHOLE-PRESETS.md). The saved file is
`$XDG_CONFIG_HOME/ncz-screensavers/blackhole.conf` (or `~/.config/...`);
`NCZ_BLACKHOLE_CONFIG` overrides it. `NCZ_BLACKHOLE_COLORS` aliases `palette`
and `NCZ_BLACKHOLE_FIXED_SEED` aliases `seed`. The legacy `faithful` palette
value also works in cycle lists. Invalid values warn and retain
the lower-priority value; unknown CLI options exit with status 2.

`corona` is a 0 to 2 multiplier (default 0, off) for the hot, optically thin gas that sits above the disk - the corona, as its own component, separate from the disk and controllable independently. `corona-extent` (0 to 4, default 0.6) is its radial extent in units of the ISCO; `corona-temperature` (1 to 3, default 1.6) is a color-temperature multiplier that shifts its blue-white base along the blackbody locus. It is a procedural approximation of the Comptonising corona, not a plasma simulation: a radial/vertical Gaussian evaluated along the integrated ray, colored on the blackbody curve and run through the same exposure and tone map as the disk. Because it is a separate component it is NOT gated by `disk-emission` (the `dark-lens` preset can keep a corona while the disk is off); it IS occluded by the capture shadow and attenuated by the disk it passes through, so it degrades gracefully with `lensing=off` (straight rays, no bending) and with `scene-quality=light`. The light volume path samples the corona on straight segments, while thin disks use each integration step. At `corona=0` the term is skipped entirely and the image is the pre-corona one.

The torus, RIAF, and spherical modes are procedural approximations, not GRMHD simulations. The ray integration remains Schwarzschild-like; these modes do not model fluid dynamics, magnetic fields, or full Kerr geodesics. The rich tier samples the volume along each integration step; the light tier uses a fixed four-sample approximation, preserving its bounded cost.
The launcher exports stored options and per-run overrides as environment
values. Its options display reports stored/schema values, not the C engine's
fully resolved runtime values. `--print-config` is the engine's resolution
inspection path.

## Model and validation limits

The renderer uses procedural gas. For thin disks in multiple systems, both
quality settings superpose the holes’ Schwarzschild accelerations and trace
curved paths through the tilted annuli. Light mode takes larger steps, which
can miss small features. In light mode only volume flows retain the one-bend
approximation. Reducing ray steps can truncate a ray before escape and
change its sky direction. Previous performance figures describe earlier code.

`flow=disk` uses surface crossings. Torus and RIAF sample Gaussian vertical
emission; RIAF is broader and dimmer with an additional artistic approaching-side
reduction. Spherical flow has no plane preference: extent 0.5 gives inverse-square
radial weighting, larger extent flattens it, smaller extent concentrates it.
Single-hole volume uses four midpoint samples per integration segment; multi-hole
rich uses one per step and light uses four per segment, including the escaped
leg. These are bounded quadrature approximations, without error-controlled
radiative transfer. TDE retains its separate plane debris stream.

`disk-emission` multiplies disk/flow radiance and disk opacity once. At zero,
the accretion flow and its lensed images vanish. Jets, bloom, the TDE flare
halo, the companion, and the dusty torus have separate controls. Turbulence
uses bounded procedural noise and is skipped at zero.

The thermal palette uses the local photon direction and a visible-band Planck spectrum. See [physics status](BLACKHOLE-PHYSICS-STATUS.md) for model limits, reference tests and tier measurements.

## Capture pipeline

Capture averages samples in linear radiance with floating-point targets, then
applies tone mapping, gamma, contrast and the display-space cycle fade. RGBA8
fallback averages display values instead. Invalid capture formats, dimensions,
and PNG write failures return failure. A launcher still requires a fresh file
and a successful child exit. These checks do not validate PNG contents or prove
GPU frame equivalence; runtime capture parity remains an acceptance gate.

## Palette

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--palette` | enum | `kipthorne` | stylized,kipthorne,thermal,singularity,slingshot,whitehole,eht,psychedelic,synthwave,cygnus,ember,frost,lilac,holidays,halloween,winter,valentine,stpatrick,independence,pride,lunarnew,diwali,thanksgiving,easter,hanukkah,christmas,random | Colors of the disk and glow. random: new colors at every start and scene change. holidays: holiday colors by the date. stylized: the original look. kipthorne: warm amber, as in Interstellar. thermal: color-coded temperature, not true color: deep red for the coolest gas, then orange, white, and blue-white at the hottest inner edge. singularity: white on black. eht: false color for radio brightness (EHT). Other palettes: slingshot, whitehole, psychedelic, synthwave, cygnus, ember, frost, lilac, and holiday palettes. |
| `--palette-transition` | float | `8` | 0 to 120 | Seconds to fade from one palette to the next. 0 switches at once. |
| `--cycle-palettes` | string | `(empty)` | stylized,kipthorne,thermal,singularity,slingshot,whitehole,eht,psychedelic,synthwave,cygnus,ember,frost,lilac,halloween,winter,valentine,stpatrick,independence,pride,lunarnew,diwali,thanksgiving,easter,hanukkah,christmas | Palettes to rotate through, separated by commas. Empty: no rotation. |
| `--cycle-interval` | float | `90` | 5 to 3600 | Seconds each palette stays on screen before fading to the next. |

## Style

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--folded-disk` | enum | `on` | off,on | Give the thin disk the folded, flared look of a disk made from a torn-apart star: drifting filaments and gas that whitens toward the black hole. Off: a plain flat disk. |
| `--preset` | string | `(empty)` |  | A named bundle of settings. Settings you change here still apply on top of it. Empty: none. |
| `--randomize` | enum | `off` | off,look,everything | Pick new values on every start. off: keep your settings. look: new palette and look settings within safe ranges. everything: also a random scene this computer can run. Set Random seed to repeat a roll. |
| `--shuffle` | int | `0` | 0..4294967295 | Set by the Randomize button: a scene, colors and view for whatever you have not chosen yourself. 0: not used. |
| `--layers` | enum | `auto` | auto,basic,none | Auto uses the scene defaults. Basic hides jets, nebulae, and backdrop galaxies. None also simplifies disk folds, companions, ambient volumes, and tidal bodies. |
| `--eht-look` | bool | `false` |  | Blur the image the way the Event Horizon Telescope saw it. Applies to real objects with a known mass and distance (Sgr A*, M87*). |
| `--eht-beam` | float | `0` | 0 to 60 | Blur size in microarcseconds. 0 turns it off. A value here overrides Telescope blur. |
| `--eht-distance` | float | `0` | 0 to 1000 | Distance to the object for the telescope blur, in megaparsecs. 0 uses the preset's distance. |
| `--disk-brightness` | float | `1` | 0.2 to 3 | Brightness of the glowing disk. |
| `--disk-emission` | float | `1` | 0 to 1 | How much light the disk gives off. 0 removes the disk and leaves the black shadow and the bent starlight. |
| `--turbulence` | float | `0` | 0 to 1 | Moving, churning structure in the glowing gas. 0 turns it off. |
| `--corona` | float | `0` | 0 to 2 | Strength of the hot, faint halo around the inner disk. 0 turns it off. |
| `--corona-extent` | float | `0.6` | 0 to 4 | How far the corona reaches, in units of the disk's inner edge. |
| `--corona-temperature` | float | `1.6` | 1 to 3 | Higher values make the corona bluer and whiter. |
| `--fringe` | float | `0.15` | 0 to 1 | Cyan and magenta fringe on the bright disk edges (whitehole palette). |
| `--beaming` | float | `1` | 0 to 2 | How much the side of the disk moving toward you brightens, in the palettes that show it. |
| `--doppler` | enum | `on` | on,off,cinematic | Color shift from the disk's motion: the side moving toward you looks bluer. off: no shift. cinematic: a quarter of the real shift. |
| `--disk-streaks` | float | `0` | 0 to 1 | Stretch the disk texture along its orbit into streaks. 0: no streaks. |
| `--disk-shear` | float | `0` | 0 to 1 | Let the turbulence wind up with the disk's rotation. 0: no shear. |
| `--disk-swirl` | float | `0` | 0 to 1 | Wind the disk texture into spiral arms with dark dust lanes, like a galaxy. 0: no swirl. |
| `--disk-blackbody` | enum | `off` | off,on | Illustrative blackbody colors, with temperature and contrast remapped for display: the side moving toward you is bluer and brighter, and the disk is hottest near its inner edge. Off: the palette's colors. |
| `--disk-core` | float | `0` | 0 to 2 | Make the inner disk hotter: white at the center, fading through yellow and orange to red. 0: no change. |
| `--photon-ring-glow` | float | `0` | 0 to 2 | Make the photon ring a thin, bright glow. 0: no added gain. |
| `--disk-noise-mode` | enum | `single` | single,dual | single: one texture layer. dual: two blended layers, so the pattern never winds into thin rings on long runs. |
| `--disk-thickness-floor` | float | `0` | 0 to 2 | Give the disk some thickness, so edge-on views show no hard-edged gaps. 0: infinitely thin. |
| `--hardening` | float | `1` | 1 to 3 | Make the disk's colors hotter and bluer than its temperature alone. 1: no change. |
| `--doppler-shift` | float | `1` | 0 to 2 | Strength of the Doppler color shift. 1 is the model's value; above 1 exaggerates it. |
| `--disk-detail` | enum | `filaments` | filaments,legacy | filaments: fine streams that orbit at different speeds. legacy: the original uniform texture. |
| `--debris` | enum | `auto` | auto,off,low,rich | Debris in the disk: broken planetoids, streams from torn-apart stars and falling gas. auto: off on less powerful GPUs, low otherwise. |
| `--debris-infall-rate` | float | `1` | 0 to 3 | How much debris brightens as it spirals in. 0: no change in brightness. |
| `--grb-burst` | enum | `low` | off,low,on | How bright the flash in the Black Hole Birth, gamma-ray burst and Burst from Afar scenes gets. off: no flash, and supernova scenes brighten gently. low: about half. on: full. At most two pulses a cycle; short cycles and high speeds shorten them. |
| `--hot-sector` | float | `0.22` | 0 to 1 | Brightness of the bright patch that rotates with the disk (stylized palette). |
| `--style` | enum | `classic` | classic,enhanced | classic: the original look. enhanced: realistic disk colors, cinematic camera, bright photon ring, spiral waves and hot spots. Settings you change still apply. |
| `--photon-ring` | float | `0` | 0 to 2 | Brighten the thin ring of light that has circled the black hole. 0: no added gain. |
| `--disk-structure` | float | `0` | 0 to 2 | Strength of the orbiting hot spots and spiral waves. 0: none. |

### Holiday palettes

Palette offers every color theme, the holiday ones included, and one calendar
choice, `--palette=holidays` ("Holiday colors, by date"): on a holiday the
holiday's palette, on any other day the default. The launch day is read once;
set `NCZ_BLACKHOLE_DATE=YYYY-MM-DD` to use a fixed local date for a capture.

The former `seasonal` setting is still read, so saved settings and share codes
keep working: a palette name there replaces the palette, `auto` means
`holidays` where no palette was chosen, and `off` means nothing. A palette set
in the environment or on the command line wins over a `seasonal` from a file.

Windows include both endpoints. Overlaps use the closest holiday date, with
ties resolved in the order below. Winter uses Dec 25 and Pride uses Jun 15.
Hanukkah starts on the civil date of the opening evening. Lunar New Year and
Diwali use approximate new moons.

| Palette | Local date window | Look |
|---|---|---|
| `halloween` | Oct 18 to Nov 1 | Burnt orange and purple with green sparks |
| `winter` | Dec 10 to Jan 2 | Ice blue with gold and red rim accents |
| `valentine` | Feb 7 to Feb 14 | Rose and magenta with a pink-white rim |
| `stpatrick` | Mar 10 to Mar 17 | Green and gold with dark emerald edges |
| `independence` | Jul 1 to Jul 4 | Red, white and blue radial bands |
| `pride` | Jun 1 to Jun 30 | Artistic radial spectrum |
| `lunarnew` | Lunar New Year −5 to +10 days | Red and gold |
| `diwali` | Diwali −3 to +3 days | Saffron and gold with warm sparks |
| `thanksgiving` | Fourth Thursday in November −5 to +2 days | Amber, brown and deep red |
| `easter` | Gregorian Easter Sunday −7 to +1 days | Muted lilac, mint and butter-yellow |
| `hanukkah` | Opening evening through the eighth day, 25 Kislev onward | Deep blue and silver-white |
| `christmas` | 24 and 25 December | Deep green, red and gold |

Lilac uses a violet-tinted 14,000 K to 7,000 K ramp and Frost's reduced
transport. Try it in the binary and merger scenes.

**Observer and wavelength caveat.** The thermal palette evaluates visible Planck radiance at the shifted color temperature. The disk reference sets the shared display gain before tone mapping.
Frost maps a fixed artistic window from about 12,000 K at the inner disk to 6,500 K at the outer disk. Select it explicitly with `--palette=frost`, `NCZ_BLACKHOLE_COLORS=frost`, or `--preset=frost`.

## Physics

Use `--tidal=auto` for stylised tides based on black hole mass, environment
classification and representative body sizes and masses. Strong exaggerates
the response. With mass or the environment disabled, the scene uses legacy
tides. The sprite cap applies to fragments generated by the tidal model.

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--light-travel-time` | bool | `false` |  | Account for the time light takes to cross the scene, so far parts of the disk appear as they were slightly earlier. Single black hole only. |
| `--synchrotron` | bool | `false` |  | Show the faint radio-wave glow of the gas, colored like an Event Horizon Telescope image. Single black hole only. |
| `--temperature-profile` | enum | `page-thorne` | page-thorne,legacy | page-thorne: the standard physical model of how disk temperature falls with distance. legacy: the original simpler model. |
| `--flow` | enum | `disk` | disk,torus,riaf,spherical | disk: a thin flat disk. torus: a thick ring of gas. riaf: a thick, dim, puffed-up flow. spherical: gas falling in from all sides. |
| `--flow-extent` | float | `0.5` | 0 to 1 | Thickness of the torus, riaf and spherical gas shapes. Has no effect on a flat disk. |
| `--spin` | float | `0` | 0 to 0.998 | How fast the black hole spins, from 0 (not spinning) to 0.998 (near the maximum). Spin changes the disk's inner edge and, with spinning-hole light enabled, the shadow's shape. Automatic uses a catalog estimate when available or a simulated spin. |
| `--spin-direction` | enum | `auto` | auto,prograde,retrograde | prograde: the disk turns with the spin. retrograde: against it. auto: random. |
| `--kerr` | enum | `auto` | off,auto,on | Bend light the way a spinning black hole does (Kerr), which makes the shadow lopsided. auto: on for capable GPUs. on: also on less powerful GPUs. |
| `--rotation-speed` | float | `1` | 0 to 3 | How fast the disk turns. |
| `--precession` | float | `1` | 0 to 4 | How fast the disk slowly wobbles (auto camera path only). |
| `--temperature` | float | `1` | 0.3 to 1.6 | How hot the disk is; hotter shifts colors toward white and blue. |
| `--disk-outer` | float | `12` | 6 to 80 | Outer edge of the disk, in black hole radii. |
| `--images` | float | `0` | 0 to 3 | Brighten the faint extra images of the disk made by light circling the black hole (a gain in the Schwarzschild model). 0: no added gain. No effect in multi-hole scenes at light scene quality. |
| `--torus` | enum | `auto` | off,auto,light,rich | A clumpy ring of dust around a supermassive black hole. auto: light on less powerful GPUs, rich otherwise. |
| `--torus-opening` | float | `-1` | -1 to 90 | How far the dust ring reaches above and below the disk, in degrees. -1: random, 30 to 60. |
| `--torus-density` | float | `1` | 0 to 2 | How thick the dust is. 0 removes the ring. |
| `--clouds` | enum | `normal` | off,light,normal,rich | Red and teal gas clouds orbiting a supermassive black hole. |
| `--infall` | enum | `normal` | off,light,normal,rich | Stars, clouds and debris that orbit and fall in (single black hole). off: none. |
| `--tidal` | enum | `off` | auto,off,strong | How objects stretch and tear as they fall in. auto: depends on mass. strong: more stretching and debris. off: none. |
| `--debris-level` | enum | `auto` | auto,low,medium,high | Most debris pieces at once: low 8, medium 24, high 48. auto: by GPU. Less powerful GPUs may use fewer. |
| `--infall-rate` | float | `1` | 0 to 4 | How often new objects arrive. 0: none. |
| `--infall-classes` | string | `all` | all,stars,clouds,debris,comets,streams | Which objects fall in, separated by commas: stars, clouds, debris, comets, streams. all: the usual mix. |
| `--infall-time-scale` | float | `1` | 0 to 8 | Speed of the falling objects. 0 stops them. |
| `--infall-max` | int | `0` | 0 to 64 | Most falling objects at once. 0: automatic. |
| `--scale-bodies` | enum | `auto` | auto,off | auto: objects look small next to heavy black holes and large next to light ones. off: fixed sizes. |
| `--environment` | enum | `auto` | auto,stellar,intermediate,supermassive,off | auto: by black hole mass. stellar: a companion star feeding the disk. intermediate: a star cluster. supermassive: a galaxy core. off: no falling objects. |
| `--companion` | float | `0` | 0 to 1 | Brightness of a blue giant companion star and the stream of gas it feeds into the disk. On by default for stellar surroundings. |
| `--accretion-rate` | float | `1` | 0 to 4 | Gas supply relative to the reference Eddington ratio. Raises disk brightness, thickness and temperature in single, binary, merger and three-body scenes. |
| `--mass` | string | `auto` |  | auto: a random mass from 5 solar masses to 10 billion solar masses. Manual: 5 solar masses to 100 billion solar masses. off: the original scale and speed. |
| `--lens-boost` | float | `1` | 1 to 2 | Exaggerate how strongly the black hole bends the background sky. 1: no exaggeration. |

## Scene

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--scene` | enum | `random` | single,binary,merger,tidal-disruption,galaxy-zoom,three-body,quasar,pulsar,magnetar,xray-binary,precessing-jets,colliding-winds,supernova-remnant,type-ia,wormhole,birth-collapse,birth-neutron,core-collapse,grb,grb-far,random | random: a new scene every Scene rotation seconds, skipping scenes this computer cannot run smoothly. single: one black hole. binary: two orbiting black holes. merger: two black holes spiral in and merge. tidal-disruption: a star is torn apart. galaxy-zoom: a dive from a galaxy down to its black hole. three-body: three black holes in a figure eight. quasar: a bright galaxy core with twin jets. pulsar: a spinning neutron star, its beams and the nebula its wind lights. magnetar: a neutron star whose magnetic field snaps in a giant flare. xray-binary: a blue supergiant feeds a black hole. precessing-jets: two jets draw a corkscrew. colliding-winds: two massive stars wind up a spiral of dust. supernova-remnant: a flight through the glowing shell of an exploded star. type-ia: a white dwarf feeds on its companion and detonates. wormhole: a hypothetical passage to another sky; none has ever been observed. birth-collapse: a massive star collapses into a black hole, with jets and a supernova. birth-neutron: two neutron stars merge, as in GW170817, with jets and a kilonova; here the remnant collapses to a black hole, which is likely but not confirmed. core-collapse: a cut-open massive star collapses and explodes as a Type II, Ib or Ic supernova. grb: a gamma-ray burst, long or short, aimed at us or in a random direction. grb-far: a gamma-ray burst as observers see it, a flash in a distant galaxy and a fading glow. |
| `--supernova-type` | enum | `auto` | auto,ii,ib,ic | For the core-collapse scene. ii: the star still has its hydrogen. ib: it lost it. ic: it lost its helium too; some broad-lined ic supernovae come with long gamma-ray bursts. auto: one of the three. |
| `--grb-kind` | enum | `auto` | auto,long,short | long: the core of a stripped star is thought to fall into a black hole. short: two neutron stars merge and leave a kilonova. auto: a long burst seen inside the jet. Catalog events have a fixed kind and viewing angle. |
| `--grb-view` | enum | `random` | random,aimed-at-us | For short bursts, random points the jet anywhere and aimed-at-us puts us inside the beam. Long bursts are seen inside the beam. Catalog events have fixed viewing angles. |
| `--scene-quality` | enum | `auto` | auto,light,rich | For the binary, merger and three-body scenes. light: faster, approximate light bending. rich: full light bending. auto: light on less powerful GPUs. |
| `--mass-ratio` | float | `0` | 0 to 1 | Mass of the smaller black hole divided by the larger (binary and merger). 0: random. |
| `--separation` | float | `0` | 0 to 40 | Distance between the black holes, in black hole radii (binary, merger, three-body). 0: scene default. |
| `--scene-cycle` | float | `0` | 0 to 3600 | Seconds before the merger, tidal-disruption and galaxy-zoom scenes repeat. 0: scene default. At least 30. |
| `--ripples` | float | `1` | 0 to 2 | Subtle background distortion in binary and merger. 0 turns it off. |
| `--scene-rotate` | float | `300` | 0 to 3600 | With scene random: seconds before moving on to another scene. 0: keep the first scene. |
| `--catalog-object` | enum | `auto` | auto,off | Auto shows named catalog objects. It uses published values when available and illustrative values for missing properties. Off shows invented black holes. |

## Camera

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--flight-aberration` | enum | `on` | off,on | Show what a fast-moving observer sees: the sky crowds toward the direction of travel and shifts in color. Flight camera only. |
| `--periapsis` | float | `0` | 0 to 60 | Closest distance of the flight orbit, in black hole radii (Schwarzschild radii). 0 uses the flight plan's value. The camera never goes closer than 3.4. |
| `--orbit-e` | float | `0` | 0 to 5 | Shape of the flight orbit: 0 uses the flight plan's own value, higher values stretch the orbit. Flight camera only. |
| `--flight-shot` | enum | `auto` | auto,dread,edge,wall,look-up,plunge,reveal,flyby | Pin one of the seven cinematic shots, or let auto move through all of them. |
| `--flightplan` | enum | `auto` | auto,off,long-swing,ring-crossing,over-the-pole,deep-dive,grand-arrival,high-pass,fast-and-far,slow-capture,polar-skim,sun-diver | Which flight the flight camera follows. auto: cycle through all flights. off: classic camera paths. Long Swing (long-swing): A wide, nearly flat sweep that keeps its distance. Ring Crossing (ring-crossing): A close pass, tilted across the disk. Over the Pole (over-the-pole): A steep climb high above the disk. Deep Dive (deep-dive): Fast and very close, on a steep tilt. Grand Arrival (grand-arrival): A broad, steady approach and departure. High Pass (high-pass): A close pass that rises well above the disk. Fast and Far (fast-and-far): A quick flyby seen from a distance. Slow Capture (slow-capture): A slow, close orbit-like pass. Polar Skim (polar-skim): Very close and nearly over the poles. Sun Diver (sun-diver): A fast, flat looping run. |
| `--flightcam` | enum | `on` | off,on | Cinematic camera that flies real-looking orbits past a single black hole. Off uses the classic camera paths (see Camera path). |
| `--plan-jitter` | float | `0.3` | 0 to 1 | How much each pass of a pinned flight plan varies. 0: the same pass every time. |
| `--framing` | enum | `close` | close,legacy | close: keep the single black hole large in frame, seen from slightly above the disk. legacy: the original random camera path. |
| `--flyby` | enum | `auto` | auto,orbit,slow-orbit,equatorial,polar,plunge,slingshot,drift,sweep,random,director,legacy,probe | How the classic camera moves. auto: picks per scene. director: slow cinematic chapters. orbit, slow-orbit: circle the black hole. equatorial: along the disk. polar: over the poles. plunge: dive in and out. slingshot: swing close past. drift: slow wander. sweep: tilt from edge-on to face-on and back. probe: a fast flyby. random: a new path each cycle. legacy: the original random path. |
| `--lens` | float | `0` | 0 to 6 | 1: wide, immersive view (90 degrees). 2.5 to 3.5: telephoto. 0: a random zoom on each start. |
| `--frame-x` | float | `0` | -1 to 1 | Move the black hole off center sideways (negative: right of center). Limited so it stays in frame. |
| `--frame-y` | float | `0` | -1 to 1 | Move the black hole off center vertically (positive: lower). Limited so it stays in frame. |
| `--speed` | float | `1` | 0.1 to 4 | Speed of the whole animation: camera, disk rotation and color drift. |
| `--distance-min` | float | `0` | 0 to 60 | Closest camera distance, in black hole radii. 0: path default. Never closer than 3.2. |
| `--distance-max` | float | `0` | 0 to 120 | Farthest camera distance, in black hole radii. 0: path default. |
| `--inclination` | float | `-1` | -1 to 90 | Angle of the camera above the disk, in degrees. -1: automatic. |
| `--duration` | float | `0` | 0 to 3600 | Seconds before the camera path starts over with a new variation. 0: the path's natural length. |
| `--sweep-range` | float | `60` | 0 to 90 | With Camera path sweep: how far the camera tilts each way, in degrees. |
| `--sweep-phase` | float | `0` | 0 to 360 | With Camera path sweep: where in the tilt cycle to start, in degrees. |
| `--autotour` | enum | `auto` | auto,on,off | The camera flies the scene's named tours, dealt at random, each named on screen. auto: on, unless you set a camera option yourself or capture frames. |
| `--autotour-pace` | float | `1` | 0.25 to 3 | Speed of the autotour. 1: about 20 seconds per view. Scenes with events keep the events' timing. |
| `--autotour-objects` | bool | `false` |  | After a few tours of one object, move on to another object (and scene, with a random scene). |
| `--reduce-motion` | bool | `false` |  | The autotour changes view with a short dip to black instead of flying, and drifts very slowly. |
With `distance-min=0` the distance comes from the hole's mass, at most 18 black hole radii for a single hole. The binary, merger, three-body and tidal scenes use their own range, which holds the whole group.

`flyby=sweep` is a continuous inclination sweep: the camera holds its azimuth and distance and moves only in inclination, from the base inclination minus `sweep-range` to plus it and back, one full cycle per `duration` (0 = the path's natural length of 60 s). The base inclination is the per-launch draw the other flyby paths use (a few degrees to about 45 degrees above the disk plane, raised to at least 40 degrees for the sweep), so `sweep-range` 60 spans about 0 to 90 degrees of view over a cycle. The motion is a cosine — zero speed at both reversals, no jump — and the sign (which end it starts from) comes from the seed, so a given seed traces the same angles every launch. `disk-inclination=auto` (the default) makes the disk follow the camera exactly as it does for every other path; pin `disk-inclination` (and optionally `disk-position-angle`) and the camera sweeps around a fixed disk instead: the same system seen from many angles, which is the scientifically interesting case. `distance-min`, `distance-max`, `speed`, `duration`, `frame-x` and `frame-y` apply as for the other paths. |

## Geometry

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--disk-inclination` | float | `-1` | -1 to 90 | 0: the disk seen face-on as a ring. 90: edge-on as a line. In between, the far side of the disk arches over the shadow. -1: automatic. |
| `--disk-position-angle` | float | `-1` | -1 to 360 | Rotate the whole image on screen, measured from straight up. -1: automatic. |
| `--disk-tilt` | float | `-1` | -1 to 90 | Tilt of the disk against the black hole's spin axis. 0: aligned. 90: at right angles. -1: seeded tilt. In multiple systems this sets the inner disk tilt to the orbit. 0 keeps minidisks coplanar. |
| `--spin-axis-inclination` | float | `-1` | -1 to 180 | 0: the spin axis (and the jets) points at you. 90: across the screen. 180: away. -1: random. |
| `--spin-axis-position-angle` | float | `-1` | -1 to 360 | Direction the spin axis points on screen, measured from straight up. -1: automatic. |

## Capture

What auto does, precisely: the host reads the angles off the camera path for the frame it is drawing — the camera elevation above the disk plane becomes the disk inclination and the camera azimuth becomes the position angle. A pinned value supplies the preferred viewing direction. The tracking safety correction can pan that view or re-aim it when the subject would otherwise leave the frame; the disk and spin-axis vectors themselves are unchanged.

Interaction with `--inclination`: `--inclination` is the older *camera* option that overrides the vertical camera paths. `--disk-inclination` is the *geometry* control and changes the disk and its lensed image without moving the camera path. Set `--disk-inclination` for a reproducible handoff; leave `--inclination` for the classic camera framing.

The camera tracks the lensing subject after each path has chosen its pose. In single-hole scenes this is the origin; in binary, merger, and three-body scenes it is the mass-weighted centroid. The aim pan keeps every shadow inside the 12% center box when their projected intervals overlap; when they do not, it gives the primary priority. `--distance-min`, `--distance-max`, `--inclination`, and `--lens` are resolved before this correction. `--frame-x` and `--frame-y` still shift the composition, but large offsets saturate at the tracking margin. The pan leaves camera distance, disk geometry, and spin geometry unchanged.

The 12% box and the 3%–40% apparent-shadow-radius target cannot both be met in every existing scene by an aim pan. The wide opening of `galaxy-zoom` makes its nucleus smaller than 3%; some binary, merger, and three-body frames place their shadows too far apart to fit the same box, or make a low-mass companion smaller than 3%. These compositions need a separate scene-scale decision; the tracking correction does not resize their shadows or suppress their zoom.

Interaction with `--beaming`: none. Beaming is a brightness asymmetry and is unaffected by any of these; see `--beaming` and the `thermal` palette.

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--capture` | string | `(empty)` |  | Render frames to 16-bit PNG files and exit, instead of running as a screen saver. A file name, or one %d (or %0Nd) for the frame number; %% writes a percent sign. Empty: normal screen saver. |
| `--capture-at` | float | `0` | 0 to 36000 | Scene time of the first captured frame. |
| `--capture-frames` | int | `1` | 1 to 100000 | Number of frames to capture. |
| `--capture-fps` | float | `30` | 0.001 to 240 | Frames per second of scene time between captured frames. |
| `--capture-size` | string | `3840x2160` |  | Size of each frame, WIDTHxHEIGHT, from 16 to 32768 per side and within the GPU's limit. |
| `--capture-supersample` | int | `3` | 1 to 8 | Average N x N slightly shifted passes per frame for smoother edges. |
| `--capture-steps` | int | `700` | 80 to 4000 | Detail of each captured frame (the screen saver itself uses 80 to 260). |

## Render

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--render` | enum | `auto` | auto,alternate,raymarch,voxel,voxel-lensed | Auto: the voxel engine on every system; on Windows and Linux the ray marcher is built in the background meanwhile, ready for the other choices. With kerr on: as Raymarch. Alternate: the two take turns, changing with the scene. Raymarch: always trace bent light rays; heat can still move it to voxel while thermal control is on. Voxel: always draw fine lensed cells, at lower cost. Voxel-lensed traces light through the tidal-disruption voxel grid for experimental captures. |
| `--thermal-control` | bool | `true` | true,false | Reduce resolution and effects as the system warms. Limit frame rate when hot. |
| `--thermal-voxel` | bool | `true` | true,false | Move to the voxel engine after sustained heat or on a known hot model, and back once the machine has cooled. |
| `--voxel-quality` | enum | `auto` | auto,low,medium,high | How many cells the voxel engine draws. Auto: follows the speed of the system. Low, medium and high use about a quarter, half and all of the cells; heat can still lower them while thermal control is on. |
| `--voxel-fps` | enum | `auto` | auto,30,60 | Frames per second the voxel engine aims for. Auto: 60, or a steady 30 where 60 would cost too much detail. |
| `--voxel-resolution` | enum | `auto` | auto,50,75,100 | Picture size of the voxel engine per side, in percent of the screen. Auto: lowered only when fewer cells are not enough. Text stays sharp. |

The thermal governor polls once a second. Linux uses each CPU, GPU, and
SMC sensor's own limits where available. macOS uses ProcessInfo thermal
pressure. An unknown reading, a gap longer than three seconds between
samples, or a clock that moves backward interrupts the sustained-heat and
recovery timers. Each recovery stage needs 30 continuous seconds below its
hysteresis threshold. If readings disappear while the governor is limiting
rendering, it holds the current limits until readings return. The thermal log
reports the hold at sensor loss and once a minute while it continues. Warm
limits resolution to 70% and sheds optional effects. Hot
limits it to 50% and 15 fps. Critical limits it to 35% and 8 fps. A host
without readings reports unknown. The thermal cap is a percentage of native
resolution. A lower fixed render scale still applies. On Wayland, changing
the render scale requires compositor viewporter support.

`--render` chooses the engine. `auto` (the default) draws with the voxel engine
on every system. On Windows and Linux the ray marcher is meanwhile built in the
background, so that choosing `alternate` or `raymarch` later starts at once. The
ray marcher stands in only when the voxel engine cannot be drawn. With
`--kerr=on` `auto` ray marches until the machine runs hot.

`alternate` takes turns. On the ray marcher it moves to the voxel engine when
the limits for hot or critical pressure are still in force 15 seconds after a
hot reading, or when the ray marcher stays under 20 frames a second for 8
seconds with its quality already at the floor. An intentional feed cap does not
count as a slowdown. After 20 seconds of a speed trial it returns early if voxel
fails to cut frame time by at least 20% and skips further speed trials for that
scene in this session. Sustained heat takes priority over that comparison.
Otherwise the minimum stay is two minutes, increasing after repeated frame-rate
switches. A heat switch also requires a minute of nominal readings before
return. Rotating scenes switch back at a scene boundary. A pinned scene waits
three times the minimum. MacBookPro16,1 is known to run hot: it starts on the
voxel engine and stays there under `auto` and `alternate`.
`docs/BLACKHOLE-ENGINE-DEFAULTS.md` has the rules and the list of GPUs.
`raymarch` never leaves the ray marcher for frame rate; heat still moves it
to voxel unless `--no-thermal-voxel` is given, in which case the thermal
governor only lowers resolution and frame rate. `voxel` always draws the
voxel engine. Each switch is logged as an `[engine]` line with its reason.
`--no-thermal-control` disables the thermal governor. A capture run uses the
ray marcher unless `--render=voxel` is given. The chooser, config file, and environment
use the same keys. Fixture roots are `NCZ_BH_HWMON_ROOT`,
`NCZ_BH_THERMAL_ROOT`, and `NCZ_BH_DMI_ROOT`.

The voxel engine draws a number of cells, at a picture size, that follow the
measured load (`src/bh_voxel_pace.h`). Every 30 frames it compares the GPU
time, or missed frames where the GPU has no timer, with the time a frame may
take. Cells go first, resolution second. Where 60 frames a second would leave
too little of the picture, `auto` settles at a steady 30. `--voxel-quality`,
`--voxel-fps` and `--voxel-resolution` pin one part each; the others still
follow the load. `low` keeps at most a quarter of the cells and 1920x1080
pixels, `medium` about half and 2560x1440, `high` all and 3840x2160; a fixed
resolution stays inside that bound. While `--thermal-control` is on, a warm
machine gets at most 60% of the cells, a hot one 20% at 30 frames a second,
and a critical one 15% at 15. A capture always draws every cell at full size.

The cube view uses stylized depth-tested geometry and compressed scales.
Tidal disruption uses a pseudo-Newtonian particle model and displays model
fallback in the HUD. Lensed voxels use the ray marcher for tidal disruption
and use cubes for the other scenes. The lensed path is experimental and can
cost more than raymarch. Hardware performance validation is recorded separately.

## System

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--taa` | enum | `auto` | auto,on,off | Smooth jagged edges by blending frames over time. auto: on for less powerful GPUs. |
| `--screen-role` | enum | `scene` | scene,data | scene: render the black hole. data: show a live data panel for the object on the main screen. Set by the launcher on extra screens; command line or environment only. |
| `--session` | string | `(empty)` |  | Links a scene screen with its data panel screens. Set by the launcher. 1 to 48 characters of A-Z a-z 0-9 _ . - ; empty: none. |
| `--fact-layout` | enum | `single` | single,dual | single: this screen shows the rotating facts. dual: a second screen shows the full data panel and this one shows only the object name. Set by the launcher. |
| `--data-overlay` | bool | `false` |  | Draw the data page over the scene: one display only. Set by the launcher. |
| `--data-fps` | int | `15` | 1 to 60 | Redraws per second of the data panel screen. |
| `--adaptive` | bool | `true` |  | Lower detail when frames fall behind the display, and raise it again when there is room (with Quality auto). |
| `--quality` | enum | `auto` | auto,low,medium,high,ultra | Rendering detail. auto: chosen for your GPU and adjusted while running. |
| `--seed` | int | `0` | 0 to 4294967295 | Fix the random choices so a run can be repeated. 0: different every time. |
| `--baked-noise` | enum | `on` | on,off | Compute the disk texture once at start instead of every frame. Same look, less GPU work. |
| `--drift` | bool | `false` |  | Slowly drift the picture and add occasional dim passages so no bright spot stays on the same pixels. Recommended for OLED displays. |
| `--lensing` | bool | `true` |  | Turn off the bending of light by gravity. For testing only. |
| `--layout` | enum | `single` | single,twin,single+data,single+blank | What each screen does with more than one screen attached: single (the black hole on one screen, nothing else touched), twin (both screens show the black hole), single+data (the science facts on the other screen) or single+blank (a plain black screen). A computer with one screen is locked to single. |
| `--primary-display` | int | `0` | 0 to 63 | Index of the screen that shows the black hole when the layout puts something on another screen. 0 is the screen the desktop calls primary. A screen that is unplugged falls back to the primary. |
| `--twin-independent` | bool | `false` |  | Twin layout only: clear shows the same scene on both screens, set runs an independent scene on each. |

## Jets

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--ejecta` | enum | `on` | off,on,rich | Bright knots along the jets and a wind blowing off the disk. rich: more of both. off: the plain jets. |
| `--ejecta-rate` | float | `1` | 0 to 4 | How fast the knots and wind move outward. 0 turns them off. |
| `--jet` | float | `1` | 0 to 2 | Brightness of the jets. 0 turns them off. |
| `--jet-axis` | enum | `spin` | spin,disk | spin: along the black hole's spin axis. disk: straight out of the disk. |
| `--jet-opening` | float | `8` | 0 to 45 | How wide the jets spread, in degrees. |
| `--jet-asymmetry` | float | `0.5` | 0 to 1 | Make one jet brighter than the other. 0: equal. |
| `--jet-beaming` | float | `0.5` | 0 to 1.5 | Make the jet pointing toward you brighter and the other dimmer. Both jets are always drawn. 0: equal. |
| `--jet-precession` | float | `1` | 0 to 4 | Slow wobble of the jets. 0: still; 1: a 5-degree wobble. |
| `--jet-width` | float | `1` | 0.3 to 3 | Width of both jets. |
| `--jet-color` | enum | `auto` | auto,palette,blue,white,orange,cyan | auto and palette: match the disk palette. blue, white, orange, cyan: a fixed color. |
| `--quasar-glare` | float | `1` | 0 to 2 | In the quasar scene, how much the core and jets brighten as the camera nears them, up to white. Changes slowly, with no flashing. 0 turns it off. |
| `--jet-duty` | float | `1` | 0 to 1 | Share of the time the jets are on; they fade in and out over about 3 minutes. 1: always on. |
| `--jet-length` | float | `22.2` | 5 to 250 | Length of the jets, in black hole radii. |

## Sky

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--stars` | enum | `spectral` | off,spectral | Background stars. off: no stars. |
| `--star-density` | float | `1` | 0 to 3 | Number of background stars. |
| `--galaxy-object` | enum | `auto` | auto,m87,sgra,cygnus-a,3c-273,centaurus-a,ton-618,random,off | Choose a nucleus for the galaxy zoom. Auto follows the preset, random cycles through shapes and off hides the host. |
| `--zoom-mode` | enum | `accelerated` | accelerated,scale-tour | Galaxy zoom only. Fast zoom: the galaxy is shrunk so the dive is quick. Scale tour: true sizes, narrowing by powers of ten, where the data exists; otherwise fast zoom. |
| `--galaxy-type` | enum | `auto` | auto,spiral,flocculent,barred,lenticular,elliptical,irregular,ring,edge-on,interacting,multi-arm,weak-bar,ringed-bar,starburst,e0,e1,e2,e3,e4,e5,e6,e7 | Force a morphology, including ellipticals from round e0 to flat e7. Auto follows the catalog host or cycles through shapes. |
| `--sky-extras` | enum | `on` | off,on | Distant galaxies, star clusters and dark dust lanes in the sky. |
| `--background-detail` | enum | `auto` | auto,off,low,rich | Detail of the distant sky. auto: low on less powerful GPUs, rich otherwise. |
| `--galaxies` | float | `1` | 0 to 3 | Number of distant galaxies and star clusters. 0 turns them off. |
| `--nebulae` | float | `1` | 0 to 3 | Number of distant nebulae and star-forming regions. |
| `--nebula-kinds` | string | `(empty)` | ha,oiii,reflection,dark,cygnus | Which kinds of nebula appear, separated by commas: ha (red), oiii (teal), reflection (blue), dark (dust), cygnus (magenta and cyan). Empty: automatic. |
| `--nebula-palette` | enum | `auto` | auto,cool,warm,mixed | Color family of the gas clouds. auto: random. |
| `--nebula` | string | `auto` |  | Gas clouds in the sky. auto: a random amount. off or 0: none. A number from 0 to 2 sets the amount. |
| `--bright-stars` | float | `1` | 0 to 2 | Brightness of a few bright stars that make the bending of light easy to follow. |

## Image

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--film-grain` | float | `0.001` | 0 to 0.01 | Subtle film grain. Flight camera only. 0 turns it off; black stays black. |
| `--vignette` | float | `0.12` | 0 to 1 | Darkens the corners of the frame. Flight camera only. 0 turns it off. |
| `--auto-exposure` | enum | `on` | off,on | Flight camera adjusts brightness like an eye: darkens over 1.5 s as it nears the black hole and recovers over 7 s. |
| `--flight-dust` | enum | `on` | off,on | Sparse dust particles that streak past at speed. Invisible when the camera is still. Flight camera only. |
| `--edge-ca` | float | `0.35` | 0 to 2 | Slight red and blue separation at high-contrast edges, like a real lens. Flight camera only. 0 turns it off. |
| `--anamorphic` | float | `0.03` | 0 to 1 | Horizontal light streak across bright sources, like a widescreen film lens. Flight camera only. 0 turns it off. |
| `--flight-glare` | float | `0.12` | 0 to 1 | Soft glow around bright light sources, like a real lens. Flight camera only. 0 turns it off. |
| `--exposure` | float | `1` | 0.2 to 4 | Overall brightness. |
| `--bloom` | float | `1` | 0 to 3 | Strength of the glow around the black hole, relative to the palette's own glow. The stylized, kipthorne and thermal palettes have none. |
| `--tonemap` | enum | `classic` | classic,luminance,aces,agx | How bright colors are fitted to the screen. classic: the original. luminance: keeps colors in bright areas. aces: film-like. agx: film-like, softer highlights. |
| `--hdr` | enum | `off` | off,on | Render in high precision so very bright areas keep their detail before tone mapping. Falls back to off on GPUs that cannot. |
| `--bloom-mode` | enum | `legacy` | legacy,karis | legacy: the palette's own glow. karis: a soft, wide glow from all bright areas, without sparkle; Bloom sets its strength. |
| `--auto-exposure-mode` | enum | `flight` | flight,histogram | flight: brightness follows the camera's distance. histogram: brightness follows the picture itself. |
| `--grade` | float | `0` | 0 to 1 | A slight vignette and film grain on the final picture. 0: none. |
| `--adapt` | bool | `false` |  | Measure the brightness of the finished picture twice a second and ease it toward a mid gray over two seconds. |
| `--shutter` | float | `0` | 0 to 360 | Motion blur, as a camera shutter angle in degrees. Needs smoothing (anti-aliasing) on. 0 turns it off. |

## Overlay

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--caption` | enum | `auto` | auto,off,always | Name of the object shown. auto: for the first 12 seconds. always: stays on. off: hidden. |
| `--hud-style` | enum | `orbit` | off,classic,orbit,rail,chrono,minimal | orbit: arcs and a clock dial. rail: a distance ruler from the horizon outward. chrono: large clocks and a data grid. minimal: distance and clocks only. classic: four small corners. off: none. |
| `--hud-readouts` | string | `(empty)` | object,mass,distance,clocks,rate,redshift,orbit,picture-speed,light-delay,shadow,sky,tide,thrust,isco,spin,guide,disk-clock,seed,render,scene,record | Choose the readouts yourself (orbit, rail, chrono and minimal). Empty: the set that comes with the style. |
| `--hud-hide` | string | `(empty)` | object,mass,distance,clocks,rate,redshift,orbit,picture-speed,light-delay,shadow,sky,tide,thrust,isco,spin,guide,disk-clock,seed,render,scene,record | Readouts to leave out of the style's set. |
| `--hud-units` | enum | `auto` | auto,metric,imperial,rs | auto: miles for a US locale, else kilometres. rs: Schwarzschild radii only. |
| `--hud-position` | enum | `auto` | auto,corners,left,right,top,bottom | Where the readouts sit. auto: as the style is designed. corners: the same without the range arc or rail. |
| `--hud-size` | float | `1` | 0.75 to 2 | Readout size. |
| `--hud-opacity` | float | `0.85` | 0.2 to 1 | Readout opacity. |
| `--hud-color` | enum | `palette` | palette,amber,ice,white | palette: an accent that follows the palette. |
| `--hud-tags` | enum | `full` | full,short | Each figure says whether it is true of the view, of a model, or illustrative. Short abbreviates the tags; they are always shown. |
| `--hud-clock` | enum | `gravity` | gravity,gravity-speed | gravity: the slowing of a clock hovering at this distance. gravity-speed: also the drawn picture speed. |
| `--hud-what-if` | enum | `off` | off,1.5,1.1,1.01,tour | Add the clock rate at a radius the camera is not at, marked WHAT IF. |
| `--telemetry-contrast` | bool | `true` |  | Keep readouts readable over bright areas: a darker backing behind the text, or, in the classic style, switching between amber and dark ink. |
| `--telemetry` | bool | `true` |  | On-screen readouts about the object, the view and time. The style is set by Readout style. |
| `--scale-reference` | bool | `true` |  | Draw something familiar to scale against the black hole (a flat comparison, not lensed): a city, the Moon, the Earth, the Sun or a planet's orbit, whichever suits the mass. |
| `--promo` | bool | `true` |  | Show www.ncz-os.com at the bottom of the screen. |
| `--facts` | bool | `true` |  | A short fact about black holes under the link, changing about every 12 seconds. |
| `--data-screen` | bool | `true` |  | Show the data page about the black hole: on your other displays while the main display shows the scene, or over the picture when there is one display. Off: no data page. Applies when running full screen as a screensaver. |
| `--telemetry-font` | enum | `hud` | hud,classic | Classic readout style only. hud: square display font. classic: the original small font. |

## System

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|

## Infall and mass environments

Single-hole scenes select the stellar profile below 100 solar masses, the
intermediate profile from 100 up to 100,000, and the supermassive profile
at 100,000 and above. A scene without a physical mass uses the
supermassive mix. Single-hole presets default to `infall=normal`, with
light infall by default on the weak tier. The EHT presets disable infall.
The stellar environment suppresses the background nebula by default and
preserves explicit nebula settings. `environment=off` or `infall=off` bypasses the
added environment.

**INTENDED look change.** With infall enabled, the nucleus appears in every
supermassive single-hole run, including about half of auto-mass launches.
The supermassive profile also adds the nucleus in quasar and galaxy-zoom scenes.
Use `--environment=off` to disable the environment or `--torus=off --clouds=off`
to remove the dust and line clouds while keeping the nuclear star cluster.

The torus is a thick annular shell
from 3 to 6 times the disk's outer radius. Its angular boundary softens toward
the pole. Sightlines from outside the inner cavity can obscure the disk
near the plane. Close flybys can enter the cavity and see the disk directly.
Set `disk-inclination` and camera `inclination` separately when composing a
fixed shot. Camera elevation and disk inclination use complementary angles.

Light uses three samples per shell chord and rich uses eight. Straight chords
through the outer dust avoid forward and inverse trajectory lookups per dust
sample. The bent-ray disk hit limits each chord. The same chord model dims
the background, jet and particles according to how much dust lies in front.
The seeded disk noise bake supplies clumps and a separate thin layer of
extinction lanes through the cluster. This is an artistic attenuation and
warm-rim model with no physical dust properties or radiative transfer.
Numeric `torus` values such as `0.3` warn and are ignored on the command line,
in saved configs and in `NCZ_BLACKHOLE_TORUS`. The valid setting from another
source applies, or `auto` by default. Use `torus-density` to set the strength.

The line clouds use red H-alpha, teal [O III] and mixed display colors.
Compact eccentric orbits move faster near the disk. Larger, slower clouds
brighten near the polar ends of their inclined orbits. Some clouds follow
finite inflowing or outgoing tracks and fade before replacement. The shared g factor
shifts brightness and line color. Disk distance and latitude set the
illumination. The cluster uses circular test-particle orbits and point
sprites with a straight projection. The rendered star orbits occupy roughly
0.55 to 6 outer disk radii, with a floor of 5 Schwarzschild radii. All of these
lengths, population sizes, clocks and appearances are compressed for display.

Auto uses the launch GPU class. An explicit quality tier overrides that
choice for the nucleus.

| Tier | Cluster stars | Line clouds, light / normal / rich |
|---|---:|---:|
| Low | 150 | 8 / 8 / 8 |
| Medium | 500 | 8 / 20 / 20 |
| High and ultra | 1500 | 8 / 24 / 48 |

The M87* and Sagittarius A* presets disable infall, torus and clouds.

| Environment | Stars / clouds / debris / comets / streams (%) | Bound semimajor axis (rs) | Rich caps, low / medium / high / ultra |
|---|---|---|---|
| Stellar | 8 / 49 / 33 / 8 / 2 | 5–36 | 12 / 16 / 22 / 28 |
| Intermediate | 76 / 4 / 10 / 3 / 7 | 6–50 | 12 / 24 / 48 / 64 |
| Supermassive | 49 / 19 / 18 / 5 / 9 | 5–58 | 12 / 24 / 48 / 64 |

Light uses about half the profile cap above low tier. Normal uses about
four fifths. Both use up to 12 on low tier. A seeded subset of stars
use semimajor axes of 60–108 rs. Eccentricities reach 0.55 and orbital
normals are isotropic. The intermediate mix favors older yellow and red
stars. Stellar adds a feeding companion and a clear default background.
The nuclear cluster, debris distances and angular sizes use artistic scale
compression. Cloud emission colors, heating and tidal tails are illustrative.

One animation second advances 24 rs/c of coordinate time, before applying
the user speed and infall time multiplier. Circular periods at 15, 24 and
46 rs are about 22, 44 and 116 animation seconds. Replacement arrivals are
exponentially spaced with a mean of one attempt per animation second
times the spawn-rate multiplier. An arrival fills a vacant slot. Randomize
changes density and class weights using named seed streams when those
settings are unpinned.

## EHT beam

The EHT palette uses false color. The telescope blur is OFF by default for
M87* and Sagittarius A* (operator decision, 2026-12-03): both presets ship
`eht-beam=0` and leave the new `eht-look` toggle at `false`, so they keep the
sharp ray-traced image. Turn on `eht-look` for the 20 µas Gaussian beam, or
set the advanced `eht-beam` to another width. Effective FWHM = `eht-beam` when
it is > 0, else 20 µas when `eht-look` is true, else 0. Scenes without a known
mass and distance keep the sharp image and print the existing stderr note. The Schwarzschild shadow diameter uses
`2 sqrt(27) GM / (c² D)` with the preset mass and source distance.
The nominal models give about 40 µas at 16.8 Mpc for M87* and 52 µas
at 7.9 kpc for Sagittarius A*. Published ring diameters and model shadow
diameters can differ. The beam converts angular FWHM to pixels using the
rendered shadow diameter, then divides by 2.3548 to get Gaussian sigma.
Each axis uses normalized weights out to four sigma, capped at a radius of
100 pixels. At the tested preset widths and at sigma 25 pixels, the kernel
variance is within 1% of the requested variance. The cap narrows very wide
beams at high resolutions. The overlay stays sharp.

The GPU separable pass uploads `BH_BEAM_RADIUS + 1 = 101` weights (26+ uniform
vectors) to the fragment stage. OpenGL ES 3.0 (Table 6.32) guarantees a minimum
`GL_MAX_FRAGMENT_UNIFORM_VECTORS` of 224, so every compliant GLES3 driver
links the program; the only devices that can fall below this floor are
non-compliant ones, which fail linking once, clear `beam_program`, and
degrade to the CPU separable pass for the run.

## Performance notes

`quality=auto` (default) with `adaptive=true` adapts the ray-step budget to the display refresh; see `BLACKHOLE-STUTTER.md`. `NCZ_BLACKHOLE_PERF_LOG=2` prints frame-time statistics. At startup the shader omits thermal code when the palette sequence excludes thermal, ember, frost, and lilac. Palette changes during a run cross-fade over `palette-transition` seconds. Render resolution is a shared, generic option (`--render-scale`, `--max-render-height`, `--render-scale-mode`, see `RENDER-AND-GUARD.md`).

## Flyby camera paths

`auto` is the original per-launch path for the single hole in the classic style (default), and the director for the scenes and for `--style=enhanced`. The director (see `BLACKHOLE-SCENES-DESIGN.md`) plays seeded observation chapters (establish, approach, reveal as the camera rises out of the disk plane, dwell, withdraw) that never cut, with the disk normal as up (no roll) and distances derived from the disk size. The galaxy zoom keeps its own camera. `probe` (a real hyperbolic flyby flown as the spacecraft), `legacy` is the earlier per-launch random path (zoom-whirl or hyperbolic flyby, tilted and precessing disk). The other types are deterministic functions of time and the seed: `orbit`/`slow-orbit` (circular, one revolution per cycle of 60/180 s), `equatorial` (hyperbolic pass in the disk plane), `polar` (pass over the poles), `plunge` (dive to `distance-min` and out), `slingshot` (eccentricity 1.18, swings through about 285 degrees), `drift` (slow closed wandering), `random` (a type per cycle). Types that do not close on themselves fade through black for 1.2 s at each cycle boundary. The camera never goes closer than 3.2 Schwarzschild radii, and each path has its own default distance range (orbit 11 to 16, equatorial 6.5 to 30, polar 7.5 to 30, plunge 3.8 to 26, slingshot 4.6 to 34, drift 9 to 20).

## Doppler and jets

The single-hole disk uses the local Schwarzschild circular speed and the actual future-directed photon direction. The Doppler color controls retain their palette effects; they do not change the orbital velocity or the shared bolometric transport. Single-hole jets use the same atlas path and shared bolometric transport as the disk (model below). Optional multi-object scene jets remain straight-ray artistic cones, not magnetohydrodynamic flows.

## Physics uniforms

| Uniform | Purpose |
|---|---|
| `u_thermal` | Visible Planck radiance lookup for thermal. |
| `u_thermal_exposure` | Scene-wide gain from the unshifted disk reference. |
| `u_hardening` | Color temperature multiplier, floored at 1. |
| `u_delay` | Single-hole coordinate-delay atlas. |
| `u_delay_on` | Enables retarded time on supported disk crossings. |
| `u_radio` | Selects the single-hole radio volume. |
| `u_shear` | Orbital advection strength for procedural turbulence. |
| `u_shear_phase[0…15]` | Wrapped angular phases for the turbulence bands. |

## Single-hole propagation contract — 2026-11-08

This section supersedes earlier descriptions of single-hole propagation,
synthetic rings, translucent disk crossings, Kerr capture masks, corona and
volume effects. It applies to both classic and enhanced styles, every palette,
and every single-hole quality tier, including light quality.

The source is an opaque, isotropically emitting thin surface, with inner edge
the clipped spin-dependent ISCO (3 rs at zero spin) and outer edge `disk-outer`. Emission texture is procedural, not
fluid dynamics. The first emitting-annulus intersection blocks everything
behind it. Crossings through the central gap still count toward image order.
Foreground disk emission can physically appear inside the critical impact
circle; the shadow-only gate therefore disables the disk rather than painting
a circular cutout over it. Exactly coplanar rays use the empty-sheet limit.

Startup builds two impact branches with 2048 rows each and 512 samples per row,
in double precision, from `u'' = -u + 1.5 u*u` (`rs=1`). Forward phase and inverse
radius atlases occupy 16 MiB in R32F, with 32 KiB of endpoint data. Two array layers per atlas keep each
texture dimension within the ES3 minimum 2048 limit. Impact sampling
is logarithmic near `bc = 3*sqrt(3)/2`. RK4 steps are at most 0.001 radians;
near-critical trajectories complete at their turning point or horizon before
being stored. Construction failure stops initialization. No per-frame marcher
or exhausted-as-escaped state exists in this tier. Bilinear interpolation uses
explicit texel reads, so float-linear texture support is unnecessary.

A static local observer at radius R initializes `b = R sin(alpha)/sqrt(1-1/R)`.
Disk-plane crossings have analytic angles `atan2(-A,B)+k*pi`; the atlas supplies
their radii. For the thermal palette, the same local frequency shift enters the observed temperature before the Planck lookup. The same endpoint supplies the asymptotic sky direction, so stars
and the far disk bend through the same geometry. Local velocity has magnitude
`sqrt(1/[2(r-1)])`, with the sign from rotation. The future-directed photon is
the reverse of the traced ray, reconstructed in the local static tetrad.
Art-directed palette chromaticity is normalized to its unshifted emitted luminance,
so spectral color mapping does not add a second intensity law.
Art-directed disk palettes receive the bolometric `I_obs = g^4 I_em`, with
`g = sqrt((1-1/r)/(1-1/R))/(gamma*(1-v dot n))`. No azimuth-only Doppler factor,
palette-specific intensity exponent, arbitrary sheet transparency or extra
copy of a disk crossing remains in this path.

`photon-ring` and `images` retain their names, ranges, defaults and preset values.
They scale only radiance at real intersections of geometric order k >= 2 by
`1 + photon-ring + 0.25*images`. At zero the physical images remain. These
nonzero gains are explicit artistic exposure controls, not a demagnification
law; geometric compression determines image width. In particular `exp(-pi)`
is an asymptotic half-orbit width ratio, not a universal secondary/primary
brightness ratio. The thermal palette uses a Planck spectrum.

`spin` sets the disk edge and pattern speed. Spacetime remains Schwarzschild. The
dust torus, companion, corona, legacy volume flows and whitehole interior emission
are disabled in the single-hole thin-surface tier, even when a legacy preset
requests them. Their option names still parse and their implementations remain
available to the approximate scene paths where supported. `lensing=false` is
an approximate-scene debug control; single-hole Schwarzschild lensing stays on.
`bloom` no longer draws an impact-space halo. Multi-body, tidal-disruption and
galaxy-zoom propagation remain artistic approximations and are not covered by
the exact single-hole claim.

The cheaper fallback is lower render resolution through the existing shared
render-scale governor, not shortened trajectories. The quality and adaptive
step controls, including `capture-steps`, still control the approximate scene
marchers. Single-hole captures are independent of `capture-steps`; spatial
convergence is controlled by `capture-supersample` and output resolution.

Bounds and measurements: the table excludes `abs(b/bc-1) < exp(-16)` and covers
impact up to about 5323 rs. Excluded critical rays are unresolved/dark, never
escaped; a maximum of 12 candidate plane crossings is enumerated. A numeric gate verifies
that this cap covers every stored endpoint. There is no certified all-camera
flux bound for the unresolved strip. Live pixels near the critical curve use
four subpixel radiance samples; captures use their configured full-frame jitter.
The numeric tests measure a finite sample, not uniform certification: 4000
off-grid disk samples give maximum phase error 4.565e-5 radians and relative
radius error 1.372e-4. Thus the earlier proposed 1e-5 / 1e-4 thresholds are not
claimed. A 8192-to-16384-ray face-on framebuffer fixture changes higher-order
luma integral by 0.091%, below its 0.5% gate. Hardware frame time on Mali-G720,
full-image convergence and the operator's visual assessment are not measured.

Telemetry is drawn once after display conversion. Captures average scene
radiance first, then composite a premultiplied glyph layer; untouched pixels
retain the original float precision. Glyph geometry scales from 16 pixels high
at 1080p to 32 at 2160p. Real EGL framebuffer tests require nonzero glyph pixels
inside all four corners, no pixels outside their layout, and immunity to a
stale scissor rectangle.


## Single-hole jets and precision regression gates (2026-11-08)

The optically thin jet is a phenomenological synchrotron emissivity model,
not GRMHD. Its bulk speed is `JET_BETA = 0.65 c` (Lorentz factor 1.316).
Both poles use `transportG4`, also used by the disk, with velocity directed
outward along their respective axes and the local future-directed photon.
At equal radius the head-on approaching/receding ratio is
`((1 + 0.65)/(1 - 0.65))^4 = 493.92795` before tone mapping.
`jet-asymmetry` additionally interpolates the intrinsic positive/negative
pole weights from 1/1 to 1.5/0.5; it does not replace Doppler boosting.

The width is `0.16 + tan(jet-opening)*sqrt(h*(h+8))` in rs: approximately
parabolic near the base, conical far away. A Gaussian spine and faint Gaussian
sheath soften the edge and provide slight limb brightening. The base ramps
smoothly from 1.5 to 4 rs; emission decays as `exp(-h/jet-length)/(1+0.12h)`
and tapers to zero between three and four length scales. The compact knot
pattern has 5 rs spacing and advects at 0.65 rs per simulation time unit;
seeded phase, a 0.10-width helical displacement, and 12% aligned filament
modulation add structure without texture fetches. This inexpensive pattern
speed is a coordinate-time visual model, not retarded-time plasma evolution.
The core mixes 80% toward white at launch and cools toward the active palette
accent across its width and along its height. Existing axis selection,
enhanced-style precession, duty envelope, jet intensity and length apply.

Quadrature takes **32 samples per ray, or 16 with BH_LIGHT**, at fixed phase
midpoints on the very same inverse atlas used for disk intersections. Each
sample uses four R32F texel reads; interval trimming adds one forward-atlas
lookup (four texels). Sample positions and local photon directions are
reconstructed from the ray-plane basis. Proper path weights are
`r*dphi/(b*u*sqrt(1-u))`. Integration stops at the first opaque emitting disk
crossing or the horizon; the finite jet volume truncates the escaping tail.
Thus foreground emission can appear over the shadow while hidden emission
cannot leak through the disk. `jet=0` or zero duty skips the entire quadrature.
Narrow structures may still require higher quadrature resolution: these are
bounded-cost samples, not a convergence or Mali frame-rate guarantee.

The dusty torus stays disabled in the single-hole tier: correct absorption
would require an additional ordered volume integral and budget measurement.
In the 384×256 software GLES regression scene, mean display luminance in
the central 96×96 pixels at 85° from the pole is about 0.41 times the 20°
value with rich dust. The 85° view retains about 0.52 of its clear luminance.

At 1080p on llvmpipe, the weak-class light setting took 134.0 ms versus
128.5 ms on the base, a 4.3% increase. In a separate edge-on capture with jets
and line clouds off, three-sample straight chords took 51.3 ms versus 72.0 ms
for a three-sample prototype using the bent-ray atlas. The prototype skipped
the separate extinction lanes. These are medians of five warmed
draw-and-readback samples from `NCZ_BLACKHOLE_PERF_LOG=1`.
Live GPU timings still need measurement.

Seed offsets used by disk noise and the 2D hash are reduced modulo 8191 before
adding fractional spatial coordinates. A full uint32 seed times 0.01 can be
37 million, where float32 spacing is 4: this produced piecewise-constant
noise coordinates and visible boundaries. The bake remains periodic; neither
the atlas branch boundaries nor the tile wrap needed changing. The disk-only
GPU gate uses seed 3712981811 and bounds relative luma steps across 0.0001 rs
at 0.5%, for both baked and procedural noise. Seed reduction changes the
texture realization for large seeds; deterministic repeatability is retained.

Telemetry framebuffer tests compare every lit and unlit glyph texel with the
font table at integer 1x/2x/3x scales, and all four corners at 1080p/2160p.
PASS 1 read bits 31..27 instead of 28..24; PASS 2 corrected that error.
Layout margins now snap to pixels and atlas interpolation uses high precision.
The production capture tone mapper and PNG writer preserve all 4096 distinct
levels of a smooth ramp. No extra dither or contrast change was introduced.

## Flight camera

See [flight model, options, bounds, shot list and plan mapping](BLACKHOLE-FLIGHT-CAMERA.md).
Single-hole auto/director defaults to `flightcam=on`; use `flightcam=off` for the previous motion.

### Readout styles

`hud-style` picks what the readouts look like: `orbit` (default: arcs and a clock
dial), `rail` (a distance ruler from the horizon outward), `chrono` (large clocks
and a data grid), `minimal` (distance and clocks), `classic` (the four small
corners described below) and `off`. `telemetry=off` also turns them off.

Readouts from the camera (distance, clocks, rates and the figures that follow
from them) appear only in the single black hole, quasar and tidal disruption
scenes. Other scenes show the object name and the scene notes.

* **Ship clock and far-away clock.** 1 second on screen is 1 second far away.
  The ship clock is that of a ship hovering at each point of the path for as
  long as the screen showed it, not of a ship flying the path (the flight is a
  time-lapse). It runs at sqrt(1 - r_s / r), with `hud-clock=gravity-speed` also
  slowed by the drawn picture speed. Both clocks count only while there is a
  camera figure to read, so the gap between them covers the same time. A new
  scene, seed or object starts both clocks again (without a flight
  plan, so does the redraw at each cycle).
* **Tags.** VIEW is true of the drawn camera, MODEL of an imagined ship at this
  radius, GUIDE is the Newtonian guide path, WHAT IF a radius the camera is not
  at, ILLUSTR. an invented object value.
* **If you were closer** (`hud-what-if`) is off by default.
* Figures that are not defined at the camera radius are left out: there is no
  stable orbit inside the innermost stable orbit, and no hovering at or inside
  the horizon.
* Readouts that do not fit a small frame are dropped from the end of the list.

### Telemetry font metrics

`telemetry-font=hud` is the default; `classic` selects the unchanged 5x8
bitmap. Both cover ASCII 0x20–0x7f. HUD uses original squared 7x11 drawings,
chamfered corners, ten-row capitals, a slashed zero and small caps (a/A through
z/Z are the only aliases). `1`, `I`, `l` (drawn as L) and `|` are distinct.
The composer uses `deg`, `R_s`, `a/M`, `dTau/dt`, `px`, `fps`, `0x` and `m:ss`;
it does not emit a Unicode degree sign. UTF-8 is outside this ASCII atlas contract.
HUD DEL is a diagnostic lozenge; classic retains its original blank DEL.

| Short side | HUD scale / cap height | Classic scale / cap height |
| --- | --- | --- |
| 720 | 1 / 10 px | 1 / 7 px |
| 1080 | 1 / 10 px | 2 / 14 px |
| 1440 | 2 / 20 px | 2 / 14 px |
| 2160 | 3 / 30 px | 4 / 28 px |

The larger grid improves the drawings, but integer sampling cannot supply
14–16px HUD caps at 1080p: 1x is 10px and 2x is 20px. The smaller choice
keeps the HUD compact; operator approval of that size remains necessary.
HUD rounds the target cell height (16 * short-side / 1080) to the closest
integer scale; classic retains floor scaling. Both have a one-cell floor.
Portrait uses the short side to avoid inflated text. Sampling is nearest,
origins are integer pixels, and every native stroke is one texel; no blur,
glow or fractional scaling is used.

HUD advances by 9 * scale and lines by 12 * scale; classic uses 6 and 9.
Digits have equal advance and seven-texel HUD ink width. Wide glyphs have zero
internal side bearing; HUD adds two texels of external tracking, classic one.
A blank final row separates HUD baselines. Block dimensions include the last
cell but exclude trailing tracking. Margins are rounded 3% of the short side;
lines are clipped to at most 18 ASCII characters and the available half-frame.
Frames too small for eight characters and four lines per corner are omitted.
The shader receives cell dimensions from the same font metrics as layout.
Both textures use a padded 128x72 R8 atlas (18 KiB total), two persistent
textures, and one instanced draw call per overlay. Font selection does not
change the three-float instance format.

### PASS 6 baked background

`nebula=auto|off|<0..2>` defaults to a seeded amount. Numeric presets remain
compatible. `nebula-palette=auto|cool|warm|mixed` selects emission colors.
`sky-extras=off|on` defaults on and controls distant galaxies, clusters and
absorbing dust. Set both `nebula=off` and `sky-extras=off` for an empty background
behind the procedural stars. These are artistic skies, baked once per launch
into a mipmapped 256-square linear RGBA8 cubemap (about 2 MiB).

`mass=auto|off|<Msun>` defaults to a log-uniform 5..1e10 solar-mass draw, with
named presets that pin published mass estimates. The cinematic distance
law ranges from 42 to 5.4 rs (far distance twice that); heavy holes animate
more slowly. `lens-boost=1..2` is an artistic gain on background deflection
only, identity at 1; auto mass selects 1.25 unless explicitly overridden.
The underscore-named options document gives the formulas and physical units.

### PASS 6 ejecta and galaxy rendering

`ejecta=off|on|rich` (on by default) adds clump cells, travelling shells and
seeded bursts inside the existing jet quadrature (16 light / 32 rich samples).
`ejecta-rate=0..4` sets their speed; zero disables added emission. There are no
sprites or extra ray samples. These are analytic artistic winds, not ballistic
particle simulations. The jet switch still gates the entire outflow.

`galaxy-object=auto|m87|sgra|cygnus-a|3c-273|centaurus-a|ton-618|random|off` and
`galaxy-type=auto|spiral|flocculent|barred|lenticular|elliptical|irregular|ring|edge-on|interacting|multi-arm|weak-bar|ringed-bar|starburst|e0|e1|e2|e3|e4|e5|e6|e7`
select the nucleus and shape. An explicit type overrides the catalog shape.
Auto uses the catalog host when known. Random cycles through all 21 shapes.
Sgr A* suppresses the jet. Two 2048-square mipmapped RGBA8 textures store
the galaxy and nuclear light with dust extinction. A 1024-square RG8 texture
stores total and blue stellar light. The zoom uses this baked dust by default.
Set `--torus=rich` or `--torus=light` to add a volumetric shell when the
supermassive environment is active. The disk and shadow use the single-hole
trajectory atlas. The initial distance is 26,000 rs and the approach distance
follows the mass law up to 8 rs. In the 80-second cycle the portrait holds
through 12.8 seconds and the camera reaches the close view at 30.4 seconds.
Galaxy lengths and times are compressed for display.

For local performance diagnosis, `NCZ_BH_FRAME_TIMING=1` prints synchronized
draw wall time, including uniform uploads and driver work but excluding
capture readback and PNG encoding. It calls glFinish only when requested;
normal presentation has no added synchronization. Software measurements do
not certify the Mali frame-time or startup budget.

PASS 7 rendering notes: `ejecta=on|rich` launches sparse clumps on finite,
constant-deceleration outflow segments; their velocity drives their own Doppler
transport. These artistically compressed segments fade before turnaround and
are not GR particle trajectories. `ejecta=off` preserves the PASS 6 frame.

Galaxy zoom uses two deterministic, mipmapped 2048-square clipmaps, the inner
one covering 1/32 of the outer width. Their overlap fades continuously by
footprint and distance from the inner boundary. Sgr A* adds eight resolved
circular stellar orbits with Kepler radius-dependent angular speeds and a
ring-like nuclear flow. The lengths, orbital elements and stellar sizes are
illustrative. M87 adds a short one-sided jet to a
spheroidal host with a diffuse halo. In the galaxy zoom, radio jets use a
projected false-colour overlay all the way to the shadow. This keeps both
sides of Cygnus A visible over the disk. The overlay follows the jet axis,
strength and duty settings and uses its own widths, knots and colours.

The second clipmap uses about 21.3 MiB including mipmaps. Runtime sampling adds
one filtered texture fetch and replaces the former analytic nuclear Gaussian;
there are no additional ray steps or per-pixel particle/star loops. The Sgr A*
clipmap coordinates rotate for its stellar orbits. Mali's 10% timing limit still
requires measurement on Mali hardware.
