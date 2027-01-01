# Black hole saver options

Every option `blackhole_gles3` exposes, every shader uniform it drives,
which are runtime versus compile-time, and the render pipeline in order.
Single source of truth: the `BH_OPTS` table in `src/blackhole_opts.h`;
the option rows below are generated from
`assets/screensaver-chooser/options/blackhole.tsv`, which the
`blackhole-schema-in-sync` meson test checks against the binary
`--dump-schema` output. Uniforms live in `src/gles3_blackhole.c`
(locations bound with the `L` / `LS` macros, set per frame in
`bh_frame_uniforms` and the draw pass). `tools/tests/test_blackhole_options_doc.py`
asserts every option and uniform name in this doc exists in the source.

## Runtime versus compile-time

- **Runtime** (this doc): all 197 options below. Set via command line,
  `NCZ_BLACKHOLE_*` environment, the saved config file, presets, or the
  chooser plugin (TSV + env column). Parsed once per launch in
  `ncz_hack_preinit` (`src/gles3_blackhole.c`), resolved in `bh_resolve`;
  per-frame values flow through `bh_frame_uniforms`. `quality`, `adaptive`,
  `seed`, capture options and `randomize` ranges take effect without rebuilding.
- **Compile-time**: the `NCZ_GLES3_BUILD` guard, the `-DHACK_TABLE=` linkage
  and the installed shader `vendor/blackhole/blackhole.frag` (`meson.build`);
  which hacks ship is the `ncz_ship_bins` install list. GPU-class gating
  (`ncz_gpu_tier`, heavy pool) is decided at runtime from compiled-in tables.
- **Chooser/plugin layer**: `assets/screensaver-chooser/options/blackhole.tsv`
  mirrors `BH_OPTS` (name, type, default, range, choices, env) for the
  screensaver plugin UI; the last column is the `NCZ_BLACKHOLE_*` env name.
- **Randomize ranges**: `randomize=look|everything` re-rolls inside the safe
  ranges in `docs/BLACKHOLE-RANDOMIZE.md`, seeded by `seed` / `NCZ_BLACKHOLE_SEED`.

## Options

