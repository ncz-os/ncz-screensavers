# Black Hole options

The C option table and chooser schema are checked byte-for-byte by a compiled
CLI fixture in `tools/tests/test_blackhole_audit.py`. The tables below cover
all 163 Black Hole options, including capture and Cygnus. Generic rendering and
audio controls come from `ncz_harness_cfg.c`.
See [PASS 2 specification](BLACKHOLE-PASS2-SPEC.md) for the Page–Thorne formula,
new defaults, per-pixel costs, temporal limitations and parity harness.


Default Black Hole scenes now have nearly aligned disks and jets. Pinned equatorial plans may be exactly aligned because plan jitter no longer imposes a minimum tilt.

## Kerr views

`--kerr=auto` uses the Kerr atlas on mid and strong GPU classes for
eligible spinning single-hole views with an orbit or slow orbit, a fixed
viewing inclination, natural path duration, and no active infall or
environment. The default flyby, sweep, and director use Schwarzschild
bending with the spin-dependent disk edge. `--kerr=on` allows the atlas
on any class and on changing camera paths. `--kerr=off` and spin zero use
the original Schwarzschild shader.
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
Radio and thick flows, corona, tilted disks, explicitly selected Voyager
flight, infall or a requested populated environment and other scenes
use their existing renderers when explicitly selected. Forcing Kerr in
an eligible scene omits implicit infall bodies, the supermassive
environment and the body camera, and uses the regular camera when flight
was automatic. The 352 × 352 atlas uses nearest-neighbor disk crossings,
which can produce visible steps along disk edges and textures. Telemetry
shows the spin, ISCO and the baked shadow width and height.

## Resolution and precedence

The engine resolves defaults < saved `[blackhole]` key file < selected preset
< environment < command line. The saved file is
`$XDG_CONFIG_HOME/ncz-screensavers/blackhole.conf` (or `~/.config/...`);
`NCZ_BLACKHOLE_CONFIG` overrides it. `NCZ_BLACKHOLE_COLORS` aliases `palette`
and `NCZ_BLACKHOLE_FIXED_SEED` aliases `seed`. The legacy `faithful` palette
value also works in cycle lists. Invalid values warn and retain
the lower-priority value; unknown CLI options exit with status 2.

`corona` is a 0 to 2 multiplier (default 0, off) for the hot, optically thin gas that sits above the disk - the corona, as its own component, separate from the disk and controllable independently. `corona-extent` (0 to 4, default 0.6) is its radial extent in units of the ISCO; `corona-temperature` (1 to 3, default 1.6) is a colour-temperature multiplier that shifts its blue-white base along the blackbody locus. It is a procedural approximation of the Comptonising corona, not a plasma simulation: a radial/vertical Gaussian evaluated along the integrated ray, coloured on the blackbody curve and run through the same exposure and tone map as the disk. Because it is a separate component it is NOT gated by `disk-emission` (the `dark-lens` preset can keep a corona while the disk is off); it IS occluded by the capture shadow and attenuated by the disk it passes through, so it degrades gracefully with `lensing=off` (straight rays, no bending) and with `scene-quality=light`, where the thin-lens pass evaluates one fixed-volume corona sample per hole per straight segment instead of one per integration step - the halo stays, the cost stays bounded. At `corona=0` the term is skipped entirely and the image is the pre-corona one.

The torus, RIAF, and spherical modes are procedural approximations, not GRMHD simulations. The ray integration remains Schwarzschild-like; these modes do not model fluid dynamics, magnetic fields, or full Kerr geodesics. The rich tier samples the volume along each integration step; the light tier uses a fixed four-sample approximation, preserving its bounded cost.
The launcher exports stored options and per-run overrides as environment
values. Its options display reports stored/schema values, not the C engine's
fully resolved runtime values. `--print-config` is the engine's resolution
inspection path.

## Model and validation limits

This is a procedural renderer, not a GRMHD simulation. Single-hole rays use
a Schwarzschild-like Binet equation. Multi-hole rich mode superposes fields;
light mode bends once per hole. Changing scene quality changes the approximation,
not just cost. Reducing ray steps can truncate a ray before escape and change
its sky direction. Historical performance measurements are not measurements of
this revision.

`flow=disk` uses plane crossings. Torus and RIAF sample Gaussian vertical
emission; RIAF is broader and dimmer with an additional artistic approaching-side
reduction. Spherical flow has no plane preference: extent 0.5 gives inverse-square
radial weighting, larger extent flattens it, smaller extent concentrates it.
Single-hole volume uses four midpoint samples per integration segment; multi-hole
rich uses one per step and light uses four per segment, including the escaped
leg. These are bounded quadrature approximations, without error-controlled
radiative transfer. TDE retains its separate plane debris stream.

`disk-emission` multiplies disk/flow radiance and disk opacity once. At zero,
the accretion flow vanishes. Jets, synthetic photon rings, bloom, the TDE flare
halo, the companion, and the dusty torus have separate controls. Turbulence is
bounded procedural noise, skipped at zero, not fluid dynamics.

The thermal palette uses the local photon direction and a visible-band Planck spectrum. See [physics status](BLACKHOLE-PHYSICS-STATUS.md) for model limits, reference tests and tier measurements.

## Capture pipeline

Capture averages samples in linear radiance with floating-point targets, then
applies tone mapping, gamma, contrast and the display-space cycle fade. RGBA8
fallback averages display values instead. Invalid capture formats, dimensions,
and PNG write failures return failure. A launcher still requires a fresh file
and a successful child exit. These checks do not validate PNG contents or prove
GPU frame equivalence; runtime capture parity remains an acceptance gate.

