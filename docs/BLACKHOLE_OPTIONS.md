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

- **Runtime** (this doc): all 163 options below. Set via command line,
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
| `preset` | string | `` |  |  | `NCZ_BLACKHOLE_PRESET` | Look | Named bundle of options (see --list-presets): applied above the saved config file and below environment and command line. |
| `catalog-object` | enum | `auto` | auto,off |  | `NCZ_BLACKHOLE_CATALOG_OBJECT` | Look | Catalog object a scene depicts when no preset is chosen. Auto picks a real object of the scene's type by the launch seed and uses its measured mass, spin, viewing angle and mass ratio for options left automatic; the telemetry names it. Off keeps the earlier random draws. |
| `randomize` | enum | `off` | off,look,everything |  | `NCZ_BLACKHOLE_RANDOMIZE` | Look | Re-roll the look on each start. |
| `palette` | enum | `stylized` | stylized,kipthorne,thermal,singularity,slingshot,whitehole,eht,psychedelic,synthwave,cygnus,ember,frost,lilac,halloween,winter,valentine,stpatrick,independence,pride,lunarnew,diwali,thanksgiving,easter,hanukkah,christmas |  | `NCZ_BLACKHOLE_PALETTE` | Look | stylized: original art-directed palette. kipthorne: symmetric amber blackbody (Interstellar). thermal: shifted Planck colour mapped to the display at one chosen exposure (faithful is an alias). singularity: strict monochrome white on black (Singularity desktop). slingshot: rust disk with a gold-white beamed arc. whitehole: icy teal and steel blue. eht: Event Horizon Telescope false colour by design (orange crescent). psychedelic: flowing rainbow bands that cycle through the spectrum. synthwave: indigo, magenta and hot pink with a cyan-white core. cygnus: the NCZ-OS 26.10 magenta and cyan on violet-black. ember: Warm blackbody hybrid with reduced Doppler and redshift, a black shadow, and visible foreground disk emission. frost: Cool blackbody hybrid with reduced Doppler and redshift, a black shadow, and visible foreground disk emission. Lilac is a cool violet hybrid. Holiday palettes are available by name. |
| `seasonal` | enum | `off` | auto,off,stylized,kipthorne,thermal,singularity,slingshot,whitehole,eht,psychedelic,synthwave,cygnus,ember,frost,lilac,halloween,winter,valentine,stpatrick,independence,pride,lunarnew,diwali,thanksgiving,easter,hanukkah,christmas |  | `NCZ_BLACKHOLE_SEASONAL` | Look | Auto uses the launch-day holiday palette in half of seeded cycles when palette is unset and a window is active; with no active window it stays in the configured sequence. Off disables automatic selection. A palette name pins it. |
| `eht-look` | bool | `false` |  |  | `NCZ_BLACKHOLE_EHT_LOOK` | Look | Blurs the image like the Event Horizon Telescope saw it (20 µas beam). Off keeps the sharp ray-traced image. Applies to single holes with a known mass and distance (Sgr A*, M87*). |
| `eht-beam` | float | `0` | 0..60 | µas | `NCZ_BLACKHOLE_EHT_BEAM` | Look | Telescope resolution effect. Gaussian full width at half maximum in microarcseconds, using the scene mass and source distance. Zero disables it. An explicit value overrides the EHT look toggle. |
| `eht-distance` | float | `0` | 0..1000 | Mpc | `NCZ_BLACKHOLE_EHT_DISTANCE` | Look | Physical source distance for the telescope beam. Zero requires a preset with a source distance. |
| `palette-transition` | float | `8` | 0..120 | s | `NCZ_BLACKHOLE_PALETTE_TRANSITION` | Look | Seconds to cross-fade when the palette changes (palette cycling). |
| `cycle-palettes` | string | `` | stylized,kipthorne,thermal,singularity,slingshot,whitehole,eht,psychedelic,synthwave,cygnus,ember,frost,lilac,halloween,winter,valentine,stpatrick,independence,pride,lunarnew,diwali,thanksgiving,easter,hanukkah,christmas |  | `NCZ_BLACKHOLE_CYCLE_PALETTES` | Look | Comma separated palettes to cycle through after the first one. Empty disables cycling. |
| `cycle-interval` | float | `90` | 5..3600 | s | `NCZ_BLACKHOLE_CYCLE_INTERVAL` | Look | Seconds each palette stays before cross-fading to the next one in the cycle list. |
| `exposure` | float | `1` | 0.2..4 | x | `NCZ_BLACKHOLE_EXPOSURE` | Look | Overall brightness multiplier applied before tone mapping. |
| `disk-brightness` | float | `1` | 0.2..3 |  | `NCZ_BLACKHOLE_DISK_BRIGHTNESS` | Look | Surface brightness of the accretion disk relative to the per-launch value. |
| `disk-emission` | float | `1` | 0..1 | x | `NCZ_BLACKHOLE_DISK_EMISSION` | Look | Multiplier for accretion-flow emission and disk-plane attenuation. |
| `turbulence` | float | `0` | 0..1 |  | `NCZ_BLACKHOLE_TURBULENCE` | Look | Procedural, time-varying structure in accretion-flow emission; 0 disables its shader work. |
| `baked-noise` | enum | `on` | on,off |  | `NCZ_BLACKHOLE_BAKED_NOISE` | Look | on: the disk's noise field is sampled from a tileable texture baked once at startup instead of being computed per pixel; the look is the same. off: keep the per-pixel procedural noise. If the texture cannot be baked the per-pixel path is used either way. |
| `flow` | enum | `disk` | disk,torus,riaf,spherical |  | `NCZ_BLACKHOLE_FLOW` | Physics | disk: original plane emission. |
| `folded-disk` | enum | `on` | off,on |  | `NCZ_BLACKHOLE_FOLDED_DISK` | Look | on: the thin disks of the single, binary, merger, three-body, quasar and galaxy-zoom scenes wear the folded, flared look of a late tidal-disruption disk (drifting filaments, gas colours that whiten toward the hole; on weak GPUs the binary, merger and three-body scenes skip the filaments, keep the colours and torn rim, and shade overlapping minidisks only once). off: the plain thin disk. Ignored by torus, riaf and spherical flows. Deprecated spelling: `disk-style` (`tde` = `on`, `classic` = `off`). |
| `flow-extent` | float | `0.5` | 0..1 |  | `NCZ_BLACKHOLE_FLOW_EXTENT` | Physics | Scale height / radial thickness control for torus, riaf and spherical flows; ignored by disk. |
| `bloom` | float | `1` | 0..3 |  | `NCZ_BLACKHOLE_BLOOM` | Look | Strength of the halo around the shadow, as a multiple of the palette's own halo (stylized, kipthorne and thermal have none). |
| `fringe` | float | `0.15` | 0..1 |  | `NCZ_BLACKHOLE_FRINGE` | Look | Cyan and magenta color fringing at the bright disk edges (whitehole palette). |
| `beaming` | float | `1` | 0..2 | x | `NCZ_BLACKHOLE_BEAMING` | Look | Artistic colour response in selected palettes. The local thermal frequency shift uses the orbital velocity. |
| `doppler` | enum | `on` | on,off,cinematic |  | `NCZ_BLACKHOLE_DOPPLER` | Look | on uses the orbital Doppler shift for colour. off suppresses its colour contribution. cinematic uses quarter strength. The bolometric transport of artistic palettes still uses the local velocity. |
| `adapt` | bool | `false` |  | | `NCZ_BLACKHOLE_ADAPT` | Camera | Meter 16 points on the live frame twice per second. Gain approaches middle grey over two seconds. |
| `shutter` | float | `0` | 0..360 | | `NCZ_BLACKHOLE_SHUTTER` | Camera | Screen-space motion blur in degrees of a frame, when temporal AA is active. 0 disables blur. |
| `disk-streaks` | float | `0` | 0..1 | | `NCZ_BLACKHOLE_DISK_STREAKS` | Look | Artistic orbital texture stretch. 0 keeps the original texture. 1 gives a 6:1 radial-to-azimuthal frequency multiplier. |
| `disk-shear` | float | `0` | 0..1 | | `NCZ_BLACKHOLE_DISK_SHEAR` | Look | Advect turbulence with the local orbital angular speed. 0 keeps the original texture. |
| `disk-swirl` | float | `0` | 0..1 | | `NCZ_BLACKHOLE_DISK_SWIRL` | Look | Galactic-swirl disk texture: a logarithmic-spiral phase wind shears the orbital noise into spiral filaments, opens radial dust lanes, and lowers the brightness floor. 0 keeps the original flat-disk texture bit-identical; 1 is the full swirl (`swirl` preset). |
| `disk-blackbody` | enum | `off` | off,on |  | `NCZ_BLACKHOLE_DISK_BLACKBODY` | Look | on: colour each disk crossing with the Planck spectrum at the observed temperature g*T (orbital Doppler plus gravitational shift) from a 512-entry table baked at startup, so the approaching side is bluer and brighter and the inner edge hotter. off: the palette's own colour (bit-identical). |
| `disk-core` | float | `0` | 0..2 |  | `NCZ_BLACKHOLE_DISK_CORE` | Look | Extra emissivity in the innermost region of the flow plus a steeper radial temperature profile near the ISCO (a Page-Thorne-like flux shape raised toward the rim), for a white-hot core fading through yellow and orange to red. 0 keeps the current profile (default). |
| `photon-ring-glow` | float | `0` | 0..2 |  | `NCZ_BLACKHOLE_PHOTON_RING_GLOW` | Look | Brightens the n>=2 lensed disk images and narrows their bright band toward the inner edge, so the ring reads as a narrow emissive glow instead of an outline. It multiplies real lensed emission; no overlay is drawn. 0 keeps physical images (default). |
| `disk-noise-mode` | enum | `single` | single,dual |  | `NCZ_BLACKHOLE_DISK_NOISE_MODE` | Look | single: one sheared noise field (default). dual: a second cross-faded layer on the same restart clock with its own radial band and drift, averaged by variance, so the pattern cannot wind into thin rings over a long run. Composes with disk-swirl and disk-shear. |
| `disk-thickness-floor` | float | `0` | 0..2 |  | `NCZ_BLACKHOLE_DISK_THICKNESS_FLOOR` | Look | At grazing view angles gives the thin slab a finite path length and a density floor, so edge-on shots do not show hard-edged holes. 0 keeps the zero-thickness plane (default). |
| `light-travel-time` | bool | `false` |  | | `NCZ_BLACKHOLE_LIGHT_TRAVEL_TIME` | Physics | Delay disk patterns along single-hole table rays in Schwarzschild coordinate time. |
| `synchrotron` | bool | `false` |  | | `NCZ_BLACKHOLE_SYNCHROTRON` | Physics | Single-hole optically thin radio flow with approximate absorption and EHT false colour. |
| `hardening` | float | `1` | 1..3 | | `NCZ_BLACKHOLE_HARDENING` | Look | Thermal colour temperature multiplier with inverse fourth-power dilution. 1 disables hardening. |
| `doppler-shift` | float | `1` | 0..2 |  | `NCZ_BLACKHOLE_DOPPLER_SHIFT` | Look | Scales Doppler colour shift. At 1 the thermal spectrum uses the physical shift with Doppler on. Above 1 exaggerates the shift. |
| `stars` | enum | `spectral` | off,spectral | | `NCZ_BLACKHOLE_STARS` | Look | Two seeded spectral star tiers sampled along the escaped trajectory; off skips star shading. |
| `temperature-profile` | enum | `page-thorne` | page-thorne,legacy | | `NCZ_BLACKHOLE_TEMPERATURE_PROFILE` | Physics | Schwarzschild zero-torque thin disk; legacy restores the radial power law. |
| `disk-detail` | enum | `filaments` | filaments,legacy | | `NCZ_BLACKHOLE_DISK_DETAIL` | Look | Differentially rotating orbital filaments; legacy restores isotropic detail. |
| `flight-glare` | float | `0.12` | 0..1 |  | `NCZ_BLACKHOLE_FLIGHT_GLARE` | Look | Flight-only bright-source diffusion; 0 disables the optical bloom taps. |
| `anamorphic` | float | `0.03` | 0..1 |  | `NCZ_BLACKHOLE_ANAMORPHIC` | Look | Flight-only horizontal bright-source streak; 0 disables. |
| `edge-ca` | float | `0.35` | 0..2 |  | `NCZ_BLACKHOLE_EDGE_CA` | Look | Flight-only subpixel edge colour separation; 0 disables. |
| `flightcam` | enum | `on` | off,on |  | `NCZ_BLACKHOLE_FLIGHTCAM` | Camera | Integrated cinematic camera for single-hole auto/director paths. off preserves the legacy camera; explicit flyby values remain available. |
| `flightplan` | string | `auto` |  |  | `NCZ_BLACKHOLE_FLIGHTPLAN` | Camera | auto sequences the compiled mission-inspired library; a catalogue id pins a plan; off selects legacy paths. Mission eccentricities are not verified ephemerides. |
| `flight-shot` | enum | `auto` | auto,dread,edge,wall,look-up,plunge,reveal,flyby |  | `NCZ_BLACKHOLE_FLIGHT_SHOT` | Camera | Pin a cinematic shot for capture or sequence all seven with auto. |
| `orbit-e` | float | `0` | 0..5 |  | `NCZ_BLACKHOLE_ORBIT_E` | Camera | 0 uses the seeded conic; positive values override eccentricity. Flight uses powered conic tracking, not a geodesic. |
| `periapsis` | float | `0` | 0..60 |  | `NCZ_BLACKHOLE_PERIAPSIS` | Camera | Conic periapsis in Schwarzschild radii; 0 uses the plan. Flight floor is 3.4 rs. |
| `flight-aberration` | enum | `on` | off,on |  | `NCZ_BLACKHOLE_FLIGHT_ABERRATION` | Camera | Lorentz sightline transform and sky Doppler for the flight observer velocity. |
| `flight-dust` | enum | `on` | off,on |  | `NCZ_BLACKHOLE_FLIGHT_DUST` | Look | Sparse local particles with velocity-scaled streaks; zero contribution at rest. |
| `auto-exposure` | enum | `on` | off,on |  | `NCZ_BLACKHOLE_AUTO_EXPOSURE` | Look | Flight iris uses distance as a brightness proxy: 1.5 s darkening and 7 s recovery. |
| `vignette` | float | `0.12` | 0..1 |  | `NCZ_BLACKHOLE_VIGNETTE` | Look | Flight-only optical edge attenuation; 0 disables. |
| `film-grain` | float | `0.001` | 0..0.01 |  | `NCZ_BLACKHOLE_FILM_GRAIN` | Look | Flight-only deterministic multiplicative grain; 0 disables and black remains black. |
| `framing` | enum | `close` | close,legacy | | `NCZ_BLACKHOLE_FRAMING` | Camera | close holds the default single-hole camera near ten degrees elevation with a large shadow; legacy retains the random path. |
| `taa` | enum | `auto` | auto,on,off | | `NCZ_BLACKHOLE_TAA` | System | One history buffer with image-motion reprojection and YCoCg variance clipping. auto enables on mid/weak GPUs. Captures bypass it. |
| `star-density` | float | `1` | 0..3 | x | `NCZ_BLACKHOLE_STAR_DENSITY` | Look | Multiplier on the number of background stars. |
| `mass` | string | `auto` | auto, off, 5..1e11 | — | `NCZ_BLACKHOLE_MASS` | Look | auto draws 5..1e10 Msun logarithmically; off preserves legacy framing and speed; numeric pins mass from 5 to 1e11 Msun. Artistic observer-distance law. |
| `lens-boost` | float | `1` | 1..2 | — | `NCZ_BLACKHOLE_LENS_BOOST` | Look | Artistic background-only deflection gain. 1 preserves GR; unpinned mass=auto uses 1.25. |
| `ejecta` | enum | `on` | off,on,rich | — | `NCZ_BLACKHOLE_EJECTA` | Look | Analytic jet knots and broad disk wind on the existing bent ray samples; off restores the previous jet. |
| `ejecta-rate` | float | `1` | 0..4 | — | `NCZ_BLACKHOLE_EJECTA_RATE` | Look | Outward wind animation rate; zero disables the added emission. |
| `galaxy-object` | enum | `auto` | auto,m87,sgra,random,off | — | `NCZ_BLACKHOLE_GALAXY_OBJECT` | Look | Artistic galaxy family: m87 elliptical or sgra barred spiral pins mass; auto and random vary seeded types each cycle; off hides the galaxy. |
| `galaxy-type` | enum | `auto` | auto,spiral,flocculent,barred,lenticular,elliptical,irregular,ring,edge-on,interacting | — | `NCZ_BLACKHOLE_GALAXY_TYPE` | Look | Seeded artistic morphology, or pin one of nine families. Real object choice takes precedence. |
| `nebula` | string | `auto` | auto, off, 0..2 | x | `NCZ_BLACKHOLE_NEBULA` | Look | Seeded cloud amount, baked once per launch. |
| `sky-extras` | enum | `on` | off,on | — | `NCZ_BLACKHOLE_SKY_EXTRAS` | Look | Artistic distant galaxies, clusters and absorbing dust. |
| `background-detail` | enum | `auto` | auto,off,low,rich | — | `NCZ_BLACKHOLE_BACKGROUND_DETAIL` | Look | Detail of the interstellar background and far-off galaxies: off, low or rich. auto = low on weak GPUs, rich otherwise; the far-field layer also scales with the scene-quality tier. |
| `galaxies` | float | `1` | 0..3 | x | `NCZ_BLACKHOLE_GALAXIES` | Look | Density of the far-off galaxies, galaxy groups and globular-like clusters in the background (0 turns them off). |
| `nebulae` | float | `1` | 0..3 | x | `NCZ_BLACKHOLE_NEBULAE` | Look | Density of the distant nebula and star-forming regions in the far background. |
| `nebula-kinds` | list | `` | ha,oiii,reflection,dark,cygnus | — | `NCZ_BLACKHOLE_NEBULA_KINDS` | Look | Interstellar background colour scheme: ha (H-alpha red), oiii (OIII teal), reflection (blue), dark (molecular), cygnus (magenta/cyan on violet). Empty = auto from the launch's decorrelation scheme. |
| `debris` | enum | `auto` | auto,off,low,rich | — | `NCZ_BLACKHOLE_DEBRIS` | Look | Debris in the accretion ring: destroyed planetoids (rock chunks and glowing fragments), tidal streams from torn stars, whole disrupted systems and infalling gas filaments. auto = off on weak GPUs, low otherwise, scaling with the scene-quality tier. |
| `debris-infall-rate` | float | `1` | 0..3 | x | `NCZ_BLACKHOLE_DEBRIS_INFALL_RATE` | Look | How strongly debris brightens (heats) as it spirals toward the ISCO; 0 = uniform brightness. |
| `nebula-palette` | enum | `auto` | auto,cool,warm,mixed | — | `NCZ_BLACKHOLE_NEBULA_PALETTE` | Look | Seeded or pinned cloud emission colour family. |
| `jet` | float | `1` | 0..2 | x | `NCZ_BLACKHOLE_JET` | Look | Multiplier on the polar jets. |
| `jet-axis` | enum | `spin` | spin,disk |  | `NCZ_BLACKHOLE_JET_AXIS` | Look | spin follows the black hole spin axis; disk follows the disk normal. |
| `jet-opening` | float | `8` | 0..45 | deg | `NCZ_BLACKHOLE_JET_OPENING` | Look | Half-angle of the straight-ray conical jet approximation. |
| `jet-asymmetry` | float | `0.5` | 0..1 |  | `NCZ_BLACKHOLE_JET_ASYMMETRY` | Look | Brightness difference between the approaching and receding jet; 0 is symmetric. |
| `jet-beaming` | float | `0.5` | 0..1.5 |  | `NCZ_BLACKHOLE_JET_BEAMING` | Look | Doppler-beaming asymmetry of the twin jets: 0 = identical lobes, higher = the lobe pointing toward the camera brighter and the receding lobe dimmer. Both lobes are always drawn. |
| `jet-precession` | float | `1` | 0..4 |  | `NCZ_BLACKHOLE_JET_PRECESSION` | Look | Slow precession (wobble) of the jet axis around the disk normal: 0 = fixed axis, 1 = the default 5-degree wobble. |
| `jet-width` | float | `1` | 0.3..3 |  | `NCZ_BLACKHOLE_JET_WIDTH` | Look | Multiplier on the collimation (width) of both jets. |
| `jet-color` | enum | `auto` | auto,palette,blue,white,orange,cyan |  | `NCZ_BLACKHOLE_JET_COLOR` | Look | Colour of the jets: auto and palette track the disk palette; blue, white, orange, cyan are fixed non-thermal colours, consistent across palettes. |
| `quasar-glare` | float | `1` | 0..2 |  | `NCZ_BLACKHOLE_QUASAR_GLARE` | Look | Quasar-scene-only luminosity gain: disk-core and jet-base radiance rise steeply (about inverse-square) as the camera approaches, at a fixed exposure, so near shots saturate toward white while far shots keep the disk luminous and the jet visible. 0 = the pre-option look (default 1, maximum 2). The gain is rate-limited (a few percent per second) and ramps in over several seconds: no flashing or strobing. Every other scene is unaffected. |
| `hot-sector` | float | `0.22` | 0..1 |  | `NCZ_BLACKHOLE_HOT_SECTOR` | Look | Amplitude of the rotating bright sector in the stylized palette. |
| `scene` | enum | `random` | single,binary,merger,tidal-disruption,galaxy-zoom,three-body,quasar,random |  | `NCZ_BLACKHOLE_SCENE` | Scene | random: pick a scene at launch and move on to another every scene-rotate seconds, skipping scenes this GPU cannot hold at a playable frame rate (default). single: one black hole. |
| `scene-quality` | enum | `auto` | auto,light,rich |  | `NCZ_BLACKHOLE_SCENE_QUALITY` | Scene | light: thin-lens approximation for integrated GPUs; rich: every ray is integrated through the field of all holes. |
| `mass-ratio` | float | `0` | 0..1 |  | `NCZ_BLACKHOLE_MASS_RATIO` | Scene | Mass of the lighter hole divided by the heavier one (binary and merger); 0 = random per launch or per merger. |
| `separation` | float | `0` | 0..40 | Rs | `NCZ_BLACKHOLE_SEPARATION` | Scene | Orbital separation in Schwarzschild radii of the heavier hole (binary, merger start, three-body size); 0 = scene default. |
| `scene-cycle` | float | `0` | 0..3600 | s | `NCZ_BLACKHOLE_SCENE_CYCLE` | Scene | Seconds per cycle of the repeating scenes (merger, tidal-disruption, galaxy-zoom); 0 = scene default (75, 110, 80). |
| `scene-rotate` | float | `300` | 0..3600 | s | `NCZ_BLACKHOLE_SCENE_ROTATE` | Scene | With scene random: seconds before the saver moves on to another scene; 0 = keep the first pick. A scene that cannot hold the frame rate on this GPU is dropped and remembered. |
| `ripples` | float | `1` | 0..2 | x | `NCZ_BLACKHOLE_RIPPLES` | Scene | Strength of the artistic gravitational-wave ripples (binary and merger). |
| `lens` | float | `0` | 0..6 | deg | `NCZ_BLACKHOLE_LENS` | Camera | Zoom factor of the view: vertical field of view is about 2 atan(1/lens) (1 = 90 degrees, immersive; 2.5 to 3.5 = a compressed, telephoto... |
| `frame-x` | float | `0` | -1..1 |  | `NCZ_BLACKHOLE_FRAME_X` | Camera | Shifts the composition sideways (negative puts the hole right of center, 0.55 is about a third of a 16:9 frame). |
| `frame-y` | float | `0` | -1..1 |  | `NCZ_BLACKHOLE_FRAME_Y` | Camera | Shifts the composition vertically (positive puts the hole lower). |
| `flyby` | enum | `auto` | auto,orbit,slow-orbit,equatorial,polar,plunge,slingshot,drift,sweep,random,director,legacy,probe |  | `NCZ_BLACKHOLE_FLYBY` | Camera | auto: the original per-launch path for the single hole in the classic style, the director for the scenes and the enhanced style (the gala... |
| `speed` | float | `1` | 0.1..4 |  | `NCZ_BLACKHOLE_SPEED` | Camera | Time scale of the whole animation (camera, disk rotation, palette drift). |
| `distance-min` | float | `0` | 0..60 | Rs | `NCZ_BLACKHOLE_DISTANCE_MIN` | Camera | Closest camera distance in units of the Schwarzschild radius; 0 = per-path default. |
| `distance-max` | float | `0` | 0..120 |  | `NCZ_BLACKHOLE_DISTANCE_MAX` | Camera | Farthest camera distance; 0 = per-path default. |
| `inclination` | float | `-1` | -1..90 | deg | `NCZ_BLACKHOLE_INCLINATION` | Camera | Elevation of the view above the disk plane in degrees; -1 = automatic. |
| `plan-jitter` | float | `0.3` | 0..1 | deg | `NCZ_BLACKHOLE_PLAN_JITTER` | Camera | How far each five-minute re-roll may wander from a pinned flight plan. |
| `disk-inclination` | float | `-1` | -1..90 | deg | `NCZ_BLACKHOLE_DISK_INCLINATION` | Geometry | Observer inclination from the disk normal: 0 views the disk face-on as a round ring, 90 edge-on as a thin line, and in between the lensed far side of the disk arches over the shadow. Negative uses the automatic geometry. In Kerr mode this angle sets the sightline to the equatorial disk and spin axis. |
| `disk-position-angle` | float | `-1` | -1..360 | deg | `NCZ_BLACKHOLE_DISK_POSITION_ANGLE` | Geometry | Position angle of the image on the sky, measured east from north (up on the screen): rotates the disk, its lensed images and its lensed f... |
| `disk-tilt` | float | `-1` | -1..90 | deg | `NCZ_BLACKHOLE_DISK_TILT` | Geometry | Geometric tilt of one flat disk relative to the spin axis; use an explicit value for a misaligned disk. The selected jet axis controls the jet. Tilted disks use the Schwarzschild path. 0 = coplanar, 90 = the disk contains the spin axis. Negative = automatic: a small seeded tilt slowly precesses. |
| `spin-axis-inclination` | float | `-1` | -1..180 | deg | `NCZ_BLACKHOLE_SPIN_AXIS_INCLINATION` | Geometry | Inclination of the spin axis to the line of sight, in degrees: 0 points the axis (and so the jets) at the viewer, 90 puts it in the plane... |
| `spin-axis-position-angle` | float | `-1` | -1..360 | deg | `NCZ_BLACKHOLE_SPIN_AXIS_POSITION_ANGLE` | Geometry | Position angle of the spin axis on the sky, measured east from north (up on the screen). It sets which way the projected spin axis points where the axis is visible. It orients the jets and, with Kerr enabled, the frame-dragged shadow. Negative = automatic: the per-launch value follows the drawn spin axis. |
| `duration` | float | `0` | 0..3600 | s | `NCZ_BLACKHOLE_DURATION` | Camera | Seconds per flyby before it restarts with a new variation (with a short fade); 0 = the path's natural length. |
| `spin` | float | `0` | 0..0.998 |  | `NCZ_BLACKHOLE_SPIN` | Physics | Dimensionless spin sets the equatorial Kerr ISCO. With Kerr enabled it also changes the shadow and bending. Zero uses the Schwarzschild atlas. Left unset, a generic hole draws a seeded spin from its mass class (shown as drawn on the display); a catalog object uses its record (est). |
| `spin-direction` | enum | `auto` | auto,prograde,retrograde |  | `NCZ_BLACKHOLE_SPIN_DIRECTION` | Physics | Prograde or retrograde disk rotation relative to the spin axis. Auto picks a seeded direction. This changes the disk Doppler shift, ISCO and camera orbit direction. |
| `kerr` | enum | `auto` | off,auto,on |  | `NCZ_BLACKHOLE_KERR` | Physics | Auto uses Kerr for supported spinning thin-disk views on mid and strong GPU classes. On also allows weak GPUs. Off uses Schwarzschild bending and the spin-dependent disk edge. |
| `rotation-speed` | float | `1` | 0..3 | x | `NCZ_BLACKHOLE_ROTATION_SPEED` | Physics | Multiplier on the disk rotation rate. |
| `precession` | float | `1` | 0..4 | x | `NCZ_BLACKHOLE_PRECESSION` | Physics | Multiplier on the disk's slow precession (auto camera path only). |
| `temperature` | float | `1` | 0.3..1.6 | x | `NCZ_BLACKHOLE_TEMPERATURE` | Physics | Multiplier on the disk heat, which shifts colors toward the hot end. |
| `disk-outer` | float | `12` | 6..80 | Rs | `NCZ_BLACKHOLE_DISK_OUTER` | Physics | Outer radius of the accretion disk in Schwarzschild radii. |
| `jet-length` | float | `22.2` | 5..250 | Rs | `NCZ_BLACKHOLE_JET_LENGTH` | Physics | Length scale of the polar jets in Schwarzschild radii (brightness falls off exponentially). |
| `torus` | enum | `auto` | off,auto,light,rich |  | `NCZ_BLACKHOLE_TORUS` | Physics | Artistic clumpy dust in supermassive nuclei. Auto uses light on weak GPUs and rich otherwise. |
| `torus-opening` | float | `-1` | -1..90 | degrees | `NCZ_BLACKHOLE_TORUS_OPENING` | Physics | Angular extent above and below the disk plane in degrees. Negative selects a seeded 30 to 60 degrees. Artistic. |
| `torus-density` | float | `1` | 0..2 |  | `NCZ_BLACKHOLE_TORUS_DENSITY` | Physics | Artistic extinction and scattering strength. Zero removes the torus. |
| `clouds` | enum | `normal` | off,light,normal,rich |  | `NCZ_BLACKHOLE_CLOUDS` | Physics | Artistic red, teal and mixed ionised clouds in supermassive nuclei. Bound cloud motion uses Schwarzschild test-particle orbits. |
| `infall` | enum | `normal` | off,light,normal,rich |  | `NCZ_BLACKHOLE_INFALL` | Physics | Seeded bodies in single-hole scenes. Test-particle orbits use Schwarzschild gravity. Appearance and population are artistic. Heating and tides are approximate. The weak tier defaults to light. Off disables the environment. |
| `tidal` | enum | `off` | auto,off,strong | x | `NCZ_BLACKHOLE_TIDAL` | Physics | Auto scales tides with mass. Off restores legacy visuals. Strong multiplies tidal strain above onset and debris yield by 1.5. |
| `debris-level` | enum | `auto` | auto,low,medium,high | x | `NCZ_BLACKHOLE_DEBRIS_LEVEL` | Physics | Caps new tidal debris sprites at 8, 24 or 48. Auto uses the GPU tier cap. The GPU tier can lower any setting. |
| `infall-rate` | float | `1` | 0..4 | x | `NCZ_BLACKHOLE_INFALL_RATE` | Physics | Multiplier for randomized replacement arrivals. Zero disables replacements. |
| `infall-classes` | string | `all` | all,stars,clouds,debris,comets,streams |  | `NCZ_BLACKHOLE_INFALL_CLASSES` | Physics | Comma-separated classes. All uses the environment mix. |
| `infall-time-scale` | float | `1` | 0..8 | x | `NCZ_BLACKHOLE_INFALL_TIME_SCALE` | Physics | Scales the compressed orbit clock. Zero stops the bodies. |
| `infall-max` | int | `0` | 0..64 |  | `NCZ_BLACKHOLE_INFALL_MAX` | Physics | Limits the number of orbiting and plunging bodies. Zero uses the tier and environment cap. |
| `scale-bodies` | enum | `auto` | auto,off |  | `NCZ_BLACKHOLE_SCALE_BODIES` | Physics | Auto scales body sizes, brightness and tidal debris with the hole's mass: heavy holes show fine specks and thin long streams, light holes large clumpy bodies. Off keeps the legacy tier sizes exactly. |
| `environment` | enum | `auto` | auto,stellar,intermediate,supermassive,off |  | `NCZ_BLACKHOLE_ENVIRONMENT` | Physics | Auto selects by black hole mass. Stellar adds a feeding companion. Intermediate models a globular cluster. Supermassive models a galactic nucleus. Distances and populations are artistically compressed. Off disables infall. |
| `companion` | float | `0` | 0..1 |  | `NCZ_BLACKHOLE_COMPANION` | Physics | Strength of the blue supergiant companion and feeding stream. Stellar environments enable it by default. The star and stream follow the bent light rays and can be hidden by the disk or shadow. Artistic. |
| `style` | enum | `classic` | classic,enhanced |  | `NCZ_BLACKHOLE_STYLE` | Look | classic: the original Black Hole look (default). enhanced: thermal disk material by default (an explicit palette wins), plus the director camera for flyby=auto, luminance tone map, disk hot spots and spiral wave, photon ring, bright star layer, jet precession and occlusion, jet duty 0.75 and burn-in drift. Options set explicitly always win. |
| `jet-duty` | float | `1` | 0..1 | x | `NCZ_BLACKHOLE_JET_DUTY` | Look | Fraction of the time the jets are on; they fade in and out over a slow cycle (about 3 minutes). |
| `drift` | bool | `false` |  | px | `NCZ_BLACKHOLE_DRIFT` | Look | Slowly drift the composition (about 8 percent of the frame over several minutes) and add occasional dim passages, so no bright region sta... |
| `photon-ring` | float | `0` | 0..2 |  | `NCZ_BLACKHOLE_PHOTON_RING` | Look | Additional gain on integrated disk images after at least two plane crossings: gain = 1 + photon-ring + 0.25*images. Zero keeps physical images; no outline is drawn. Enhanced and thermal defaults remain 1. |
| `bright-stars` | float | `1` | 0..2 |  | `NCZ_BLACKHOLE_BRIGHT_STARS` | Look | Brightness of a sparse layer of bright stars that makes the lensing easy to follow (enhanced default: 1). |
| `tonemap` | enum | `classic` | classic,luminance,aces,agx |  | `NCZ_BLACKHOLE_TONEMAP` | Look | classic: the original per-channel curve (default). luminance: compresses brightness and keeps the hue, so hot saturated regions stay colored with a pale core (enhanced default). aces: a film-like ACES shoulder, so the photon ring and the beamed approach keep their colour instead of clipping to a flat white cap. agx: an AgX-style filmic curve that rolls hot highlights off while desaturating them (needs the post chain; off by default). |
| `disk-structure` | float | `0` | 0..2 | x | `NCZ_BLACKHOLE_DISK_STRUCTURE` | Look | Strength of the orbiting hot spots and the spiral density wave in the disk. |
| `lensing` | bool | `true` |  |  | `NCZ_BLACKHOLE_LENSING` | Physics | Turn off to draw straight rays (debugging). |
| `caption` | enum | `auto` | auto,off,always |  | `NCZ_BLACKHOLE_CAPTION` | Look | Named object caption. Auto shows it for the first 12 seconds. Off hides it. Always keeps it visible. |
| `telemetry-font` | enum | `hud` | hud,classic |  | `NCZ_BLACKHOLE_TELEMETRY_FONT` | Look | Telemetry bitmap font: hud uses squared 7x11 cells; classic preserves the original 5x8 face. Integer nearest sampling, tabular figures, no blur. Applied at next start. |
| `telemetry` | bool | `true` |  |  | `NCZ_BLACKHOLE_TELEMETRY` | Look | Four-corner telemetry readout (encounter, geometry, render, clock), drawn by the engine as the final pass. On by default; the cygnus and enhanced presets turn it on. |
| `telemetry-contrast` | bool | `true` |  |  | `NCZ_BLACKHOLE_TELEMETRY_CONTRAST` | Look | Automatic per-corner text colour for the telemetry overlay: each corner samples the brightness behind it about twice a second and picks the dim amber or a near-black ink, whichever reaches the 4.5:1 contrast target (with hysteresis and smoothing). On by default; off keeps the dim amber everywhere. |
| `promo` | bool | `true` |  |  | `NCZ_BLACKHOLE_PROMO` | Look | A larger line at the bottom centre of the frame showing www.ncz-os.com, drawn by the engine as the last pass and kept legible by the same automatic ink choice as the telemetry overlay. On by default; set promo=false to hide it. Re-read at the next start: the option set is resolved once per process. |
| `facts` | bool | `true` |  |  | `NCZ_BLACKHOLE_FACTS` | Look | A short black hole fact under the project link, changing about every 12 seconds. Facts come from the sourced object catalog and a list of well-known physics and history; none is shown when the frame is too small to hold two lines of text. |
| `capture` | string | `` |  |  | `NCZ_BLACKHOLE_CAPTURE` | Capture | Capture-quality mode: write frames as 16-bit PNG to this printf pattern (for example shots/bh-%04d.png) and exit. |
| `capture-at` | float | `0` | 0..36000 | s | `NCZ_BLACKHOLE_CAPTURE_AT` | Capture | Scene time of the first captured frame (the animation clock is driven by the capture, not the wall clock). |
| `capture-frames` | int | `1` | 1..100000 |  | `NCZ_BLACKHOLE_CAPTURE_FRAMES` | Capture | Number of frames to capture. |
| `capture-fps` | float | `30` | 0.001..240 |  | `NCZ_BLACKHOLE_CAPTURE_FPS` | Capture | Scene-time step between captured frames is 1 / capture-fps. |
| `capture-size` | string | `3840x2160` |  |  | `NCZ_BLACKHOLE_CAPTURE_SIZE` | Capture | Output size WIDTHxHEIGHT, rendered natively (for example 3840x2160, 5120x2160, 2160x3840). |
| `capture-supersample` | int | `3` | 1..8 |  | `NCZ_BLACKHOLE_CAPTURE_SUPERSAMPLE` | Capture | N: each frame averages N x N jittered sub-pixel passes. |
| `capture-steps` | int | `700` | 80..4000 |  | `NCZ_BLACKHOLE_CAPTURE_STEPS` | Capture | Ray-step budget per pixel in capture mode (the screensaver adapts between 80 and 260). |
| `adaptive` | bool | `true` |  |  | `NCZ_BLACKHOLE_ADAPTIVE` | System | Measure frame times and lower the ray-step budget when frames miss the display refresh, with hysteresis (only when quality is auto). |
| `quality` | enum | `auto` | auto,low,medium,high,ultra |  | `NCZ_BLACKHOLE_QUALITY` | System | Ray-march step budget tier. |
| `corona` | float | `0` | 0..2 |  | `NCZ_BLACKHOLE_CORONA` | Look | Strength of the hot, optically thin halo around the inner flow (procedural Comptonisation stand-in, not the disk). 0 disables it and keeps the pre-corona image. |
| `corona-extent` | float | `0.6` | 0..4 |  | `NCZ_BLACKHOLE_CORONA_EXTENT` | Look | Radial extent of the corona halo in units of the innermost stable orbit. |
| `corona-temperature` | float | `1.6` | 1..3 |  | `NCZ_BLACKHOLE_CORONA_TEMPERATURE` | Look | Colour temperature multiplier of the corona halo; higher shifts it toward blue-white. Independent of the disk temperature and the disk-emission gate. |
| `images` | float | `0` | 0..3 |  | `NCZ_BLACKHOLE_IMAGES` | Physics | Schwarzschild higher-order image gain, 0 to 3: adds 0.25*images to the same integrated radiance after two plane crossings. Zero preserves all images. Single-hole light quality uses the same tables; approximate multi-hole light scenes cap this control at zero. |
| `sweep-range` | float | `60` | 0..90 |  | `NCZ_BLACKHOLE_SWEEP_RANGE` | Camera | Half-amplitude of the inclination sweep (flyby=sweep): the camera moves between the base inclination minus this and plus this. 0 holds the camera at the base inclination. |
| `sweep-phase` | float | `0` | 0..360 |  | `NCZ_BLACKHOLE_SWEEP_PHASE` | Camera | Starting phase of the inclination sweep (flyby=sweep): 0 starts at the base inclination moving toward face-on. Only the sweep direction still comes from the seed. |
| `seed` | int | `0` | 0..4.29497e+09 |  | `NCZ_BLACKHOLE_SEED` | System | Fixes the per-launch randomness so a run can be reproduced; 0 = random. |
| `screen-role` | enum | `scene` | scene,data |  | `NCZ_BLACKHOLE_SCREEN_ROLE` | System | scene: render the black hole scene (default). data: draw a live data panel for the object the scene screen shows, a cheap 2D sheet that never ray marches. Set by the launcher on every screen but the one rendering the scene. Command line or environment only; the role is read before the config file. See `docs/BLACKHOLE-DATA-SCREEN.md`. |
| `session` | string | `` |  |  | `NCZ_BLACKHOLE_SESSION` | System | Names the pair of processes that share one scene. A scene process with a session id writes its resolved state (object, seed, mass, spin, view angle, shot, rates) to a small file about once a second; a data process with the same id reads it. 1 to 48 characters of A-Z a-z 0-9 _ . - ; empty = no sharing. |
| `fact-layout` | enum | `single` | single,dual |  | `NCZ_BLACKHOLE_FACT_LAYOUT` | System | single: this screen shows short rotating facts; dual: the data screen carries the facts and this screen keeps its caption only (set by the launcher when a data screen runs). |
| `data-fps` | int | `15` | 1..60 |  | `NCZ_BLACKHOLE_DATA_FPS` | System | Redraws per second of the data panel (screen-role=data). The panel is cheap; a low rate keeps the GPU near idle. |
| `hdr` | enum | `off` | off,on |  | `NCZ_BLACKHOLE_HDR` | Look | on: render the scene into a half-float target and tone map at the end, so disk and ring values above 1.0 survive to the curve. A GPU without a renderable float target falls back to the off path. off: the original single-pass display transform (bit-identical). |
| `bloom-mode` | enum | `legacy` | legacy,karis |  | `NCZ_BLACKHOLE_BLOOM_MODE` | Look | legacy: the palette halo inside the scene shader (default). karis: a 6-level screen-space downsample/upsample chain fed by the linear buffer, with a luma-weighted Karis average on the first level so single bright pixels do not sparkle; the bloom option sets its strength. |
| `auto-exposure-mode` | enum | `flight` | flight,histogram |  | `NCZ_BLACKHOLE_AUTO_EXPOSURE_MODE` | Look | flight: the camera iris that reads distance (default). histogram: read back a small level of the linear buffer one frame late, build a log-luminance histogram, and hold the median at a fixed key while the brightest 0.5 percent stays in range, smoothed over time. No readback happens when off. |
| `grade` | float | `0` | 0..1 |  | `NCZ_BLACKHOLE_GRADE` | Look | Cinematic finish in the final pass only: a slight vignette plus deterministic per-frame film grain that is weaker in the blacks. 0 keeps the frame unchanged (default). |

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
half float, or fp32 where 16F is not colour-renderable; a driver without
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

Emission/reflection colour families, dust, small galaxies, clusters and an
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

`galaxy-object=auto|m87|sgra|random|off` and
`galaxy-type=auto|spiral|flocculent|barred|lenticular|elliptical|irregular|ring|edge-on|interacting`
select an artistic morphology. The real-object choices force an elliptical
M87-like profile or barred Milky-Way-like disk and the corresponding mass.
Sgr A* suppresses the strong jet. Auto/random selects nine seeded families;
successive cycles advance to another type. Galaxy albedo/dust is baked into a
2048-square mipmapped linear RGBA8 texture at each cycle boundary (about
21.3 MiB with mipmaps). The black hole now uses the shared single-hole
trajectory atlas; the galaxy ray retains the actual observer as its origin and smoothly
blends its direction toward the escaped geodesic direction near the nucleus. The initial
distance is 26,000 rs and the closing distance follows the mass law. Galaxy
length scales and timing remain artistic, enormously compressed from reality.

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

Real-object closing views use roughly 17 degrees from the axis for elliptical
(M87-like) scenes and 30 degrees for barred (Sgr A*-like) scenes. M87's jet
is artistically dimmed during the closing shot to retain the dark ring centre.
Sgr A* uses a dim, seeded flaring disk, but this pass does not implement a
resolved GRMHD/RIAF flow or orbiting S-stars.