| name | type | default | range / choices | unit | env | group | meaning |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `preset` | string | `` |  |  | `NCZ_BLACKHOLE_PRESET` | Style | A named bundle of settings. Settings you change here still apply on top of it. Empty: none. |
| `catalog-object` | enum | `auto` | auto,off |  | `NCZ_BLACKHOLE_CATALOG_OBJECT` | Scene | auto: show real black holes with their measured mass, spin and angle, named on screen. off: invented black holes. |
| `randomize` | enum | `off` | off,look,everything |  | `NCZ_BLACKHOLE_RANDOMIZE` | Style | Pick new values on every start. off: keep your settings. look: new palette and look settings within safe ranges. everything: also a random scene this computer can run. Set Random seed to repeat a roll. |
| `shuffle` | int | `0` |  | 0..4294967295 | `NCZ_BLACKHOLE_SHUFFLE` | Style | Set by the Randomize button: a scene, colors and view for whatever you have not chosen yourself. 0: not used. |
| `palette` | enum | `kipthorne` | stylized,kipthorne,thermal,singularity,slingshot,whitehole,eht,psychedelic,synthwave,cygnus,ember,frost,lilac,holidays,halloween,winter,valentine,stpatrick,independence,pride,lunarnew,diwali,thanksgiving,easter,hanukkah,christmas,random |  | `NCZ_BLACKHOLE_PALETTE` | Palette | Colors of the disk and glow. random: new colors at every start and scene change. holidays: holiday colors by the date. stylized: the original look. kipthorne: warm amber, as in Interstellar. thermal: color-coded temperature, not true color: deep red for the coolest gas, then orange, white, and blue-white at the hottest inner edge. singularity: white on black. eht: false color for radio brightness (EHT). Other palettes: slingshot, whitehole, psychedelic, synthwave, cygnus, ember, frost, lilac, and holiday palettes. |
| `eht-look` | bool | `false` |  |  | `NCZ_BLACKHOLE_EHT_LOOK` | Style | Blur the image the way the Event Horizon Telescope saw it. Applies to real objects with a known mass and distance (Sgr A*, M87*). |
| `eht-beam` | float | `0` | 0..60 | µas | `NCZ_BLACKHOLE_EHT_BEAM` | Style | Blur size in microarcseconds. 0 turns it off. A value here overrides Telescope blur. |
| `eht-distance` | float | `0` | 0..1000 | Mpc | `NCZ_BLACKHOLE_EHT_DISTANCE` | Style | Distance to the object for the telescope blur, in megaparsecs. 0 uses the preset's distance. |
| `palette-transition` | float | `8` | 0..120 | s | `NCZ_BLACKHOLE_PALETTE_TRANSITION` | Palette | Seconds to fade from one palette to the next. 0 switches at once. |
| `cycle-palettes` | string | `` | stylized,kipthorne,thermal,singularity,slingshot,whitehole,eht,psychedelic,synthwave,cygnus,ember,frost,lilac,halloween,winter,valentine,stpatrick,independence,pride,lunarnew,diwali,thanksgiving,easter,hanukkah,christmas |  | `NCZ_BLACKHOLE_CYCLE_PALETTES` | Palette | Palettes to rotate through, separated by commas. Empty: no rotation. |
| `cycle-interval` | float | `90` | 5..3600 | s | `NCZ_BLACKHOLE_CYCLE_INTERVAL` | Palette | Seconds each palette stays on screen before fading to the next. |
| `exposure` | float | `1` | 0.2..4 | x | `NCZ_BLACKHOLE_EXPOSURE` | Image | Overall brightness. |
| `disk-brightness` | float | `1` | 0.2..3 |  | `NCZ_BLACKHOLE_DISK_BRIGHTNESS` | Style | Brightness of the glowing disk. |
| `accretion-rate` | float | `1` | 0..4 | x | `NCZ_BLACKHOLE_ACCRETION_RATE` | Physics | Relative gas supply at fixed Eddington scaling. Larger values raise brightness, thickness and temperature. |
| `disk-emission` | float | `1` | 0..1 | x | `NCZ_BLACKHOLE_DISK_EMISSION` | Style | How much light the disk gives off. 0 removes the disk and leaves the black shadow and the bent starlight. |
| `turbulence` | float | `0` | 0..1 |  | `NCZ_BLACKHOLE_TURBULENCE` | Style | Moving, churning structure in the glowing gas. 0 turns it off. |
| `baked-noise` | enum | `on` | on,off |  | `NCZ_BLACKHOLE_BAKED_NOISE` | System | Compute the disk texture once at start instead of every frame. Same look, less GPU work. |
| `layers` | enum | `auto` | auto,basic,none |  | `NCZ_BLACKHOLE_LAYERS` | Style | Auto uses the scene defaults. Basic hides jets, nebulae, and backdrop galaxies. None also simplifies disk folds, companions, ambient volumes, and tidal bodies. |
| `flow` | enum | `disk` | disk,torus,riaf,spherical |  | `NCZ_BLACKHOLE_FLOW` | Physics | disk: a thin flat disk. torus: a thick ring of gas. riaf: a thick, dim, puffed-up flow. spherical: gas falling in from all sides. |
| `folded-disk` | enum | `on` | off,on |  | `NCZ_BLACKHOLE_FOLDED_DISK` | Style | Give the thin disk the folded, flared look of a disk made from a torn-apart star: drifting filaments and gas that whitens toward the black hole. Off: a plain flat disk. |
| `flow-extent` | float | `0.5` | 0..1 |  | `NCZ_BLACKHOLE_FLOW_EXTENT` | Physics | Thickness of the torus, riaf and spherical gas shapes. Has no effect on a flat disk. |
| `bloom` | float | `1` | 0..3 |  | `NCZ_BLACKHOLE_BLOOM` | Image | Strength of the glow around the black hole, relative to the palette's own glow. The stylized, kipthorne and thermal palettes have none. |
| `fringe` | float | `0.15` | 0..1 |  | `NCZ_BLACKHOLE_FRINGE` | Style | Cyan and magenta fringe on the bright disk edges (whitehole palette). |
| `beaming` | float | `1` | 0..2 | x | `NCZ_BLACKHOLE_BEAMING` | Style | How much the side of the disk moving toward you brightens, in the palettes that show it. |
| `doppler` | enum | `on` | on,off,cinematic |  | `NCZ_BLACKHOLE_DOPPLER` | Style | Color shift from the disk's motion: the side moving toward you looks bluer. off: no shift. cinematic: a quarter of the real shift. |
| `adapt` | bool | `false` |  |  | `NCZ_BLACKHOLE_ADAPT` | Image | Measure the brightness of the finished picture twice a second and ease it toward a mid gray over two seconds. |
| `shutter` | float | `0` | 0..360 |  | `NCZ_BLACKHOLE_SHUTTER` | Image | Motion blur, as a camera shutter angle in degrees. Needs smoothing (anti-aliasing) on. 0 turns it off. |
| `disk-streaks` | float | `0` | 0..1 |  | `NCZ_BLACKHOLE_DISK_STREAKS` | Style | Stretch the disk texture along its orbit into streaks. 0: no streaks. |
| `disk-shear` | float | `0` | 0..1 |  | `NCZ_BLACKHOLE_DISK_SHEAR` | Style | Let the turbulence wind up with the disk's rotation. 0: no shear. |
| `disk-swirl` | float | `0` | 0..1 |  | `NCZ_BLACKHOLE_DISK_SWIRL` | Style | Wind the disk texture into spiral arms with dark dust lanes, like a galaxy. 0: no swirl. |
| `disk-blackbody` | enum | `off` | off,on |  | `NCZ_BLACKHOLE_DISK_BLACKBODY` | Style | Illustrative blackbody colors, with temperature and contrast remapped for display: the side moving toward you is bluer and brighter, and the disk is hottest near its inner edge. Off: the palette's colors. |
| `disk-core` | float | `0` | 0..2 |  | `NCZ_BLACKHOLE_DISK_CORE` | Style | Make the inner disk hotter: white at the center, fading through yellow and orange to red. 0: no change. |
| `photon-ring-glow` | float | `0` | 0..2 |  | `NCZ_BLACKHOLE_PHOTON_RING_GLOW` | Style | Make the photon ring a thin, bright glow. 0: no added gain. |
| `disk-noise-mode` | enum | `single` | single,dual |  | `NCZ_BLACKHOLE_DISK_NOISE_MODE` | Style | single: one texture layer. dual: two blended layers, so the pattern never winds into thin rings on long runs. |
| `disk-thickness-floor` | float | `0` | 0..2 |  | `NCZ_BLACKHOLE_DISK_THICKNESS_FLOOR` | Style | Give the disk some thickness, so edge-on views show no hard-edged gaps. 0: infinitely thin. |
| `light-travel-time` | bool | `false` |  |  | `NCZ_BLACKHOLE_LIGHT_TRAVEL_TIME` | Physics | Account for the time light takes to cross the scene, so far parts of the disk appear as they were slightly earlier. Single black hole only. |
| `synchrotron` | bool | `false` |  |  | `NCZ_BLACKHOLE_SYNCHROTRON` | Physics | Show the faint radio-wave glow of the gas, colored like an Event Horizon Telescope image. Single black hole only. |
| `hardening` | float | `1` | 1..3 |  | `NCZ_BLACKHOLE_HARDENING` | Style | Make the disk's colors hotter and bluer than its temperature alone. 1: no change. |
| `doppler-shift` | float | `1` | 0..2 |  | `NCZ_BLACKHOLE_DOPPLER_SHIFT` | Style | Strength of the Doppler color shift. 1 is the model's value; above 1 exaggerates it. |
| `stars` | enum | `spectral` | off,spectral |  | `NCZ_BLACKHOLE_STARS` | Sky | Background stars. off: no stars. |
| `temperature-profile` | enum | `page-thorne` | page-thorne,legacy |  | `NCZ_BLACKHOLE_TEMPERATURE_PROFILE` | Physics | page-thorne: the standard physical model of how disk temperature falls with distance. legacy: the original simpler model. |
| `disk-detail` | enum | `filaments` | filaments,legacy |  | `NCZ_BLACKHOLE_DISK_DETAIL` | Style | filaments: fine streams that orbit at different speeds. legacy: the original uniform texture. |
| `flight-glare` | float | `0.12` | 0..1 |  | `NCZ_BLACKHOLE_FLIGHT_GLARE` | Image | Soft glow around bright light sources, like a real lens. Flight camera only. 0 turns it off. |
| `anamorphic` | float | `0.03` | 0..1 |  | `NCZ_BLACKHOLE_ANAMORPHIC` | Image | Horizontal light streak across bright sources, like a widescreen film lens. Flight camera only. 0 turns it off. |
| `edge-ca` | float | `0.35` | 0..2 |  | `NCZ_BLACKHOLE_EDGE_CA` | Image | Slight red and blue separation at high-contrast edges, like a real lens. Flight camera only. 0 turns it off. |
| `autotour` | enum | `auto` | auto,on,off |  | `NCZ_BLACKHOLE_AUTOTOUR` | Camera | The camera flies the scene's named tours, dealt at random, each named on screen. auto: on, unless you set a camera option yourself or capture frames. |
| `autotour-pace` | float | `1` | 0.25..3 |  | `NCZ_BLACKHOLE_AUTOTOUR_PACE` | Camera | Speed of the autotour. 1: about 20 seconds per view. Scenes with events keep the events' timing. |
| `autotour-objects` | bool | `false` |  |  | `NCZ_BLACKHOLE_AUTOTOUR_OBJECTS` | Camera | After a few tours of one object, move on to another object (and scene, with a random scene). |
| `reduce-motion` | bool | `false` |  |  | `NCZ_BLACKHOLE_REDUCE_MOTION` | Camera | The autotour changes view with a short dip to black instead of flying, and drifts very slowly. |
| `flightcam` | enum | `on` | off,on |  | `NCZ_BLACKHOLE_FLIGHTCAM` | Camera | Cinematic camera that flies real-looking orbits past a single black hole. Off uses the classic camera paths (see Camera path). |
| `flightplan` | enum | `auto` | auto,off,long-swing,ring-crossing,over-the-pole,deep-dive,grand-arrival,high-pass,fast-and-far,slow-capture,polar-skim,sun-diver |  | `NCZ_BLACKHOLE_FLIGHTPLAN` | Camera | Which flight the flight camera follows. auto: cycle through all flights. off: classic camera paths. Long Swing (long-swing): A wide, nearly flat sweep that keeps its distance. Ring Crossing (ring-crossing): A close pass, tilted across the disk. Over the Pole (over-the-pole): A steep climb high above the disk. Deep Dive (deep-dive): Fast and very close, on a steep tilt. Grand Arrival (grand-arrival): A broad, steady approach and departure. High Pass (high-pass): A close pass that rises well above the disk. Fast and Far (fast-and-far): A quick flyby seen from a distance. Slow Capture (slow-capture): A slow, close orbit-like pass. Polar Skim (polar-skim): Very close and nearly over the poles. Sun Diver (sun-diver): A fast, flat looping run. |
| `flight-shot` | enum | `auto` | auto,dread,edge,wall,look-up,plunge,reveal,flyby |  | `NCZ_BLACKHOLE_FLIGHT_SHOT` | Camera | Pin one of the seven cinematic shots, or let auto move through all of them. |
| `orbit-e` | float | `0` | 0..5 |  | `NCZ_BLACKHOLE_ORBIT_E` | Camera | Shape of the flight orbit: 0 uses the flight plan's own value, higher values stretch the orbit. Flight camera only. |
| `periapsis` | float | `0` | 0..60 |  | `NCZ_BLACKHOLE_PERIAPSIS` | Camera | Closest distance of the flight orbit, in black hole radii (Schwarzschild radii). 0 uses the flight plan's value. The camera never goes closer than 3.4. |
| `flight-aberration` | enum | `on` | off,on |  | `NCZ_BLACKHOLE_FLIGHT_ABERRATION` | Camera | Show what a fast-moving observer sees: the sky crowds toward the direction of travel and shifts in color. Flight camera only. |
| `flight-dust` | enum | `on` | off,on |  | `NCZ_BLACKHOLE_FLIGHT_DUST` | Image | Sparse dust particles that streak past at speed. Invisible when the camera is still. Flight camera only. |
| `auto-exposure` | enum | `on` | off,on |  | `NCZ_BLACKHOLE_AUTO_EXPOSURE` | Image | Flight camera adjusts brightness like an eye: darkens over 1.5 s as it nears the black hole and recovers over 7 s. |
| `vignette` | float | `0.12` | 0..1 |  | `NCZ_BLACKHOLE_VIGNETTE` | Image | Darkens the corners of the frame. Flight camera only. 0 turns it off. |
| `film-grain` | float | `0.001` | 0..0.01 |  | `NCZ_BLACKHOLE_FILM_GRAIN` | Image | Subtle film grain. Flight camera only. 0 turns it off; black stays black. |
| `framing` | enum | `close` | close,legacy |  | `NCZ_BLACKHOLE_FRAMING` | Camera | close: keep the single black hole large in frame, seen from slightly above the disk. legacy: the original random camera path. |
| `taa` | enum | `auto` | auto,on,off |  | `NCZ_BLACKHOLE_TAA` | System | Smooth jagged edges by blending frames over time. auto: on for less powerful GPUs. |
| `star-density` | float | `1` | 0..3 | x | `NCZ_BLACKHOLE_STAR_DENSITY` | Sky | Number of background stars. |
| `mass` | string | `auto` | auto, off, 5..1e11 | — | `NCZ_BLACKHOLE_MASS` | Physics | auto: a random mass from 5 to 10 billion suns. A number pins the mass in suns (5 to 100 billion). off: the original scale and speed. |
| `lens-boost` | float | `1` | 1..2 | — | `NCZ_BLACKHOLE_LENS_BOOST` | Physics | Exaggerate how strongly the black hole bends the background sky. 1: no exaggeration. |
| `ejecta` | enum | `on` | off,on,rich | — | `NCZ_BLACKHOLE_EJECTA` | Jets | Bright knots along the jets and a wind blowing off the disk. rich: more of both. off: the plain jets. |
| `ejecta-rate` | float | `1` | 0..4 | — | `NCZ_BLACKHOLE_EJECTA_RATE` | Jets | How fast the knots and wind move outward. 0 turns them off. |
| `galaxy-object` | enum | `auto` | auto,m87,sgra,cygnus-a,3c-273,centaurus-a,ton-618,random,off | — | `NCZ_BLACKHOLE_GALAXY_OBJECT` | Sky | Choose a nucleus for the galaxy zoom. Auto follows the preset, random cycles through shapes and off hides the host. |
| `zoom-mode` | enum | `accelerated` | accelerated,scale-tour | — | `NCZ_BLACKHOLE_ZOOM_MODE` | Scene | Galaxy zoom only: accelerated, or a scale tour at true sizes where the data exists. |
| `galaxy-type` | enum | `auto` | auto,spiral,flocculent,barred,lenticular,elliptical,irregular,ring,edge-on,interacting,multi-arm,weak-bar,ringed-bar,starburst,e0,e1,e2,e3,e4,e5,e6,e7 | — | `NCZ_BLACKHOLE_GALAXY_TYPE` | Sky | Force a morphology, including ellipticals from round e0 to flat e7. Auto follows the catalog host or cycles through shapes. |
| `nebula` | string | `auto` | auto, off, 0..2 | x | `NCZ_BLACKHOLE_NEBULA` | Sky | Gas clouds in the sky. auto: a random amount. off or 0: none. A number from 0 to 2 sets the amount. |
| `sky-extras` | enum | `on` | off,on | — | `NCZ_BLACKHOLE_SKY_EXTRAS` | Sky | Distant galaxies, star clusters and dark dust lanes in the sky. |
| `background-detail` | enum | `auto` | auto,off,low,rich | — | `NCZ_BLACKHOLE_BACKGROUND_DETAIL` | Sky | Detail of the distant sky. auto: low on less powerful GPUs, rich otherwise. |
| `galaxies` | float | `1` | 0..3 | x | `NCZ_BLACKHOLE_GALAXIES` | Sky | Number of distant galaxies and star clusters. 0 turns them off. |
| `nebulae` | float | `1` | 0..3 | x | `NCZ_BLACKHOLE_NEBULAE` | Sky | Number of distant nebulae and star-forming regions. |
| `nebula-kinds` | string | `` | ha,oiii,reflection,dark,cygnus | — | `NCZ_BLACKHOLE_NEBULA_KINDS` | Sky | Which kinds of nebula appear, separated by commas: ha (red), oiii (teal), reflection (blue), dark (dust), cygnus (magenta and cyan). Empty: automatic. |
| `debris` | enum | `auto` | auto,off,low,rich | — | `NCZ_BLACKHOLE_DEBRIS` | Style | Debris in the disk: broken planetoids, streams from torn-apart stars and falling gas. auto: off on less powerful GPUs, low otherwise. |
| `debris-infall-rate` | float | `1` | 0..3 | x | `NCZ_BLACKHOLE_DEBRIS_INFALL_RATE` | Style | How much debris brightens as it spirals in. 0: no change in brightness. |
| `nebula-palette` | enum | `auto` | auto,cool,warm,mixed | — | `NCZ_BLACKHOLE_NEBULA_PALETTE` | Sky | Color family of the gas clouds. auto: random. |
| `jet` | float | `1` | 0..2 | x | `NCZ_BLACKHOLE_JET` | Jets | Brightness of the jets. 0 turns them off. |
| `jet-axis` | enum | `spin` | spin,disk |  | `NCZ_BLACKHOLE_JET_AXIS` | Jets | spin: along the black hole's spin axis. disk: straight out of the disk. |
| `jet-opening` | float | `8` | 0..45 | deg | `NCZ_BLACKHOLE_JET_OPENING` | Jets | How wide the jets spread, in degrees. |
| `jet-asymmetry` | float | `0.5` | 0..1 |  | `NCZ_BLACKHOLE_JET_ASYMMETRY` | Jets | Make one jet brighter than the other. 0: equal. |
| `jet-beaming` | float | `0.5` | 0..1.5 |  | `NCZ_BLACKHOLE_JET_BEAMING` | Jets | Make the jet pointing toward you brighter and the other dimmer. Both jets are always drawn. 0: equal. |
| `jet-precession` | float | `1` | 0..4 |  | `NCZ_BLACKHOLE_JET_PRECESSION` | Jets | Slow wobble of the jets. 0: still; 1: a 5-degree wobble. |
| `jet-width` | float | `1` | 0.3..3 |  | `NCZ_BLACKHOLE_JET_WIDTH` | Jets | Width of both jets. |
| `jet-color` | enum | `auto` | auto,palette,blue,white,orange,cyan |  | `NCZ_BLACKHOLE_JET_COLOR` | Jets | auto and palette: match the disk palette. blue, white, orange, cyan: a fixed color. |
| `quasar-glare` | float | `1` | 0..2 |  | `NCZ_BLACKHOLE_QUASAR_GLARE` | Jets | In the quasar scene, how much the core and jets brighten as the camera nears them, up to white. Changes slowly, with no flashing. 0 turns it off. |
| `grb-burst` | enum | `low` | off,low,on |  | `NCZ_BLACKHOLE_GRB_BURST` | Style | How bright the flash in the Black Hole Birth, gamma-ray burst and Burst from Afar scenes gets. off: no flash, and supernova scenes brighten gently. low: about half. on: full. At most two pulses a cycle; short cycles and high speeds shorten them. |
| `hot-sector` | float | `0.22` | 0..1 |  | `NCZ_BLACKHOLE_HOT_SECTOR` | Style | Brightness of the bright patch that rotates with the disk (stylized palette). |
| `scene` | enum | `random` | single,binary,merger,tidal-disruption,galaxy-zoom,three-body,quasar,pulsar,magnetar,xray-binary,precessing-jets,colliding-winds,supernova-remnant,type-ia,wormhole,birth-collapse,birth-neutron,core-collapse,grb,grb-far,random |  | `NCZ_BLACKHOLE_SCENE` | Scene | random: a new scene every Scene rotation seconds, skipping scenes this computer cannot run smoothly. single: one black hole. binary: two orbiting black holes. merger: two black holes spiral in and merge. tidal-disruption: a star is torn apart. galaxy-zoom: a dive from a galaxy down to its black hole. three-body: three black holes in a figure eight. quasar: a bright galaxy core with twin jets. pulsar: a spinning neutron star, its beams and the nebula its wind lights. magnetar: a neutron star whose magnetic field snaps in a giant flare. xray-binary: a blue supergiant feeds a black hole. precessing-jets: two jets draw a corkscrew. colliding-winds: two massive stars wind up a spiral of dust. supernova-remnant: a flight through the glowing shell of an exploded star. type-ia: a white dwarf feeds on its companion and detonates. wormhole: a hypothetical passage to another sky; none has ever been observed. birth-collapse: a massive star collapses into a black hole, with jets and a supernova. birth-neutron: two neutron stars merge, as in GW170817, with jets and a kilonova; here the remnant collapses to a black hole, which is likely but not confirmed. core-collapse: a cut-open massive star collapses and explodes as a Type II, Ib or Ic supernova. grb: a gamma-ray burst, long or short, aimed at us or in a random direction. grb-far: a gamma-ray burst as observers see it, a flash in a distant galaxy and a fading glow. |
| `supernova-type` | enum | `auto` | auto,ii,ib,ic |  | `NCZ_BLACKHOLE_SUPERNOVA_TYPE` | Scene | For the core-collapse scene. ii: the star still has its hydrogen. ib: it lost it. ic: it lost its helium too; some broad-lined ic supernovae come with long gamma-ray bursts. auto: one of the three. |
| `grb-kind` | enum | `auto` | auto,long,short |  | `NCZ_BLACKHOLE_GRB_KIND` | Scene | long: the core of a stripped star is thought to fall into a black hole. short: two neutron stars merge and leave a kilonova. auto: either. |
| `grb-view` | enum | `random` | random,aimed-at-us |  | `NCZ_BLACKHOLE_GRB_VIEW` | Scene | random: the burst points anywhere, so its beam nearly always misses us; the angle and the brightness are shown. aimed-at-us: we look into the beam. The light rises and fades over seconds and never fills the screen. |
| `scene-quality` | enum | `auto` | auto,light,rich |  | `NCZ_BLACKHOLE_SCENE_QUALITY` | Scene | For the binary, merger and three-body scenes. light: faster, approximate light bending. rich: full light bending. auto: light on less powerful GPUs. |
| `mass-ratio` | float | `0` | 0..1 |  | `NCZ_BLACKHOLE_MASS_RATIO` | Scene | Mass of the smaller black hole divided by the larger (binary and merger). 0: random. |
| `separation` | float | `0` | 0..40 | Rs | `NCZ_BLACKHOLE_SEPARATION` | Scene | Distance between the black holes, in black hole radii (binary, merger, three-body). 0: scene default. |
| `scene-cycle` | float | `0` | 0..3600 | s | `NCZ_BLACKHOLE_SCENE_CYCLE` | Scene | Seconds before the merger, tidal-disruption and galaxy-zoom scenes repeat. 0: scene default. At least 30. |
| `scene-rotate` | float | `300` | 0..3600 | s | `NCZ_BLACKHOLE_SCENE_ROTATE` | Scene | With scene random: seconds before moving on to another scene. 0: keep the first scene. |
| `ripples` | float | `1` | 0..2 | x | `NCZ_BLACKHOLE_RIPPLES` | Scene | Subtle background distortion in binary and merger. 0 turns it off. |
| `lens` | float | `0` | 0..6 | deg | `NCZ_BLACKHOLE_LENS` | Camera | 1: wide, immersive view (90 degrees). 2.5 to 3.5: telephoto. 0: a random zoom on each start. |
| `frame-x` | float | `0` | -1..1 |  | `NCZ_BLACKHOLE_FRAME_X` | Camera | Move the black hole off center sideways (negative: right of center). Limited so it stays in frame. |
| `frame-y` | float | `0` | -1..1 |  | `NCZ_BLACKHOLE_FRAME_Y` | Camera | Move the black hole off center vertically (positive: lower). Limited so it stays in frame. |
| `flyby` | enum | `auto` | auto,orbit,slow-orbit,equatorial,polar,plunge,slingshot,drift,sweep,random,director,legacy,probe |  | `NCZ_BLACKHOLE_FLYBY` | Camera | How the classic camera moves. auto: picks per scene. director: slow cinematic chapters. orbit, slow-orbit: circle the black hole. equatorial: along the disk. polar: over the poles. plunge: dive in and out. slingshot: swing close past. drift: slow wander. sweep: tilt from edge-on to face-on and back. probe: a fast flyby. random: a new path each cycle. legacy: the original random path. |
| `speed` | float | `1` | 0.1..4 |  | `NCZ_BLACKHOLE_SPEED` | Camera | Speed of the whole animation: camera, disk rotation and color drift. |
| `distance-min` | float | `0` | 0..60 | Rs | `NCZ_BLACKHOLE_DISTANCE_MIN` | Camera | Closest camera distance, in black hole radii. 0: path default. Never closer than 3.2. |
| `distance-max` | float | `0` | 0..120 |  | `NCZ_BLACKHOLE_DISTANCE_MAX` | Camera | Farthest camera distance, in black hole radii. 0: path default. |
| `inclination` | float | `-1` | -1..90 | deg | `NCZ_BLACKHOLE_INCLINATION` | Camera | Angle of the camera above the disk, in degrees. -1: automatic. |
| `plan-jitter` | float | `0.3` | 0..1 | deg | `NCZ_BLACKHOLE_PLAN_JITTER` | Camera | How much each pass of a pinned flight plan varies. 0: the same pass every time. |
| `disk-inclination` | float | `-1` | -1..90 | deg | `NCZ_BLACKHOLE_DISK_INCLINATION` | Geometry | 0: the disk seen face-on as a ring. 90: edge-on as a line. In between, the far side of the disk arches over the shadow. -1: automatic. |
| `disk-position-angle` | float | `-1` | -1..360 | deg | `NCZ_BLACKHOLE_DISK_POSITION_ANGLE` | Geometry | Rotate the whole image on screen, measured from straight up. -1: automatic. |
| `disk-tilt` | float | `-1` | -1..90 | deg | `NCZ_BLACKHOLE_DISK_TILT` | Geometry | Tilt of the disk against the black hole's spin axis. 0: aligned. 90: at right angles. -1: seeded tilt. In multiple systems this sets the inner disk tilt to the orbit. 0 keeps minidisks coplanar. |
| `spin-axis-inclination` | float | `-1` | -1..180 | deg | `NCZ_BLACKHOLE_SPIN_AXIS_INCLINATION` | Geometry | 0: the spin axis (and the jets) points at you. 90: across the screen. 180: away. -1: random. |
| `spin-axis-position-angle` | float | `-1` | -1..360 | deg | `NCZ_BLACKHOLE_SPIN_AXIS_POSITION_ANGLE` | Geometry | Direction the spin axis points on screen, measured from straight up. -1: automatic. |
| `duration` | float | `0` | 0..3600 | s | `NCZ_BLACKHOLE_DURATION` | Camera | Seconds before the camera path starts over with a new variation. 0: the path's natural length. |
| `spin` | float | `0` | 0..0.998 |  | `NCZ_BLACKHOLE_SPIN` | Physics | How fast the black hole spins, from 0 (not spinning) to 0.998 (near the maximum). Spin changes the disk's inner edge and, with spinning-hole light enabled, the shadow's shape. Unset: random, or the real value for a known object. |
| `spin-direction` | enum | `auto` | auto,prograde,retrograde |  | `NCZ_BLACKHOLE_SPIN_DIRECTION` | Physics | prograde: the disk turns with the spin. retrograde: against it. auto: random. |
| `kerr` | enum | `auto` | off,auto,on |  | `NCZ_BLACKHOLE_KERR` | Physics | Bend light the way a spinning black hole does (Kerr), which makes the shadow lopsided. auto: on for capable GPUs. on: also on less powerful GPUs. |
| `rotation-speed` | float | `1` | 0..3 | x | `NCZ_BLACKHOLE_ROTATION_SPEED` | Physics | How fast the disk turns. |
| `precession` | float | `1` | 0..4 | x | `NCZ_BLACKHOLE_PRECESSION` | Physics | How fast the disk slowly wobbles (auto camera path only). |
| `temperature` | float | `1` | 0.3..1.6 | x | `NCZ_BLACKHOLE_TEMPERATURE` | Physics | How hot the disk is; hotter shifts colors toward white and blue. |
| `disk-outer` | float | `12` | 6..80 | Rs | `NCZ_BLACKHOLE_DISK_OUTER` | Physics | Outer edge of the disk, in black hole radii. |
| `jet-length` | float | `22.2` | 5..250 | Rs | `NCZ_BLACKHOLE_JET_LENGTH` | Jets | Length of the jets, in black hole radii. |
| `torus` | enum | `auto` | off,auto,light,rich |  | `NCZ_BLACKHOLE_TORUS` | Physics | A clumpy ring of dust around a supermassive black hole. auto: light on less powerful GPUs, rich otherwise. |
| `torus-opening` | float | `-1` | -1..90 | degrees | `NCZ_BLACKHOLE_TORUS_OPENING` | Physics | How far the dust ring reaches above and below the disk, in degrees. -1: random, 30 to 60. |
| `torus-density` | float | `1` | 0..2 |  | `NCZ_BLACKHOLE_TORUS_DENSITY` | Physics | How thick the dust is. 0 removes the ring. |
| `clouds` | enum | `normal` | off,light,normal,rich |  | `NCZ_BLACKHOLE_CLOUDS` | Physics | Red and teal gas clouds orbiting a supermassive black hole. |
| `infall` | enum | `normal` | off,light,normal,rich |  | `NCZ_BLACKHOLE_INFALL` | Physics | Stars, clouds and debris that orbit and fall in (single black hole). off: none. |
| `tidal` | enum | `off` | auto,off,strong | x | `NCZ_BLACKHOLE_TIDAL` | Physics | How objects stretch and tear as they fall in. auto: depends on mass. strong: more stretching and debris. off: none. |
| `debris-level` | enum | `auto` | auto,low,medium,high | x | `NCZ_BLACKHOLE_DEBRIS_LEVEL` | Physics | Most debris pieces at once: low 8, medium 24, high 48. auto: by GPU. Less powerful GPUs may use fewer. |
| `infall-rate` | float | `1` | 0..4 | x | `NCZ_BLACKHOLE_INFALL_RATE` | Physics | How often new objects arrive. 0: none. |
| `infall-classes` | string | `all` | all,stars,clouds,debris,comets,streams |  | `NCZ_BLACKHOLE_INFALL_CLASSES` | Physics | Which objects fall in, separated by commas: stars, clouds, debris, comets, streams. all: the usual mix. |
| `infall-time-scale` | float | `1` | 0..8 | x | `NCZ_BLACKHOLE_INFALL_TIME_SCALE` | Physics | Speed of the falling objects. 0 stops them. |
| `infall-max` | int | `0` | 0..64 |  | `NCZ_BLACKHOLE_INFALL_MAX` | Physics | Most falling objects at once. 0: automatic. |
| `scale-bodies` | enum | `auto` | auto,off |  | `NCZ_BLACKHOLE_SCALE_BODIES` | Physics | auto: objects look small next to heavy black holes and large next to light ones. off: fixed sizes. |
| `environment` | enum | `auto` | auto,stellar,intermediate,supermassive,off |  | `NCZ_BLACKHOLE_ENVIRONMENT` | Physics | auto: by black hole mass. stellar: a companion star feeding the disk. intermediate: a star cluster. supermassive: a galaxy core. off: no falling objects. |
| `companion` | float | `0` | 0..1 |  | `NCZ_BLACKHOLE_COMPANION` | Physics | Brightness of a blue giant companion star and the stream of gas it feeds into the disk. On by default for stellar surroundings. |
| `style` | enum | `classic` | classic,enhanced |  | `NCZ_BLACKHOLE_STYLE` | Style | classic: the original look. enhanced: realistic disk colors, cinematic camera, bright photon ring, spiral waves and hot spots. Settings you change still apply. |
| `jet-duty` | float | `1` | 0..1 | x | `NCZ_BLACKHOLE_JET_DUTY` | Jets | Share of the time the jets are on; they fade in and out over about 3 minutes. 1: always on. |
| `drift` | bool | `false` |  | px | `NCZ_BLACKHOLE_DRIFT` | System | Slowly drift the picture and add occasional dim passages so no bright spot stays on the same pixels. Recommended for OLED displays. |
| `photon-ring` | float | `0` | 0..2 |  | `NCZ_BLACKHOLE_PHOTON_RING` | Style | Brighten the thin ring of light that has circled the black hole. 0: no added gain. |
| `bright-stars` | float | `1` | 0..2 |  | `NCZ_BLACKHOLE_BRIGHT_STARS` | Sky | Brightness of a few bright stars that make the bending of light easy to follow. |
| `tonemap` | enum | `classic` | classic,luminance,aces,agx |  | `NCZ_BLACKHOLE_TONEMAP` | Image | How bright colors are fitted to the screen. classic: the original. luminance: keeps colors in bright areas. aces: film-like. agx: film-like, softer highlights. |
| `disk-structure` | float | `0` | 0..2 | x | `NCZ_BLACKHOLE_DISK_STRUCTURE` | Style | Strength of the orbiting hot spots and spiral waves. 0: none. |
| `lensing` | bool | `true` |  |  | `NCZ_BLACKHOLE_LENSING` | System | Turn off the bending of light by gravity. For testing only. |
| `caption` | enum | `auto` | auto,off,always |  | `NCZ_BLACKHOLE_CAPTION` | Overlay | Name of the object shown. auto: for the first 12 seconds. always: stays on. off: hidden. |
| `hud-style` | enum | `orbit` | off,classic,orbit,rail,chrono,minimal |  | `NCZ_BLACKHOLE_HUD_STYLE` | Overlay | orbit: arcs and a clock dial. rail: a distance ruler from the horizon outward. chrono: large clocks and a data grid. minimal: distance and clocks only. classic: four small corners. off: none. |
| `hud-readouts` | string | `` | object,mass,distance,clocks,rate,redshift,orbit,picture-speed,light-delay,shadow,sky,tide,thrust,isco,spin,guide,disk-clock,seed,render,scene,record |  | `NCZ_BLACKHOLE_HUD_READOUTS` | Overlay | Choose the readouts yourself (orbit, rail, chrono and minimal). Empty: the set that comes with the style. |
| `hud-hide` | string | `` | object,mass,distance,clocks,rate,redshift,orbit,picture-speed,light-delay,shadow,sky,tide,thrust,isco,spin,guide,disk-clock,seed,render,scene,record |  | `NCZ_BLACKHOLE_HUD_HIDE` | Overlay | Readouts to leave out of the style's set. |
| `hud-units` | enum | `auto` | auto,metric,imperial,rs |  | `NCZ_BLACKHOLE_HUD_UNITS` | Overlay | auto: miles for a US locale, else kilometres. rs: Schwarzschild radii only. |
| `hud-position` | enum | `auto` | auto,corners,left,right,top,bottom |  | `NCZ_BLACKHOLE_HUD_POSITION` | Overlay | Where the readouts sit. auto: as the style is designed. corners: the same without the range arc or rail. |
| `hud-size` | float | `1` | 0.75..2 |  | `NCZ_BLACKHOLE_HUD_SIZE` | Overlay | Readout size. |
| `hud-opacity` | float | `0.85` | 0.2..1 |  | `NCZ_BLACKHOLE_HUD_OPACITY` | Overlay | Readout opacity. |
| `hud-color` | enum | `palette` | palette,amber,ice,white |  | `NCZ_BLACKHOLE_HUD_COLOR` | Overlay | palette: an accent that follows the color theme. |
| `hud-tags` | enum | `full` | full,short |  | `NCZ_BLACKHOLE_HUD_TAGS` | Overlay | Each figure says whether it is true of the view, of a model, or illustrative. Short abbreviates the tags; they are always shown. |
| `hud-clock` | enum | `gravity` | gravity,gravity-speed |  | `NCZ_BLACKHOLE_HUD_CLOCK` | Overlay | gravity: the slowing of a clock hovering at this distance. gravity-speed: also the drawn picture speed. |
| `hud-what-if` | enum | `off` | off,1.5,1.1,1.01,tour |  | `NCZ_BLACKHOLE_HUD_WHAT_IF` | Overlay | Add the clock rate at a radius the camera is not at, marked WHAT IF. |
| `telemetry-font` | enum | `hud` | hud,classic |  | `NCZ_BLACKHOLE_TELEMETRY_FONT` | Overlay | Classic readout style only. hud: square display font. classic: the original small font. |
| `telemetry` | bool | `true` |  |  | `NCZ_BLACKHOLE_TELEMETRY` | Overlay | On-screen readouts about the object, the view and time. The style is set by Readout style. |
| `telemetry-contrast` | bool | `true` |  |  | `NCZ_BLACKHOLE_TELEMETRY_CONTRAST` | Overlay | Keep readouts readable over bright areas: a darker backing behind the text, or, in the classic style, switching between amber and dark ink. |
| `scale-reference` | bool | `true` |  |  | `NCZ_BLACKHOLE_SCALE_REFERENCE` | Overlay | Draw something familiar to scale against the black hole (a flat comparison, not lensed): a city, the Moon, the Earth, the Sun or a planet's orbit, whichever suits the mass. |
| `promo` | bool | `true` |  |  | `NCZ_BLACKHOLE_PROMO` | Overlay | Show www.ncz-os.com at the bottom of the screen. |
| `facts` | bool | `true` |  |  | `NCZ_BLACKHOLE_FACTS` | Overlay | A short fact about black holes under the link, changing about every 12 seconds. |
| `data-screen` | bool | `true` |  |  | `NCZ_BLACKHOLE_DATA_SCREEN` | Overlay | Show the data page about the black hole: on your other displays while the main display shows the scene, or over the picture when there is one display. Off: no data page. Applies when running full screen as a screensaver. |
| `render` | enum | `auto` | auto,alternate,raymarch,voxel,voxel-lensed |  | `NCZ_BLACKHOLE_RENDER` | Render | Auto: on a fast system the ray marcher and the voxel engine take turns, changing with the scene. Other systems use the ray marcher, moving to the lighter voxel engine when it cannot hold its frame rate or the machine runs hot, and back when it has cooled. On weak integrated, software and virtual graphics: always voxel. With kerr on: as Raymarch. Alternate: take turns on any system. Raymarch: always trace bent light rays; heat can still move it to voxel while thermal control is on. Voxel: always draw fine lensed cells, at lower cost. Voxel-lensed traces light through the tidal-disruption voxel grid for experimental captures. |
| `thermal-control` | bool | `true` | true,false |  | `NCZ_BLACKHOLE_THERMAL_CONTROL` | Render | Reduce resolution and effects as the system warms. Limit frame rate when hot. |
| `thermal-voxel` | bool | `true` | true,false |  | `NCZ_BLACKHOLE_THERMAL_VOXEL` | Render | Move to the voxel engine after sustained heat or on a known hot model, and back once the machine has cooled. |
| `voxel-quality` | enum | `auto` | auto,low,medium,high |  | `NCZ_BLACKHOLE_VOXEL_QUALITY` | Render | How many cells the voxel engine draws. Auto: follows the speed of the system. Low, medium and high use about a quarter, half and all of the cells; heat can still lower them while thermal control is on. |
| `voxel-fps` | enum | `auto` | auto,30,60 |  | `NCZ_BLACKHOLE_VOXEL_FPS` | Render | Frames per second the voxel engine aims for. Auto: 60, or a steady 30 where 60 would cost too much detail. |
| `voxel-resolution` | enum | `auto` | auto,50,75,100 |  | `NCZ_BLACKHOLE_VOXEL_RESOLUTION` | Render | Picture size of the voxel engine per side, in percent of the screen. Auto: lowered only when fewer cells are not enough. Text stays sharp. |
| `capture` | string | `` |  |  | `NCZ_BLACKHOLE_CAPTURE` | Capture | Render frames to 16-bit PNG files and exit, instead of running as a screen saver. A file name, or one %d (or %0Nd) for the frame number; %% writes a percent sign. Empty: normal screen saver. |
| `capture-at` | float | `0` | 0..36000 | s | `NCZ_BLACKHOLE_CAPTURE_AT` | Capture | Scene time of the first captured frame. |
| `capture-frames` | int | `1` | 1..100000 |  | `NCZ_BLACKHOLE_CAPTURE_FRAMES` | Capture | Number of frames to capture. |
| `capture-fps` | float | `30` | 0.001..240 |  | `NCZ_BLACKHOLE_CAPTURE_FPS` | Capture | Frames per second of scene time between captured frames. |
| `capture-size` | string | `3840x2160` |  |  | `NCZ_BLACKHOLE_CAPTURE_SIZE` | Capture | Size of each frame, WIDTHxHEIGHT, from 16 to 32768 per side and within the GPU's limit. |
| `capture-supersample` | int | `3` | 1..8 |  | `NCZ_BLACKHOLE_CAPTURE_SUPERSAMPLE` | Capture | Average N x N slightly shifted passes per frame for smoother edges. |
| `capture-steps` | int | `700` | 80..4000 |  | `NCZ_BLACKHOLE_CAPTURE_STEPS` | Capture | Detail of each captured frame (the screen saver itself uses 80 to 260). |
| `adaptive` | bool | `true` |  |  | `NCZ_BLACKHOLE_ADAPTIVE` | System | Lower detail when frames fall behind the display, and raise it again when there is room (with Quality auto). |
| `quality` | enum | `auto` | auto,low,medium,high,ultra |  | `NCZ_BLACKHOLE_QUALITY` | System | Rendering detail. auto: chosen for your GPU and adjusted while running. |
| `corona` | float | `0` | 0..2 |  | `NCZ_BLACKHOLE_CORONA` | Style | Strength of the hot, faint halo around the inner disk. 0 turns it off. |
| `corona-extent` | float | `0.6` | 0..4 |  | `NCZ_BLACKHOLE_CORONA_EXTENT` | Style | How far the corona reaches, in units of the disk's inner edge. |
| `corona-temperature` | float | `1.6` | 1..3 |  | `NCZ_BLACKHOLE_CORONA_TEMPERATURE` | Style | Higher values make the corona bluer and whiter. |
| `images` | float | `0` | 0..3 |  | `NCZ_BLACKHOLE_IMAGES` | Physics | Brighten the faint extra images of the disk made by light circling the black hole (a gain in the Schwarzschild model). 0: no added gain. No effect in multi-hole scenes at light scene quality. |
| `sweep-range` | float | `60` | 0..90 |  | `NCZ_BLACKHOLE_SWEEP_RANGE` | Camera | With Camera path sweep: how far the camera tilts each way, in degrees. |
| `sweep-phase` | float | `0` | 0..360 |  | `NCZ_BLACKHOLE_SWEEP_PHASE` | Camera | With Camera path sweep: where in the tilt cycle to start, in degrees. |
| `seed` | int | `0` | 0..4.29497e+09 |  | `NCZ_BLACKHOLE_SEED` | System | Fix the random choices so a run can be repeated. 0: different every time. |
| `screen-role` | enum | `scene` | scene,data |  | `NCZ_BLACKHOLE_SCREEN_ROLE` | System | scene: render the black hole. data: show a live data panel for the object on the main screen. Set by the launcher on extra screens; command line or environment only. |
| `session` | string | `` |  |  | `NCZ_BLACKHOLE_SESSION` | System | Links a scene screen with its data panel screens. Set by the launcher. 1 to 48 characters of A-Z a-z 0-9 _ . - ; empty: none. |
| `fact-layout` | enum | `single` | single,dual |  | `NCZ_BLACKHOLE_FACT_LAYOUT` | System | single: this screen shows the rotating facts. dual: a second screen shows the full data panel and this one shows only the object name. Set by the launcher. |
| `data-overlay` | bool | `false` |  |  | `NCZ_BLACKHOLE_DATA_OVERLAY` | System | Draw the data page over the scene: one display only. Set by the launcher. |
| `data-fps` | int | `15` | 1..60 |  | `NCZ_BLACKHOLE_DATA_FPS` | System | Redraws per second of the data panel screen. |
| `layout` | enum | `single` | single,twin,single+data,single+blank |  | `NCZ_BLACKHOLE_LAYOUT` | System | What each screen does with more than one screen attached: single (the black hole on one screen, nothing else touched), twin (both screens show the black hole), single+data (the science facts on the other screen) or single+blank (a plain black screen). A computer with one screen is locked to single. |
| `primary-display` | int | `0` | 0..63 |  | `NCZ_BLACKHOLE_PRIMARY_DISPLAY` | System | Index of the screen that shows the black hole when the layout puts something on another screen. 0 is the screen the desktop calls primary. A screen that is unplugged falls back to the primary. |
| `twin-independent` | bool | `false` |  |  | `NCZ_BLACKHOLE_TWIN_INDEPENDENT` | System | Twin layout only: clear shows the same scene on both screens, set runs an independent scene on each. |
| `hdr` | enum | `off` | off,on |  | `NCZ_BLACKHOLE_HDR` | Image | Render in high precision so very bright areas keep their detail before tone mapping. Falls back to off on GPUs that cannot. |
| `bloom-mode` | enum | `legacy` | legacy,karis |  | `NCZ_BLACKHOLE_BLOOM_MODE` | Image | legacy: the palette's own glow. karis: a soft, wide glow from all bright areas, without sparkle; Bloom sets its strength. |
| `auto-exposure-mode` | enum | `flight` | flight,histogram |  | `NCZ_BLACKHOLE_AUTO_EXPOSURE_MODE` | Image | flight: brightness follows the camera's distance. histogram: brightness follows the picture itself. |
| `grade` | float | `0` | 0..1 |  | `NCZ_BLACKHOLE_GRADE` | Image | A slight vignette and film grain on the final picture. 0: none. |