## Look

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--folded-disk` | enum | `on` | off,on | on: the thin disks of the single, binary, merger, three-body, quasar and galaxy-zoom scenes wear the folded, flared look of a late tidal-disruption disk (drifting filaments, gas colours that whiten toward the hole and, outside the quasar and galaxy-zoom scenes, keep the palette hue; on weak GPUs the binary, merger and three-body scenes skip the filaments, keep the colours and torn rim, and shade overlapping minidisks only once). off: the plain thin disk the screensaver first shipped with. Ignored by torus, riaf and spherical flows. The earlier name disk-style (tde = on, classic = off) is still accepted and is deprecated. |
| `--film-grain` | float | `0.001` | 0 to 0.01 | Flight-only deterministic multiplicative grain; 0 disables and black remains black. |
| `--vignette` | float | `0.12` | 0 to 1 | Flight-only optical edge attenuation; 0 disables. |
| `--auto-exposure` | enum | `on` | off,on | Flight iris uses distance as a brightness proxy: 1.5 s darkening and 7 s recovery. |
| `--flight-dust` | enum | `on` | off,on | Sparse local particles with velocity-scaled streaks; zero contribution at rest. |
| `--edge-ca` | float | `0.35` | 0 to 2 | Flight-only subpixel edge colour separation; 0 disables. |
| `--anamorphic` | float | `0.03` | 0 to 1 | Flight-only horizontal bright-source streak; 0 disables. |
| `--flight-glare` | float | `0.12` | 0 to 1 | Flight-only bright-source diffusion; 0 disables the optical bloom taps. |
| `--caption` | enum | `auto` | `auto,off,always` | Named object caption. Auto shows it for the first 12 seconds. Off hides it. Always keeps it visible. |
| `--telemetry-contrast` | bool | `true` |  | Automatic per-corner text colour for the telemetry overlay: each corner samples the mean brightness behind it about twice a second and picks the dim amber or a near-black ink, whichever reads better (WCAG 4.5:1 target, with hysteresis and smoothing so the text never flickers). On by default; set telemetry-contrast=false to keep the dim amber everywhere. Re-read at the next start. |
| `--telemetry` | bool | `true` |  | Small dim amber readouts in the four corners of the frame: encounter (top left), geometry (top right), render (bottom left) and clock (bottom right). Drawn by the engine itself as the last pass; only values the engine actually resolved are shown. On by default; set telemetry=false (or turn the Settings toggle off) to hide it. Re-read at the next start: the option set is resolved once per process. |
| `--promo` | bool | `true` |  | A larger line at the bottom centre of the frame showing www.ncz-os.com, drawn by the engine as the last pass and kept legible by the same automatic ink choice as the telemetry overlay. On by default; set promo=false to hide it. Re-read at the next start: the option set is resolved once per process. |
| `--facts` | bool | `true` |  | A short black hole fact under the project link, changing about every 12 seconds. Facts come from the sourced object catalog and a list of well-known physics and history; none is shown when the frame is too small to hold two lines of text. |
| `--telemetry-font` | enum | `hud` | `hud,classic` | Telemetry bitmap font: hud uses squared 7x11 cells; classic preserves the original 5x8 face. Integer nearest sampling, tabular figures, no blur. Applied at next start. |
| `--baked-noise` | enum | `on` | on, off | on: the disk's noise field is sampled from a tileable texture baked once at startup instead of being computed per pixel; the look is the same. off: keep the per-pixel procedural noise. If the texture cannot be baked the per-pixel path is used either way. |
| `--preset` | string | `(empty)` |  | Named bundle of options (see --list-presets): applied above the saved config file and below environment and command line. Empty = none. |
| `--randomize` | enum | `off` | off, look, everything | Re-roll the look on each start. off: keep your settings. look: pick a new palette and look/tuning values inside the safe ranges. everything: also pick the scene type (preset) at random from the scenes this GPU class may run (a scene flagged above the class needs the heavy pool). The roll is printed with its seed; set Random seed (or NCZ_BLACKHOLE_SEED / --seed) to reproduce it. Ranges are listed in docs/BLACKHOLE-RANDOMIZE.md. |
| `--palette` | enum | `stylized` | stylized, kipthorne, thermal, singularity, slingshot, whitehole, eht, psychedelic, synthwave, cygnus, ember, frost, lilac, halloween, winter, valentine, stpatrick, independence, pride, lunarnew, diwali, thanksgiving, easter, hanukkah, christmas | stylized: original art-directed palette. kipthorne: symmetric amber blackbody (Interstellar). thermal: shifted Planck colour mapped to the display at one chosen exposure (faithful is an alias). singularity: strict monochrome white on black (Singularity desktop). slingshot: rust disk with a gold-white beamed arc. whitehole: icy teal and steel blue. eht: Event Horizon Telescope false colour by design (orange crescent). psychedelic: flowing rainbow bands that cycle through the spectrum. synthwave: indigo, magenta and hot pink with a cyan-white core. cygnus: the NCZ-OS 26.10 magenta and cyan on violet-black. ember: Warm blackbody hybrid with reduced Doppler and redshift, a black shadow, and visible foreground disk emission. frost: Cool blackbody hybrid with reduced Doppler and redshift, a black shadow, and visible foreground disk emission. Lilac is a cool violet hybrid. Holiday palettes are available by name. |
| `--seasonal` | enum | `off` | auto,off,stylized,kipthorne,thermal,singularity,slingshot,whitehole,eht,psychedelic,synthwave,cygnus,ember,frost,lilac,halloween,winter,valentine,stpatrick,independence,pride,lunarnew,diwali,thanksgiving,easter,hanukkah,christmas | Auto uses the launch-day holiday palette in half of seeded cycles when palette is unset and a window is active; with no active window it stays in the configured sequence. Off disables automatic selection. A palette name pins it. |
| `--eht-look` | bool | `false` |  | Blurs the image like the Event Horizon Telescope saw it (20 uas beam). Off keeps the sharp ray-traced image. Applies to single holes with a known mass and distance (Sgr A*, M87*). |
| `--eht-beam` | float | `0` | 0 to 60 | Telescope resolution effect. Gaussian full width at half maximum in microarcseconds, using the scene mass and source distance. Zero disables it. An explicit value overrides the EHT look toggle. |
| `--eht-distance` | float | `0` | 0 to 1000 | Physical source distance for the telescope beam. Zero requires a preset with a source distance. |
| `--palette-transition` | float | `8` | 0 to 120 | Seconds to cross-fade when the palette changes (palette cycling). 0 switches instantly. |
| `--cycle-palettes` | string | `(empty)` | stylized, kipthorne, thermal, singularity, slingshot, whitehole, eht, psychedelic, synthwave, cygnus, ember, frost, lilac, halloween, winter, valentine, stpatrick, independence, pride, lunarnew, diwali, thanksgiving, easter, hanukkah, christmas | Comma separated palettes to cycle through after the first one. Empty disables cycling. |
| `--cycle-interval` | float | `90` | 5 to 3600 | Seconds each palette stays before cross-fading to the next one in the cycle list. |
| `--exposure` | float | `1` | 0.2 to 4 | Overall brightness multiplier applied before tone mapping. |
| `--disk-brightness` | float | `1` | 0.2 to 3 | Surface brightness of the accretion disk relative to the per-launch value. |
| `--disk-emission` | float | `1` | 0 to 1 | Multiplier for accretion-flow emission and disk-plane attenuation. 0 removes the disk while preserving the black-hole shadow and lensed sky. |
| `--turbulence` | float | `0` | 0 to 1 | Procedural, time-varying structure in accretion-flow emission; 0 disables its shader work. |
| `--corona` | float | `0` | 0 to 2 | Strength of the hot, optically thin halo around the inner flow (procedural Comptonisation stand-in, not the disk). 0 disables it and keeps the pre-corona image. |
| `--corona-extent` | float | `0.6` | 0 to 4 | Radial extent of the corona halo in units of the innermost stable orbit. |
| `--corona-temperature` | float | `1.6` | 1 to 3 | Colour temperature multiplier of the corona halo; higher shifts it toward blue-white. Independent of the disk temperature and the disk-emission gate. |
| `--bloom` | float | `1` | 0 to 3 | Strength of the halo around the shadow, as a multiple of the palette's own halo (stylized, kipthorne and thermal have none). |
| `--fringe` | float | `0.15` | 0 to 1 | Cyan and magenta color fringing at the bright disk edges (whitehole palette). |
| `--beaming` | float | `1` | 0 to 2 | Artistic colour response in selected palettes. The local thermal frequency shift uses the orbital velocity. |
| `--doppler` | enum | `on` | on, off, cinematic | on uses the orbital Doppler shift for colour. off suppresses its colour contribution. cinematic uses quarter strength. The bolometric transport of artistic palettes still uses the local velocity. |
| `--disk-streaks` | float | `0` | 0 to 1 | Artistic orbital texture stretch. 0 keeps the original texture. 1 gives a 6:1 radial-to-azimuthal frequency multiplier. The shader changes frequency constants with no extra per-pixel operations, passes or texture reads. |
| `--disk-shear` | float | `0` | 0 to 1 | Advect turbulence with the local orbital angular speed. 0 keeps the original texture. |
| `--disk-swirl` | float | `0` | 0 to 1 | Galactic-swirl disk texture: a logarithmic-spiral phase wind shears the orbital noise into spiral filaments, opens radial dust lanes, and lowers the brightness floor. 0 keeps the original flat-disk texture (bit-identical); 1 is the full swirl. (`swirl` preset) |
| `--disk-blackbody` | enum | `off` | off,on | on: colour each disk crossing with the Planck spectrum at the observed temperature g*T (orbital Doppler plus gravitational shift) from a 512-entry table baked at startup, so the approaching side is bluer and brighter and the inner edge hotter. off: the palette's own colour (bit-identical). |
| `--disk-core` | float | `0` | 0 to 2 | Extra emissivity in the innermost region of the flow plus a steeper radial temperature profile near the ISCO (a Page-Thorne-like flux shape raised toward the rim), for a white-hot core fading through yellow and orange to red. 0 keeps the current profile (default). |
| `--photon-ring-glow` | float | `0` | 0 to 2 | Brightens the n>=2 lensed disk images and narrows their bright band toward the inner edge, so the ring reads as a narrow emissive glow instead of an outline. It multiplies real lensed emission; no overlay is drawn. 0 keeps physical images (default). |
| `--disk-noise-mode` | enum | `single` | single,dual | single: one sheared noise field (default). dual: a second cross-faded layer on the same restart clock with its own radial band and drift, averaged by variance, so the pattern cannot wind into thin rings over a long run. Composes with disk-swirl and disk-shear. |
| `--disk-thickness-floor` | float | `0` | 0 to 2 | At grazing view angles gives the thin slab a finite path length and a density floor, so edge-on shots do not show hard-edged holes. 0 keeps the zero-thickness plane (default). |
| `--hardening` | float | `1` | 1 to 3 | Thermal colour temperature multiplier with inverse fourth-power dilution. 1 disables hardening. |
| `--doppler-shift` | float | `1` | 0 to 2 | Scales Doppler colour shift. At 1 the thermal spectrum uses the physical shift with Doppler on. Above 1 exaggerates the shift. |
| `--stars` | enum | `spectral` | off,spectral | Two seeded spectral star tiers sampled along the escaped trajectory; off skips star shading. |
| `--disk-detail` | enum | `filaments` | filaments,legacy | Differentially rotating orbital filaments; legacy restores isotropic detail. |
| `--star-density` | float | `1` | 0 to 3 | Multiplier on the number of background stars. |
| `--mass` | string | `auto` |  | auto draws 5..1e10 Msun logarithmically; off preserves legacy framing and speed; numeric pins mass from 5 to 1e11 Msun. Artistic observer-distance law. |
| `--lens-boost` | float | `1` | 1 to 2 | Artistic background-only deflection gain. 1 preserves GR; unpinned mass=auto uses 1.25. |
| `--ejecta` | enum | `on` | off,on,rich | Analytic jet knots and broad disk wind on the existing bent ray samples; off restores the previous jet. |
| `--ejecta-rate` | float | `1` | 0 to 4 | Outward wind animation rate; zero disables the added emission. |
| `--galaxy-object` | enum | `auto` | auto,m87,sgra,random,off | Artistic galaxy family: m87 elliptical or sgra barred spiral pins mass; auto and random vary seeded types each cycle; off hides the galaxy. |
| `--galaxy-type` | enum | `auto` | auto,spiral,flocculent,barred,lenticular,elliptical,irregular,ring,edge-on,interacting | Seeded artistic morphology, or pin one of nine families. Real object choice takes precedence. |
| `--sky-extras` | enum | `on` | off,on | Seeded distant galaxies, clusters and absorbing dust. Artistic sky, baked once per launch. |
| `--background-detail` | enum | `auto` | auto, off, low, rich | Detail of the interstellar background and far-off galaxies: off, low or rich. auto = low on weak GPUs, rich otherwise; the far-field layer also scales with the scene-quality tier so the light tier stays cheap. |
| `--galaxies` | float | `1` | 0 to 3 | Density of the far-off galaxies, galaxy groups and globular-like clusters in the background (0 turns them off). |
| `--nebulae` | float | `1` | 0 to 3 | Density of the distant nebula and star-forming regions in the far background. |
| `--nebula-kinds` | string | `(empty)` | ha, oiii, reflection, dark, cygnus | Interstellar background colour scheme: ha (H-alpha red), oiii (OIII teal), reflection (blue), dark (molecular), cygnus (magenta/cyan on violet). Empty = auto from the launch's decorrelation scheme. |
| `--debris` | enum | `auto` | auto, off, low, rich | Debris in the accretion ring: destroyed planetoids (rock chunks and glowing fragments), tidal streams from torn stars, whole disrupted systems and infalling gas filaments. off, low or rich. auto = off on weak GPUs, low otherwise, scaling with the scene-quality tier (the light tier stays cheap). |
| `--debris-infall-rate` | float | `1` | 0 to 3 | How strongly debris brightens (heats) as it spirals toward the ISCO; 0 = uniform brightness. |
| `--nebula-palette` | enum | `auto` | auto,cool,warm,mixed | Cloud emission colour family. auto selects a seeded family. |
| `--nebula` | string | `auto` |  | auto draws a seeded amount; off or 0 disables clouds; numeric 0..2 sets amount. Baked once per launch. |
| `--jet` | float | `1` | 0 to 2 | Multiplier on the polar jets. 0 turns them off. |
| `--jet-axis` | enum | `spin` | spin, disk | spin follows the black hole spin axis; disk follows the disk normal. |
| `--jet-opening` | float | `8` | 0 to 45 | Half-angle of the straight-ray conical jet approximation, with a minimum finite-width core. |
| `--jet-asymmetry` | float | `0.5` | 0 to 1 | Brightness difference between the positive and negative jet-axis poles; 0 is symmetric. This is an artistic pole bias, not observer-dependent relativistic beaming. |
| `--jet-beaming` | float | `0.5` | 0 to 1.5 | Doppler-beaming asymmetry of the twin jets: 0 = identical lobes, higher = the lobe pointing toward the camera brighter and the receding lobe dimmer. BOTH lobes are always drawn. |
| `--jet-precession` | float | `1` | 0 to 4 | Slow precession (wobble) of the jet axis around the disk normal: 0 = fixed axis, 1 = the default 5-degree wobble. |
| `--jet-width` | float | `1` | 0.3 to 3 | Multiplier on the collimation (width) of both jets. |
| `--jet-color` | enum | `auto` | auto, palette, blue, white, orange, cyan | Colour of the jets. auto: track the disk palette (default). palette: same. blue, white, orange, cyan: a fixed non-thermal colour, consistent across palettes. |
| `--quasar-glare` | float | `1` | 0 to 2 | Quasar-scene-only luminosity gain: disk-core and jet-base radiance rise steeply (about inverse-square) as the camera approaches, at a fixed exposure, so near shots saturate toward white while far shots keep the disk luminous and the jet visible. 0 = the pre-option look (default 1, maximum 2). The gain is rate-limited (a few percent per second) and ramps in over several seconds: no flashing or strobing. Every other scene is unaffected. |
| `--hot-sector` | float | `0.22` | 0 to 1 | Amplitude of the rotating bright sector in the stylized palette. |
| `--style` | enum | `classic` | classic, enhanced | classic: the original Black Hole look (default). enhanced: thermal disk material by default (an explicit palette wins), plus the director camera for flyby=auto, luminance tone map, disk hot spots and spiral wave, photon ring, bright star layer, jet precession and occlusion, jet duty 0.75 and burn-in drift. Options set explicitly always win. |
| `--jet-duty` | float | `1` | 0 to 1 | Fraction of the time the jets are on; they fade in and out over a slow cycle (about 3 minutes). 1 = always on (classic default; enhanced uses 0.75). |
| `--drift` | bool | `false` |  | Slowly drift the composition (about 8 percent of the frame over several minutes) and add occasional dim passages, so no bright region stays on the same pixels (enhanced default: on). |
| `--photon-ring` | float | `0` | 0 to 2 | Additional gain on integrated disk images after at least two plane crossings: gain = 1 + photon-ring + 0.25*images. Zero keeps physical images; no outline is drawn. Enhanced and thermal defaults remain 1. |
| `--bright-stars` | float | `1` | 0 to 2 | Brightness of a sparse layer of bright stars that makes the lensing easy to follow (default 1). |
| `--tonemap` | enum | `classic` | classic, luminance, aces, agx | classic: the original per-channel curve (default). luminance: compresses brightness and keeps the hue, so hot saturated regions stay colored with a pale core (enhanced default). aces: a film-like ACES shoulder, so the photon ring and the beamed approach keep their colour instead of clipping to a flat white cap. agx: an AgX-style filmic curve that rolls hot highlights off while desaturating them (needs the post chain; off by default). |
| `--disk-structure` | float | `0` | 0 to 2 | Strength of the orbiting hot spots and the spiral density wave in the disk. 0 = the original disk (default); enhanced uses 1. |
| `--hdr` | enum | `off` | off, on | on: render the scene into a half-float target and tone map at the end, so disk and ring values above 1.0 survive to the curve. A GPU without a renderable float target falls back to the off path. off: the original single-pass display transform (bit-identical). (`cinematic` preset) |
| `--bloom-mode` | enum | `legacy` | legacy, karis | legacy: the palette halo inside the scene shader (default). karis: a 6-level screen-space downsample/upsample chain fed by the linear buffer, with a luma-weighted Karis average on the first level so single bright pixels do not sparkle; the bloom option sets its strength. (`cinematic` preset) |
| `--auto-exposure-mode` | enum | `flight` | flight, histogram | flight: the camera iris that reads distance (default). histogram: read back a small level of the linear buffer one frame late, build a log-luminance histogram, and hold the median at a fixed key while the brightest 0.5 percent stays in range, smoothed over time. No readback happens when off. (`cinematic` preset) |
| `--grade` | float | `0` | 0 to 1 | Cinematic finish in the final pass only: a slight vignette plus deterministic per-frame film grain that is weaker in the blacks. 0 keeps the frame unchanged (default). (`cinematic` preset) |
| `--catalog-object` | enum | `auto` | auto, off | Catalog object a scene depicts when no preset is chosen. Auto picks a real object of the scene's type by the launch seed and uses its measured mass, spin, viewing angle and mass ratio for options left automatic; the telemetry names it. Off keeps the earlier random draws. |

### Seasonal palettes

With `--seasonal=auto`, the launch-day holiday is resolved once at startup.
When that holiday is active and no `palette` is set, each palette cycle uses
the active local holiday palette with a seeded 50% chance; the regular palette
sequence supplies the other cycles. When no holiday window is active, auto
stays in the configured sequence and the seasonal shader branches are omitted
from the compiled program. An explicitly set `palette` takes precedence over
auto. Seasonal cycling defaults to `off`. Pass a palette name to pin it
regardless of date. All names also work with `--palette`. Set
`NCZ_BLACKHOLE_DATE=YYYY-MM-DD` to use a fixed local date for a capture.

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

**Observer and wavelength caveat.** The thermal palette evaluates visible Planck radiance at the shifted colour temperature. The disk reference sets the shared display gain before tone mapping.
Frost maps a fixed artistic window from about 12,000 K at the inner disk to 6,500 K at the outer disk. Select it explicitly with `--palette=frost`, `NCZ_BLACKHOLE_COLORS=frost`, or `--preset=frost`.

## Physics

Use `--tidal=auto` for stylised tides based on black hole mass, environment
classification and representative body sizes and masses. Strong exaggerates
the response. With mass or the environment disabled, the scene uses legacy
tides. The sprite cap applies to fragments generated by the tidal model.

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--light-travel-time` | bool | `false` |  | Delay disk patterns along single-hole table rays in Schwarzschild coordinate time. |
| `--synchrotron` | bool | `false` |  | Single-hole optically thin radio flow with approximate absorption and EHT false colour. |
| `--temperature-profile` | enum | `page-thorne` | page-thorne,legacy | Schwarzschild zero-torque thin disk; legacy restores the radial power law. |
| `--flow` | enum | `disk` | disk, torus, riaf, spherical | disk: original plane emission. torus: vertically thick Gaussian flow. riaf: thicker, dimmer, flatter radial emission. spherical: radial inflow without disk-plane preference. Thick modes are procedural approximations. |
| `--flow-extent` | float | `0.5` | 0 to 1 | Scale height / radial thickness control for torus, riaf and spherical flows; ignored by disk. |
| `--spin` | float | `0` | 0 to 0.998 | Dimensionless spin sets the equatorial Kerr ISCO. With Kerr enabled it also changes the shadow and bending. Zero uses the Schwarzschild atlas. Left unset, a generic hole draws a seeded spin from its mass class (shown as drawn on the display); a catalog object uses its record (est). |
| `--spin-direction` | enum | `auto` | auto, prograde, retrograde | Prograde or retrograde disk rotation relative to the spin axis. Auto picks a seeded direction. This changes the disk Doppler shift, ISCO and camera orbit direction. |
| `--kerr` | enum | `auto` | off, auto, on | Auto uses Kerr for supported spinning thin-disk views on mid and strong GPU classes. On also allows weak GPUs. Off uses Schwarzschild bending and the spin-dependent disk edge. |
| `--rotation-speed` | float | `1` | 0 to 3 | Multiplier on the disk rotation rate. |
| `--precession` | float | `1` | 0 to 4 | Multiplier on the disk's slow precession (auto camera path only). |
| `--temperature` | float | `1` | 0.3 to 1.6 | Multiplier on the disk heat, which shifts colors toward the hot end. |
| `--disk-outer` | float | `12` | 6 to 80 | Outer radius of the accretion disk in Schwarzschild radii. Presets use large values for quasars. |
| `--images` | float | `0` | 0 to 3 | Schwarzschild higher-order image gain, 0 to 3: adds 0.25*images to the same integrated radiance after two plane crossings. Zero preserves all images. Single-hole light quality uses the same tables; approximate multi-hole light scenes cap this control at zero. |
| `--jet-length` | float | `22.2` | 5 to 250 | Length scale of the polar jets in Schwarzschild radii (brightness falls off exponentially). |
| `--torus` | enum | `auto` | off, auto, light, rich | Artistic clumpy dust in supermassive nuclei. Auto uses light on weak GPUs and rich otherwise. |
| `--torus-opening` | float | `-1` | -1 to 90 | Angular extent above and below the disk plane in degrees. Negative selects a seeded 30 to 60 degrees. Artistic. |
| `--torus-density` | float | `1` | 0 to 2 | Artistic extinction and scattering strength. Zero removes the torus. |
| `--clouds` | enum | `normal` | off, light, normal, rich | Artistic red, teal and mixed ionised clouds in supermassive nuclei. Bound cloud motion uses Schwarzschild test-particle orbits. |
| `--infall` | enum | `normal` | off, light, normal, rich | Seeded bodies in single-hole scenes. Test-particle orbits use Schwarzschild gravity. Appearance and population are artistic. Heating and tides are approximate. The weak tier defaults to light. Off disables the environment. |
| `--tidal` | enum | `off` | auto, off, strong | Auto scales tides with mass. Off restores legacy visuals. Strong multiplies tidal strain above onset and debris yield by 1.5. |
| `--debris-level` | enum | `auto` | auto, low, medium, high | Caps new tidal debris sprites at 8, 24 or 48. Auto uses the GPU tier cap. The GPU tier can lower any setting. |
| `--infall-rate` | float | `1` | 0 to 4 | Multiplier for randomized replacement arrivals. Zero disables replacements. |
| `--infall-classes` | string | `all` | all, stars, clouds, debris, comets, streams | Comma-separated classes. All uses the environment mix. |
| `--infall-time-scale` | float | `1` | 0 to 8 | Scales the compressed orbit clock. Zero stops the bodies. |
| `--infall-max` | int | `0` | 0 to 64 | Limits the number of orbiting and plunging bodies. Zero uses the tier and environment cap. |
| `--scale-bodies` | enum | `auto` | auto, off | Auto scales body sizes, brightness and tidal debris with the hole's mass: heavy holes show fine specks and thin long streams, light holes large clumpy bodies. Off keeps the legacy tier sizes exactly. |
| `--environment` | enum | `auto` | auto, stellar, intermediate, supermassive, off | Auto selects by black hole mass. Stellar adds a feeding companion. Intermediate models a globular cluster. Supermassive models a galactic nucleus. Distances and populations are artistically compressed. Off disables infall. |
| `--companion` | float | `0` | 0 to 1 | Strength of the blue supergiant companion and feeding stream. Stellar environments enable it by default. The star and stream follow the bent light rays and can be hidden by the disk or shadow. Artistic. |
| `--lensing` | bool | `true` |  | Disable gravitational ray deflection (debugging). Capture masks and artistic emission remain; this is not a flat-space physical scene. |