### Disk swirl (galactic swirl preset)

`disk-swirl` (float, `0`..`1`, default `0`, env `NCZ_BLACKHOLE_DISK_SWIRL`,
preset `swirl`) applies a logarithmic-spiral phase wind
`phi' = phi + k*ln(r) - omega(r)*t` to the disk's orbital noise lookup:
the noise is azimuthally stretched (filaments wind like galactic arms),
radial dust-lane gaps are opened, and the brightness modulation floor is
lowered. At `0` the shader path is bit-identical to the original flat disk;
at `1` (the `swirl` preset) the full swirl is active. The Keplerian term is
bounded by the existing 80 s shear window, so large scene times do not lose
fp32 precision. The swirl-contrast metric (`tools/bh-swirl-metric.py`) gates
the azimuthal variance of disk luminance at fixed annulus radius: the
baseline (`disk-swirl=0`) must stay below `0.08` CV and the swirl case must
exceed `1.4` times that baseline at normalized radius `0.5`.

The shared ring in binary and merger scenes fades at its inner and outer
edges. Low-density spiral lanes can reduce its local contribution to a
quarter of the unmodulated value. Setting `disk-emission=0` turns off
both the shared ring and the minidisks.

## Autotour

On a large screen the autotour flies the named flight tours of
`src/bh_autotour_flights.h`, several per scene, dealt at random. A watch and
`reduce-motion` use the authored views below. The single black hole has its
flight plans instead (`flightplan`).

The views of every scene are one plain data table, `src/bh_autotour_views.h`;
`src/bh_autotour.h` steps through it and `src/bh_autotour_subject.h` turns a
view into a camera for both engines. A view states how large the subject is on
the short side of the screen (at least 35%, 50% on a watch), so the camera is
never far away. Exceptions, which keep the scene's own camera: the galaxy dive,
the supernova-remnant fly-through, and the core-collapse cutaway until the shock
is out. The wormhole takes the views as glances along its passage.

A host shell controls a running tour through `src/bh_autotour_host.h`. A drag
stops the tour; it resumes after 45 s without input.

## Cinematic post

The post chain is opt-in and dormant at the defaults: no program is compiled,
no render target allocated and nothing is read back unless one of `hdr`,
`bloom-mode=karis`, `auto-exposure-mode=histogram`, `tonemap=agx` or
`grade>0` is set. With all five at their defaults the scene pass, the sampler
state and every rendered frame are the ones the pre-post engine produced
(the golden suite is pixel-identical).

When active, `src/bh_cinematic_post.h` supplies the programs and the engine
runs: scene into an RGBA16F target as linear radiance (the shader's existing
`dither < 0` branch, which capture-quality mode uses too) -> six downsample
levels with a luma-weighted Karis average on the first -> six additive tent
upsamples -> one composite pass (exposure, bloom, tone map by mode, gamma,
contrast toe, varnish grade, dither, fade). Capability: the internal format is
half float, or fp32 where 16F is not color-renderable; a driver without
`EXT_color_buffer_float`/`EXT_color_buffer_half_float`, or an incomplete
framebuffer, leaves the whole launch on the legacy path and logs once.
Temporal anti-aliasing runs on the float target when the post chain is active
and still resolves before the composite. Capture-quality mode runs the same
bloom and composite programs on the accumulated radiance, so a capture shows
the options as they render live; the exposure histogram in capture is built
from the accumulator on the CPU (no readback, no one-frame delay).