## Scene

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--scene` | enum | `random` | single, binary, merger, tidal-disruption, galaxy-zoom, three-body, quasar, random | random: pick a scene at launch and move on to another every scene-rotate seconds, skipping scenes this GPU cannot hold at a playable frame rate (default). single: one black hole. binary: two black holes orbiting each other, each with its own disk, inside a circumbinary ring, with gravitational-wave ripples. merger: a binary spirals in and merges; the two shadows become one that rings down, and the shared disk falls in to feed the remnant, with no flash because a vacuum merger emits no light (repeats). tidal-disruption: a star is torn apart on a close pass and its debris wraps into a new, flaring disk (repeats). galaxy-zoom: a dive from a whole spiral galaxy down to the black hole in its nucleus (repeats). three-body: three black holes chasing each other along a figure eight. quasar: a galaxy nucleus with one supermassive black hole, a luminous disk and twin jets seen about 34 degrees off the axis, both lobes visible back-to-back (continuous). All scenes are artistic. |
| `--scene-quality` | enum | `auto` | auto, light, rich | For binary, merger and three-body: light uses a thin-lens approximation; rich integrates the summed field. auto selects light on weak GPUs. Single, tidal-disruption and galaxy-zoom always use the single-hole integrator. |
| `--mass-ratio` | float | `0` | 0 to 1 | Mass of the lighter hole divided by the heavier one (binary and merger); 0 = random per launch or per merger. |
| `--separation` | float | `0` | 0 to 40 | Orbital separation in Schwarzschild radii of the heavier hole (binary, merger start, three-body size); 0 = scene default. |
| `--scene-cycle` | float | `0` | 0 to 3600 | Seconds per cycle of the repeating scenes (merger, tidal-disruption, galaxy-zoom); 0 = scene default (75, 110, 80). Values below 30 are raised to 30. |
| `--ripples` | float | `1` | 0 to 2 | Strength of the artistic gravitational-wave ripples (binary and merger). 0 turns them off. |
| `--scene-rotate` | float | `300` | 0 to 3600 | With scene random: seconds before the saver moves on to another scene; 0 = keep the first pick. A scene that cannot hold the frame rate on this GPU is dropped and remembered. |

## Camera

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--flight-aberration` | enum | `on` | off,on | Lorentz sightline transform and sky Doppler for the flight observer velocity. |
| `--periapsis` | float | `0` | 0 to 60 | Conic periapsis in Schwarzschild radii; 0 uses the plan. Flight floor is 3.4 rs. |
| `--orbit-e` | float | `0` | 0 to 5 | 0 uses the seeded conic; positive values override eccentricity. Flight uses powered conic tracking, not a geodesic. |
| `--flight-shot` | enum | `auto` | auto,dread,edge,wall,look-up,plunge,reveal,flyby | Pin a cinematic shot for capture or sequence all seven with auto. |
| `--flightplan` | string | `auto` |  | auto sequences the compiled mission-inspired library; a catalogue id pins a plan; off selects legacy paths. Mission eccentricities are not verified ephemerides. |
| `--flightcam` | enum | `on` | off,on | Integrated cinematic camera for single-hole auto/director paths. off preserves the legacy camera; explicit flyby values remain available. |
| `--plan-jitter` | float | `0.3` | 0 to 1 | How far each five-minute re-roll may wander from a pinned flight plan. The camera tilt follows the drawn disk plane within 12x this value in degrees, and the distance band may move by up to 60 percent, so an encounter keeps its character while every pass is a different shot. 0 reproduces a plan exactly (use it for tests and stills). |
| `--adapt` | bool | `false` |  | Meter 16 points on the finished frame twice per second. Captures use scene time. Gain approaches middle grey over two seconds. |
| `--shutter` | float | `0` | 0 to 360 | Screen-space motion blur in degrees of a frame, when temporal AA is active. 0 disables blur. |
| `--framing` | enum | `close` | close,legacy | close holds the default single-hole camera near ten degrees elevation with a large shadow; legacy retains the random path. |
| `--flyby` | enum | `auto` | auto, orbit, slow-orbit, equatorial, polar, plunge, slingshot, drift, sweep, random, director, legacy, probe | auto: the original per-launch path for the single hole in the classic style; the director for the scenes and the enhanced style (the galaxy zoom keeps its own camera). director: seeded observation chapters (establish, approach, reveal as the camera rises out of the disk plane, dwell, withdraw), never cutting, no roll. legacy: always the original per-launch random zoom-whirl or hyperbolic path with a tilted, precessing disk. orbit and slow-orbit: circular. equatorial: fly past along the disk plane. polar: over the poles. plunge: dive toward the horizon and out. slingshot: swoop in close on a hyperbolic arc and leave. drift: very slow wandering. sweep: hold the azimuth and distance and sweep the inclination from near-equatorial to near-face-on and back, one full cycle per duration (sweep-range, sweep-phase). random: pick one per cycle. probe: a probe encounter on a hyperbolic trajectory past the hole (periapsis 10-22 r_s) with an auto-iris that smooths the exposure across the pass. |
| `--lens` | float | `0` | 0 to 6 | Zoom factor of the view: vertical field of view is about 2 atan(1/lens) (1 = 90 degrees, immersive; 2.5 to 3.5 = a compressed, telephoto look from farther away). 0 = the per-launch value (0.82 to 1.15). |
| `--frame-x` | float | `0` | -1 to 1 | Shifts the composition sideways (negative puts the hole right of center). Camera tracking clamps the projected hole to 12% of the smaller frame dimension from center; large offsets saturate at that margin. |
| `--frame-y` | float | `0` | -1 to 1 | Shifts the composition vertically (positive puts the hole lower). Camera tracking clamps the projected hole to 12% of the smaller frame dimension from center; large offsets saturate at that margin. |
| `--speed` | float | `1` | 0.1 to 4 | Time scale of the whole animation (camera, disk rotation, palette drift). |
| `--distance-min` | float | `0` | 0 to 60 | Closest camera distance in units of the Schwarzschild radius; 0 = per-path default. Values below 3.2 are raised to 3.2 so the camera never crosses the horizon. |
| `--distance-max` | float | `0` | 0 to 120 | Farthest camera distance; 0 = per-path default. |
| `--inclination` | float | `-1` | -1 to 90 | Elevation of the view above the disk plane in degrees; -1 = automatic. This is the camera option: overrides the vertical camera paths (flyby=auto, legacy, director). See disk-inclination for the handoff geometry control that changes the disk itself. |
| `--duration` | float | `0` | 0 to 3600 | Seconds per flyby before it restarts with a new variation (with a short fade); 0 = the path's natural length. |
| `--sweep-range` | float | `60` | 0 to 90 | Half-amplitude of the inclination sweep (flyby=sweep): the camera moves between the base inclination minus this and plus this. 0 holds the camera at the base inclination. |
| `--sweep-phase` | float | `0` | 0 to 360 | Starting phase of the inclination sweep (flyby=sweep): 0 starts at the base inclination moving toward face-on. Only the sweep direction still comes from the seed. |
`flyby=sweep` is a continuous inclination sweep: the camera holds its azimuth and distance and moves only in inclination, from the base inclination minus `sweep-range` to plus it and back, one full cycle per `duration` (0 = the path's natural length of 60 s). The base inclination is the per-launch draw the other flyby paths use (a few degrees to about 45 degrees above the disk plane, raised to at least 40 degrees for the sweep), so `sweep-range` 60 spans about 0 to 90 degrees of view over a cycle. The motion is a cosine — zero speed at both reversals, no jump — and the sign (which end it starts from) comes from the seed, so a given seed traces the same angles every launch. `disk-inclination=auto` (the default) makes the disk follow the camera exactly as it does for every other path; pin `disk-inclination` (and optionally `disk-position-angle`) and the camera sweeps around a fixed disk instead: the same system seen from many angles, which is the scientifically interesting case. `distance-min`, `distance-max`, `speed`, `duration`, `frame-x` and `frame-y` apply as for the other paths. |

## Geometry

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--disk-inclination` | float | `-1` | -1 to 90 | Observer inclination from the disk normal: 0 views the disk face-on as a round ring, 90 edge-on as a thin line, and in between the lensed far side of the disk arches over the shadow. Negative uses the automatic geometry. In Kerr mode this angle sets the sightline to the equatorial disk and spin axis. |
| `--disk-position-angle` | float | `-1` | -1 to 360 | Position angle of the image on the sky, measured east from north (up on the screen): rotates the disk, its lensed images and its lensed far side about the shadow. Negative = automatic: the per-launch value follows the camera azimuth. |
| `--disk-tilt` | float | `-1` | -1 to 90 | Geometric tilt of one flat disk relative to the spin axis; use an explicit value for a misaligned disk. The selected jet axis controls the jet. Tilted disks use the Schwarzschild path. 0 = coplanar, 90 = the disk contains the spin axis. Negative = automatic: a small seeded tilt slowly precesses. |
| `--spin-axis-inclination` | float | `-1` | -1 to 180 | Inclination of the spin axis to the line of sight, in degrees: 0 points the axis (and so the jets) at the viewer, 90 puts it in the plane of the sky, 180 points it away. Negative = automatic: the spin axis is drawn uniformly on the sphere once per launch, as before. |
| `--spin-axis-position-angle` | float | `-1` | -1 to 360 | Position angle of the spin axis on the sky, measured east from north (up on the screen). It sets which way the projected spin axis points where the axis is visible. It orients the jets and, with Kerr enabled, the frame-dragged shadow. Negative = automatic: the per-launch value follows the drawn spin axis. |

## Capture

What auto does, precisely: the host reads the angles off the camera path for the frame it is drawing — the camera elevation above the disk plane becomes the disk inclination and the camera azimuth becomes the position angle. A pinned value supplies the preferred viewing direction. The tracking safety correction can pan that view or re-aim it when the subject would otherwise leave the frame; the disk and spin-axis vectors themselves are unchanged.

Interaction with `--inclination`: `--inclination` is the older *camera* option that overrides the vertical camera paths. `--disk-inclination` is the *geometry* control and changes the disk and its lensed image without moving the camera path. Set `--disk-inclination` for a reproducible handoff; leave `--inclination` for the classic camera framing.

The camera tracks the lensing subject after each path has chosen its pose. In single-hole scenes this is the origin; in binary, merger, and three-body scenes it is the mass-weighted centroid. The aim pan keeps every shadow inside the 12% centre box when their projected intervals overlap; when they do not, it gives the primary priority. `--distance-min`, `--distance-max`, `--inclination`, and `--lens` are resolved before this correction. `--frame-x` and `--frame-y` still shift the composition, but large offsets saturate at the tracking margin. The pan leaves camera distance, disk geometry, and spin geometry unchanged.

The 12% box and the 3%–40% apparent-shadow-radius target cannot both be met in every existing scene by an aim pan. The wide opening of `galaxy-zoom` makes its nucleus smaller than 3%; some binary, merger, and three-body frames place their shadows too far apart to fit the same box, or make a low-mass companion smaller than 3%. These compositions need a separate scene-scale decision; the tracking correction does not resize their shadows or suppress their zoom.

Interaction with `--beaming`: none. Beaming is a brightness asymmetry and is unaffected by any of these; see `--beaming` and the `thermal` palette.

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--capture` | string | `(empty)` |  | Capture-quality mode: write 16-bit PNG frames and exit. A literal filename or one %d or %0Nd conversion (width up to 9) is accepted; %% writes a percent sign. Empty = normal screensaver. |
| `--capture-at` | float | `0` | 0 to 36000 | Scene time of the first captured frame (the animation clock is driven by the capture, not the wall clock). |
| `--capture-frames` | int | `1` | 1 to 100000 | Number of frames to capture. |
| `--capture-fps` | float | `30` | 0.001 to 240 | Scene-time step between captured frames is 1 / capture-fps. |
| `--capture-size` | string | `3840x2160` |  | Output size WIDTHxHEIGHT, each dimension 16 to 32768 and within the GPU limit, rendered natively. Invalid dimensions fail. |
| `--capture-supersample` | int | `3` | 1 to 8 | N: each frame averages N x N jittered sub-pixel passes. |
| `--capture-steps` | int | `700` | 80 to 4000 | Ray-step budget per pixel in capture mode (the screensaver adapts between 80 and 260). |

## System

| Option | Type | Default | Range / choices | Description |
|---|---|---|---|---|
| `--taa` | enum | `auto` | auto,on,off | One history buffer with image-motion reprojection and YCoCg variance clipping. auto enables on mid/weak GPUs. Captures bypass it. |
| `--screen-role` | enum | `scene` | scene,data | scene: render the black hole scene (default). data: draw a live data panel for the object the scene screen shows, a cheap 2D sheet that never ray marches. Set by the launcher on every screen but the one rendering the scene. Command line or environment only; the role is read before the config file. |
| `--session` | string | `(empty)` |  | Names the pair of processes that share one scene. A scene process with a session id writes its resolved state (object, seed, mass, spin, view angle, shot, rates) to a small file about once a second; a data process with the same id reads it. 1 to 48 characters of A-Z a-z 0-9 _ . - ; empty = no sharing. |
| `--fact-layout` | enum | `single` | single,dual | single: this screen carries the short rotating facts, tied to the shot on screen. dual: a second screen shows the full data panel, so this screen keeps only the object caption. The launcher sets dual on the scene screen when it starts data panels. |
| `--data-fps` | int | `15` | 1 to 60 | Redraws per second of the data panel (screen-role=data). The panel is cheap; a low rate keeps the GPU near idle. |
| `--adaptive` | bool | `true` |  | Measure frame times and lower the ray-step budget when frames miss the display refresh, with hysteresis (only when quality is auto). Resolution is controlled by the shared render-scale options. |
| `--quality` | enum | `auto` | auto, low, medium, high, ultra | Ray-march step budget tier. auto picks by GPU and adapts to frame time. |
| `--seed` | int | `0` | 0 to 4294967295 | Fixes the per-launch randomness so a run can be reproduced; 0 = random. |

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

The line clouds use red H-alpha, teal [O III] and mixed display colours.
Compact eccentric orbits move faster near the disk. Larger, slower clouds
brighten near the polar ends of their inclined orbits. Some clouds follow
finite inflowing or outgoing tracks and fade before replacement. The shared g factor
shifts brightness and line colour. Disk distance and latitude set the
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
compression. Cloud emission colours, heating and tidal tails are illustrative.

One animation second advances 24 rs/c of coordinate time, before applying
the user speed and infall time multiplier. Circular periods at 15, 24 and
46 rs are about 22, 44 and 116 animation seconds. Replacement arrivals are
exponentially spaced with a mean of one attempt per animation second
times the spawn-rate multiplier. An arrival fills a vacant slot. Randomize
changes density and class weights using named seed streams when those
settings are unpinned.

## EHT beam

The EHT palette uses false colour. The telescope blur is OFF by default for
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

The single-hole disk uses the local Schwarzschild circular speed and the actual future-directed photon direction. The Doppler colour controls retain their palette effects; they do not change the orbital velocity or the shared bolometric transport. Single-hole jets use the same atlas path and shared bolometric transport as the disk (model below). Optional multi-object scene jets remain straight-ray artistic cones, not magnetohydrodynamic flows.

## Physics uniforms

| Uniform | Purpose |
|---|---|
| `u_thermal` | Visible Planck radiance lookup for thermal. |
| `u_thermal_exposure` | Scene-wide gain from the unshifted disk reference. |
| `u_hardening` | Colour temperature multiplier, floored at 1. |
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
so spectral colour mapping does not add a second intensity law.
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
compatible. `nebula-palette=auto|cool|warm|mixed` selects emission colours.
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

PASS 7 rendering notes: `ejecta=on|rich` launches sparse clumps on finite,
constant-deceleration outflow segments; their velocity drives their own Doppler
transport. These artistically compressed segments fade before turnaround and
are not GR particle trajectories. `ejecta=off` preserves the PASS 6 frame.

Galaxy zoom uses two deterministic, mipmapped 2048-square clipmaps, the inner
one covering 1/32 of the outer width. Their overlap fades continuously by
footprint and distance from the inner boundary. Sgr A* adds eight resolved
circular stellar orbits with Kepler radius-dependent angular speeds and a
ring-like nuclear flow. The lengths, periods and stellar sizes are illustrative;
these are not measured S2 orbital elements or a GRMHD simulation. M87 adds a
one-sided large-scale jet to its spheroidal/globular halo bake, transitioning
to the existing relativistic jet in the closing view. The large-scale jet is
an artistic projection, not an independently fitted three-dimensional jet.

The second clipmap uses about 21.3 MiB including mipmaps. Runtime sampling adds
one filtered texture fetch and replaces the former analytic nuclear Gaussian;
there are no additional ray steps or per-pixel particle/star loops. The Sgr A*
clipmap coordinates rotate for its stellar orbits. Mali's 10% timing limit still
requires measurement on Mali hardware.