`bloom-mode=karis` takes its strength from the existing `bloom` option; the
chain sums six octaves, so the engine scales that gain to a fraction of the
scene radiance (a soft halo rather than a white-out). `auto-exposure-mode=
histogram` reads a 64x36 log-luminance encode through a double-buffered pixel
pack buffer one frame late, builds a 256-bin histogram, holds the median at
the 0.18 key and keeps the brightest 0.5 percent under the tone map's range,
smoothed with a 0.45 s time constant. `grade` is the only option that adds
grain, and it is hashed from pixel position and frame index, so a capture is
reproducible frame for frame.

### Disk swirl (galactic swirl preset)

`disk-swirl` (float, `0`..`1`, default `0`, env `NCZ_BLACKHOLE_DISK_SWIRL`,
preset `swirl`) applies a logarithmic-spiral phase wind
`phi' = phi + k*ln(r) - omega(r)*t` to the disk's orbital noise lookup:
the noise is azimuthally stretched (filaments wind like galactic arms),
radial dust-lane gaps are opened, and the brightness modulation floor is
lowered. At `0` the shader path is bit-identical to the original flat disk;
at `1` (the `swirl` preset) the full swirl is active. The Keplerian term is
bounded by the existing 80 s shear window, so large scene times do not lose
fp32 precision. The swirl-contrast metric (`tools/bh-swirl-metric.py`) gates
the azimuthal variance of disk luminance at fixed annulus radius: the
baseline (`disk-swirl=0`) must stay below `0.08` CV and the swirl case must
exceed `1.4` times that baseline at normalized radius `0.5`.

## Shader uniforms

Set per frame in `bh_frame_uniforms` (`src/gles3_blackhole.c`; locations bound
once in `init_blackhole` with the `L` / `LS` binding macros). Uniforms are
**computed**, not user-settable: each row names the option(s) that drive it.
 Scene/path uniforms additionally depend on per-launch draws and the frame clock.

### Look (driven by the Look group options)

| uniform | driven by |
| --- | --- |
| `u_pal_a`, `u_pal_b`, `u_pal_mix` | `palette`, `palette-transition`, `cycle-palettes`, `cycle-interval` |
| `u_palette`, `u_palette_phase`, `u_palette_rate`, `u_palette_contrast` | `palette` state |
| `u_exposure` | `exposure` × audio factor (`bh_audio_factors`) × flyby dimming |
| `u_beaming` | `beaming` |
| `u_doppler`, `u_doppler_shift` | `doppler`, `doppler-shift` |
| `u_bloom` | `bloom` |
| `u_fringe` | `fringe` |
| `u_disk_emission`, `u_turbulence` | `disk-emission`, `turbulence` |
| `u_tonemap` | `tonemap` |
| `u_structure` | `disk-structure` |
| `u_disk_swirl` | `disk-swirl` |
| `u_photon_ring` | `photon-ring` |
| `u_bright_stars` | `bright-stars` |
| `u_star_density` | `star-density` |
| `u_nebula`, `u_nebula_axis`, `u_nebula_amt`, `u_nebula_scheme` | Retained legacy upload slots; cloud amount now resolves into the bake. |
| `u_sky_tex`, `u_sky_ready` | Baked `nebula`, `nebula-palette`, `sky-extras`; RGB radiance and alpha transmission. |
| `u_lens_boost` | `lens-boost`, with the `mass=auto` artistic default. |
| `u_ejecta`, `u_ejecta_rate`, `u_ejecta_burst` | `ejecta`, `ejecta-rate`; shared bent-path outflow and disk wisps. |
| `u_galaxy_tex`, `u_galaxy_kind` | `galaxy-object`, `galaxy-type`; mipmapped galaxy albedo/dust. |
| `u_hot_sector` | `hot-sector` |
| `u_enh` | `style` (enhanced flag) |
| `u_camo` | capture camo color (capture path) |
| `u_drift` | `drift` + frame offset |
| `u_fade` | inter-flyby fade |
| `u_lensing` | `lensing` |

### Physics (driven by the Physics group options)

| uniform | driven by |
| --- | --- |
| `u_spin`, `u_isco` | `spin` (`u_isco` = the signed Kerr ISCO clipped at 1.001 rs) |
| `u_flow`, `u_flow_extent` | `flow`, `flow-extent` |
| `u_disk_out` | `disk-outer` |
| `u_torus`, `u_torus_r` | Legacy quasar preset plate when the environment is disabled. |
| `u_jet`, `u_jet_axis`, `u_jet_opening`, `u_jet_asymmetry` | `jet`, `jet-axis`, `jet-opening`, `jet-asymmetry` |
| `u_jet_len` | `jet-length` |
| `u_jet_duty` | `jet-duty` × slow envelope |
| `u_comp` | `companion` |

### Camera and path (computed per frame)

| uniform | driven by |
| --- | --- |
| `u_flyby`, `u_fly_t`, `u_fly_var` | `flyby` state |
| `u_dmin`, `u_dmax` | `distance-min`, `distance-max` |
| `u_incl` | `inclination` |
| `u_path_d_base`, `u_path_d_swing`, `u_path_d_harm_amp`, `u_path_d_harm_freq` | distance plan |
| `u_path_o_rate`, `u_path_o_harm_amp`, `u_path_o_harm_freq`, `u_path_o_count`, `u_path_sign` | orbit plan |
| `u_path_e_swing`, `u_path_e_freq`, `u_path_phase_jitter` | equatorial plan, `plan-jitter` |
| `u_disk_axis`, `u_disk_precess` | `disk-tilt`, `precession` |
| `u_camera_family` | camera family |
| `u_orbit_q`, `u_orbit_e`, `u_orbit_omega` | `flyby=probe` Kepler elements |
| `u_view_geom`, `u_spin_axis` | `bh_view_geom` (`spin-axis-inclination`, `spin-axis-position-angle`, `disk-inclination`, `disk-position-angle`) |
| `u_time`, `u_resolution`, `u_jitter`, `u_dither`, `u_seed` | frame clock, size, jitter, launch seed |
| `u_approach`, `u_periapsis`, `u_camera_mode` | approach / probe state |

### Scene (computed per frame from scene state)

Each entry of `u_disk_model[3]` carries the local ISCO, spin, compressed
clock and temperature scale. `u_disk_exposure` carries the physical orbital
rate factors and `accretion-rate`. The latter defaults to one reference
supply for the system. Zero switches off the thin disk. `u_fold` carries
the fold strength, pericenter, signed phase and seed. For each minidisk,
`u_tide[9]` supplies the inner and outer normals, spin alignment radius,
tidal strength and two planar harmonics. Both detail levels trace the
bent ray through the tilted rings. After coalescence the remnant uses
the single-hole trajectory atlas in its own Schwarzschild radii.

`u_holes`, `u_scn`, `u_gw`, `u_gw2`, `u_fx`, `u_tde`, `u_tde2`, `u_tde3`, `u_tidal`,
`u_gal`, `u_gal2`, `u_zoom` — driven by `scene`, `scene-quality`,
`mass-ratio`, `separation`, `scene-cycle`, `ripples` via the scene fields
(`bh_tick`, `bh_frame_uniforms`).

### System (budgets and tables)

| uniform | driven by |
| --- | --- |
| `u_max_steps` | `quality` tier / `adaptive` level (`bh_pace`; low=80 … ultra=260; `capture-steps` in capture mode) |
| `u_radius`, `u_temperature`, `u_density`, `u_rotation`, `u_inclination`, `u_orbit_rate` | per-launch draws (`s->v[]`) |

(The `lens` option is applied on the CPU side; it has no uniform.)

## Render pipeline in order

All in `src/gles3_blackhole.c` unless noted.

1. **Parse and resolve** — `ncz_hack_preinit`: CLI/env/config/preset precedence,
   `randomize` roll (`BH_ROLL_FIELDS`, seed printed); `bh_resolve` turns
   choices into ids (`pal_id`, `fly_id`, `flow_id`).
2. **Init** — `init_blackhole`: `load` reads `vendor/blackhole/blackhole.frag`
   (installed path `/usr/share/ncz-screensavers/shaders/blackhole.frag`),
   `comp` compiles it, `L`/`LS` bind the ~98 uniform locations.
3. **Pace** — `bh_pace` (from `draw_blackhole`): frame-time measurement,
   adaptive level split (`bh_level_split`), tier step count.
4. **Geometry** — `bh_redraw_geometry`: rebuild the view geometry for the frame.
5. **Tick** — `bh_tick`: palette cycling/fade and per-frame state; one geometry
   draw per frame happens pre-pass here.
6. **Draw pass** — `bh_draw_pass`: sets `u_time`, `u_resolution`, `u_jitter`,
   `u_dither` and ray-marches the frame within the step budget.
7. **Capture or present** — `bh_capture` / `bh_capture_still` write
   `capture-*` frames (`capture-at`, `capture-frames`, `capture-fps`,
   `capture-size`, `capture-supersample`, `capture-steps`); otherwise the frame
   is presented. First draw prints the `[diag] blackhole first draw` line.
8. **Audio** — `ncz_hack_audio_optin` (always in); `bh_audio_factors` scales
   `exposure` and `jet` from the audio bus.

Telemetry font geometry, scale tradeoffs and the ASCII unit contract are documented
in [Telemetry font metrics](BLACKHOLE-OPTIONS.md#telemetry-font-metrics).

### Baked sky (PASS 6)

The background uses a 256-square cubemap (393,216 texels, linear RGBA8,
about 2 MiB including mipmaps). RGB holds linear radiance multiplied by four;
alpha holds linear transmission. Filtering and mip generation happen in linear
space. One cube lookup supplies both clouds and star extinction per escaped
ray; stars remain procedural at the escaped direction. The critical-pixel
anti-aliasing path retains its four samples. The bake uses four value-noise
evaluations per texel (one warp plus three octaves) and twelve bounded object
profiles. No per-frame cloud noise remains. The galactic-band normal matches
the star shader. `nebula=off sky-extras=off` disables the entire new sky.

Emission/reflection color families, dust, small galaxies, clusters and an
optional remnant shell are artistic. The bake does not animate or track the
disk palette. `NCZ_BH_SKY_HASH=1` prints a base-level FNV-1a hash and synchronized
bake time including shader compilation/readback for verification; normal runs
do not read back. Cross-vendor bitwise hashes are not promised. Mali timing
remains a hardware acceptance gate.

### Mass and artistic lens gain

Mass is in solar masses. With x=log(M/5)/log(2e9), the default closest
observer distance is 42*(5.4/42)^x Schwarzschild radii and the far distance
is twice that. Explicit distance options override the law. This is a cinematic
selection of observer distance: GR itself is scale invariant at fixed r/rs.
The lower bound is 5.4 rs, outside the flight floor of 3.4 rs. Animation speed
is multiplied by 1.4*(0.3/1.4)^x; it is not physical elapsed time.
Physical tg=4.925490947 microseconds*M, rs=2.953250076 km*M.
The displayed edge is the ISCO in rs, clipped to 1.001 rs on the Schwarzschild path. Light crossing time across rs is 2*tg.
M87 presets pin 6.5e9 Msun and Sagittarius A* pins 4e6 Msun unless mass is
explicitly supplied. The overlay uses the static observer formula on the
Schwarzschild path and the baked width and height on the Kerr path.
See [Kerr views](BLACKHOLE-OPTIONS.md#kerr-views) for mode and camera limits.

`lens-boost=1` returns the escaped geodesic direction unchanged. Larger values
rotate the background direction further in its deflection plane, without
altering any disk intersection or transport. The artistic gain defaults to
1.25 for mass=auto; explicit mass values use the schema default 1.0.
`mass=off lens-boost=1 nebula=off sky-extras=off` retains legacy camera scaling
and disables the new sky.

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
the galaxy and nuclear light and a smaller texture stores resolved stars. The black hole now uses the shared single-hole
trajectory atlas; the galaxy ray retains the actual observer as its origin and smoothly
blends its direction toward the escaped geodesic direction near the nucleus. The initial
distance is 26,000 rs and the closing distance follows the mass law. Galaxy
length scales and timing remain artistic, enormously compressed from reality.
The galaxy-zoom camera starts its logarithmic dive shortly after the cycle
begins and lingers at the hole after the dive.

For local performance diagnosis, `NCZ_BH_FRAME_TIMING=1` prints synchronized
draw wall time, including uniform uploads and driver work but excluding
capture readback and PNG encoding. It calls glFinish only when requested;
normal presentation has no added synchronization. Software measurements do
not certify the Mali frame-time or startup budget.

Distant galaxy rays outside all emitting volumes use a finite-observer
weak-field sky direction when the impact parameter exceeds 256 rs and the
camera distance exceeds 600 rs. The leading omitted deflection term is below
4.5e-5 radians; disk/jet intersections and strong lensing always use the atlas.
This galaxy-only level of detail is approximate; the single-hole identity
path at lens gain 1 is unchanged.

M87 uses a sightline roughly 17 degrees from the axis and a short knotty
jet. Cygnus A has two extended lobes and terminal hot spots. 3C 273 has
an outward-brightening jet, Centaurus A has diffuse inner lobes, and the
TON 618 illustration keeps the emission compact. The zoom hands off to
the ray-integrated jet near the black hole. The default dust shell is
thinner for the dive. An explicit `torus-density` still wins. Sgr A* has a
dim flaring flow and eight illustrative orbiting S-stars.
