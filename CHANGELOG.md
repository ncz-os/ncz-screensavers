# Changelog

Release history of `ncz-screensavers` (engine, launcher and lock-hosted feed).
The Debian changelog in `debian/changelog` carries the same entries in package
form, plus every release before 0.8.10.

## Black Hole 0.1.11 (macOS and Windows installers, Linux package) / ncz-screensavers 0.8.30 (2026-12-18)

- During a flight encounter the disk is drawn in the camera's frame in every
  style. The classic style kept the seeded spin axis, so the lensed disk
  could show flat and edge-on while the enhanced style showed it correctly.
- Scene rotation keeps going when the GPU allows only two scenes: the two now
  alternate instead of rotation stopping after the first pick.
- macOS: the saver keeps its renderer when a scene rotation restarts it in
  place (the relay file is reopened instead of recreated).

## Black Hole 0.1.10 (macOS and Windows installers, Linux package) / ncz-screensavers 0.8.29 (2026-12-13)

- With two or more screens, one screen draws the black hole and the others show
  a live data screen about the same object: its name and type, the system and
  companion star, where it is and how long its light takes to reach Earth,
  distance, mass, spin and viewing angle with how each was established, live
  telemetry and a scrolling description. During a flight encounter it also
  states the camera's trajectory: the Kepler hyperbola's eccentricity and
  closest approach, the speeds and the bend of the path. The whole sheet
  drifts slowly so no text stays on the same pixels. On macOS the second
  display shows it by default; set `NCZ_BH_SECOND_SCREEN=mirror` to mirror the
  scene instead. New options `screen-role`, `session`, `data-fps`; see
  `docs/BLACKHOLE-DATA-SCREEN.md`.
- One fact engine for single and dual displays (new `fact-layout` option);
  seeded no-repeat, shot-aware scheduler, confidence-tagged values on the data
  screen.
- The top-left readout labels a flight as `traj <plan>` with its eccentricity
  and closest approach instead of the plan name alone.
- Linux: the data screen is in the `ncz-screensavers` 0.8.29 package; the
  launcher shows it on the second output.

## Black Hole 0.1.9 (macOS and Windows installers, Linux package) / ncz-screensavers 0.8.28 (2026-12-13)

- macOS: the screen saver now draws inside the saver itself, through a frame
  relay, so it no longer renders black on the lock and idle screens. It stops
  its helper processes when it is dismissed.
- One engine for Linux, macOS and Windows: the same shader, options, presets
  and catalog build every platform's package, so a scene looks the same
  everywhere. The default scene is random, picked from the catalog, and the
  opening shot lasts 12 to 20 seconds.
- Windows: the installer comes in two flavors, `NCZ-BlackHole-Setup` (machine
  wide, needs admin) and `NCZ-BlackHole-UserSetup` (current user only, no
  admin). The screen saver starts one engine per monitor and shows up in
  Screen Saver Settings as "NCZ Black Hole". Uninstall removes only the files
  the installer wrote.
- Capture runs (`--capture`) no longer read or change the remembered scene
  list, so a capture depends only on its seed.
- The catalog grows to 193 objects (Gaia DR4 dormant black holes including
  BH27, BlackCAT and merged WATCHDOG and XRBCat candidates), with companion
  star classes, orbital periods and confidence labels. Companion stars render
  by class with limb darkening, granulation and a corona.
- Seeded fast-spinning single holes on mid and strong GPUs are shown ray-traced
  (Kerr) with the flattened shadow. Spin and color variety, a physical color
  mode and new palettes.
- Linux: the screen saver is updated by this package alone; engine, shader,
  schema, presets and catalog all come from the deb. The optional probe
  flight-plan script and its (disabled by default) rotation timer ship in the
  package.
- Known limits: the macOS and Windows installers are not code-signed or
  notarized (the macOS package is ad-hoc signed, so Gatekeeper asks once). The
  macOS saver shows the same picture on every display and does not rotate
  scenes while it runs; Windows keeps its first scene until restart. On Intel
  Iris Xe and similar GPUs the first start on Windows can take several minutes
  while the driver compiles the shader.

## Black Hole 0.1.8 (macOS and Windows installers) / ncz-screensavers 0.8.26 (2026-12-08)

- Black Hole: each launch shows a real object from the catalog, picked at
  random. Its measured mass, spin, viewing angle, accretion state and jets set
  the scene wherever the option is left on automatic: quiet nuclei such as
  Sagittarius A* get a hot, faint flow instead of a bright disk, dormant black
  holes have no disk, and jets appear only where one is observed. `catalog-
  object=off` keeps the procedural scenes.
- Black Hole: a marquee along the bottom names the object and scrolls everything
  the catalog records about it: description, type, host, distance and how it was
  measured, mass with its range, method and confidence, spin, inclination,
  science notes and sources.
- Black Hole: time compression: the telemetry shows how much physical time the
  disk motion has covered and how much faster or slower than real time the scene
  runs, from the object's mass.
- Black Hole: masses come from the published value, or are drawn inside the
  published range; where the catalog has no mass, a value for the object's class
  is used and labeled illustrative. Large numbers use K, M, B and T.
- Black Hole: runtime shader specialization is on by default (`NCZ_BH_SPEC=0`
  turns it off). Drivers without parallel shader compile, such as Mali, bake
  once at start (`NCZ_BH_SPEC_SYNC=0` turns that off).
- Black Hole: laptops with NVIDIA hybrid graphics render on the NVIDIA GPU on
  Linux (`NCZ_GPU=integrated` keeps the integrated one); the Windows build asks
  for the discrete GPU.
- Black Hole: catalog: Phoenix A is named; the TON 618 preset is marked disputed
  like its catalog row.
- Black Hole: the result of each scene's shader specialization is saved, so
  later runs of that scene skip the observation window. The first time a scene
  runs on a GPU, a short "optimizing" screen explains the wait.
- Black Hole: in the tidal-disruption scene the star reaches its closest
  approach about 5 seconds in, already in frame, instead of crossing empty sky
  first.
- Black Hole: macOS: a very heavy frame no longer keeps the GPU busy back to
  back, which could make the whole display look frozen.
- Known issue: on Intel Iris Xe and similar mobile GPUs, mainly on Windows, the
  first start can take several minutes while the driver compiles the ray tracer
  (about 6 minutes measured on a Surface with Iris Xe). The screen shows a
  "first run" message meanwhile. The driver saves the result, so later starts
  take seconds.

## Black Hole 0.1.7 (macOS and Windows installers) / ncz-screensavers 0.8.25 (2026-12-08)

- Black Hole: optional runtime shader specialization, `NCZ_BH_SPEC=1`, off by
  default. After a short observation window the engine bakes the values that do
  not change into the shader, checks the result against the generic shader with
  a speed trial, and keeps it only if it is at least 15 percent faster. Measured
  on Linux and macOS: the tidal-disruption scene went from 83 to 23 ms per frame
  on an Intel iGPU and from 109 to 25 ms on an Apple GPU. Software renderers
  always run the generic shader. Drivers without parallel shader compile can opt
  in with `NCZ_BH_SPEC_SYNC=1`. Windows (Direct3D 11 through ANGLE) measured
  181 to 52 ms per frame on one Intel Iris Xe laptop, after a first-launch
  shader compile that can take minutes.
- Black Hole: the plunge flyby starts mid-dive instead of at rest.
- Black Hole: quasar jets sweep with the observed precession cone.
- Black Hole: telemetry gives mass, horizon size and light-crossing time in
  plain units; the render readout shows only the GPU name.
- Black Hole: the telemetry corners no longer run into the project link on
  portrait displays.
- Black Hole: scenes rotate under the lock feed.
- Black Hole: Linux platform and performance fixes (relaunch environment, GL
  state restore, TAA history, frame governor, noise and sky caches).

## Black Hole 0.1.5 (macOS and Windows installers)

- First public installers: `NCZ-BlackHole-0.1.5.dmg` (app, settings app, screen saver) and
  `NCZ-BlackHole-Setup-0.1.5.exe`. Builds are not notarized or code-signed; see docs/BLACKHOLE-INSTALL.md.
- Default scene is `random`, rotating every 5 minutes; scenes the GPU cannot hold are dropped and remembered.
- macOS: the saver is dismissed by input polling; the Dock and menu bar hide in fullscreen; one engine per display.
- Render scale starts from a 1080p pixel budget on large panels.
- Settings read presets from flat or grouped folders.
- Known issues with measurements: docs/KNOWN-ISSUES.md.

## Unreleased

- Black Hole: the EHT telescope blur is off by default for Sagittarius A* and
  M87* (both presets now ship `eht-beam=0`, keeping their palette and physics
  values). A new `eht-look` on/off toggle in the Look group turns the 20 µas
  Event Horizon Telescope look back on, from the Linux/Singularity settings
  pane, the Windows settings app and the Mac saver; the advanced `eht-beam`
  value still wins when set. Scenes without a known mass and distance keep the
  sharp image. It shows as a checkbox beside the palette controls in the
  Windows Settings dialog (the widget sits on the same option row as every
  other Look entry and the file it saves to is shown in the Settings dialog;
  the value round-trips through that file on save and reload) and in the
  Linux pane's Look section. The repo has no macOS settings UI; the Mac saver
  runs the same engine, which reads the option from the same config file.

- Black Hole starts at native resolution, capped at 1080p on Mali and on Intel
  above 1440 lines, instead of starting at half resolution on a weak GPU class.
  The render-scale controller still steps down only when frames miss the 40 ms
  target. Every other shader screensaver keeps its current default.

- Add Screensaver and Wallpaper quick settings tiles, visible by default. The
  Screensaver tile opens the plugin's settings page; the Wallpaper tile opens a
  self-contained detail page that shows the current picture and offers a
  "Choose picture" button that writes the chosen file to the desktop wallpaper
  setting (`dev.sinty.desktop` `background-picture-uri`), disabled when the
  desktop schema or key is missing. Both can be hidden or reordered in the
  Quick Settings editor.

- Add opt-in mass-dependent tidal stretching, capture and debris in Black Hole.
  Use `--tidal=auto` or `--tidal=strong` to enable the model.
- Add six named Black Hole objects with sourced estimates and optional captions.

- Add a CPU-baked Kerr shadow and thin-disk lensing for spinning single black holes.
  The new `--kerr=off|auto|on` option (default `auto`) ray-traces the shadow and
  disk crossings on mid- and strong-class GPUs when the orbit is stable and the
  thin disk is unpopulated; `on` forces it even on weak-class GPUs, `off` keeps
  the Schwarzschild image. **INTENDED look change:** the `kerr` preset now shows
  the spin-displaced Kerr shadow with the approaching disk half Doppler-brightened
  at flyby inclinations. The bake is load-independent: captures and tests run
  without a wall-clock budget, the interactive budget is calibrated from measured
  row timing (a four-second floor, capped at sixteen so load cannot extend it
  without bound), dismissal cancels the bake at the next row boundary, and two
  failed bakes fall back to the Schwarzschild image for the launch.

Default Black Hole scenes now have nearly aligned disks and jets. Pinned equatorial plans may be exactly aligned because plan jitter no longer imposes a minimum tilt.

- **INTENDED look change.** With infall enabled, every supermassive single-hole
  run adds a dusty torus, ionised line clouds and a nuclear star cluster. This
  affects about half of auto-mass launches. Use `--environment=off` to disable
  the environment or `--torus=off --clouds=off` to keep the cluster without dust
  or line clouds.

- Add the Black Hole lilac palette, eleven holiday palettes, and seeded seasonal cycling.
- Add the Black Hole frost palette and preset and an artistic disk streaks option.
- Add the Black Hole ember palette and preset with a warm blackbody ramp and reduced relativistic transport.
- Add seeded mass-dependent infall, rename the thermal palette and add an EHT telescope beam.
  Single-hole presets default to normal infall, with exceptions such as the EHT presets.
  The stellar environment suppresses the torus and nebula by default and preserves explicit settings.
- Normalize faithful disk exposure with an unshifted, spin-aware reference annulus.
- Correct Black Hole preset descriptions, option groups and uniform documentation.
- Check disk beaming and Planck transport in software-rendered frames.
- Floor spectral hardening at one in the renderer and shader.
- Verify light-travel delay moves primary and secondary disk hot spots.
- Check the radio shader’s emissivity and absorption across optical depths.
- Wrap turbulence shear phases on the CPU to retain precision at long scene times.
- Read exposure from one clipped 4×4 sample and meter captures on scene time.
- Guard telemetry readbacks, clear failed observer results and clamp LUT texture edges.
- Skip the thermal bake and shader branch when no active palette uses faithful.
- Give ring-position tests tolerance above the measured atlas error.

- A1. Corrected Black Hole option descriptions, preset accuracy labels and geometry readouts.
- A2. Spin sets the disk ISCO with a Schwarzschild horizon floor and a circular shadow.
- A3. Added CPU checks for the capture boundary, ISCO, beaming and zero-spin defaults.
- A4. The thermal palette now uses visible Planck radiance. Unshifted colours change because the old colour ramp was artistic.
- A5. Added optional light-travel delay for disk patterns on single-hole trajectories.
- A6. Added thermal hardening and a false-colour radio flow with approximate absorption.
- A7. Added turbulence shear and documented the flat-disk geometry limit.
- A8. Identified thin-lens and summed-field approximations in multi-hole preset descriptions.
- A9. Added a temporal-AA shutter and optional metered exposure adaptation.
- A10. Documented the absence of polarized emission and transport.
- A11. Measured single-hole shadow and ring-position errors across tier budgets.
- A12. Added a physics status table with CPU measurements and rendering costs.
- B. Fixed telemetry pixel-pack handling, framebuffer selection, contrast sampling and long clock gaps.

## 0.8.23 (2026-11-23)

- Black Hole: supermassive environment (dusty torus, line clouds, nuclear star
  cluster), seeded automatic disk tilt capped at 15 degrees, seeded infall
  bodies with mass-aware environments, and an EHT-style beam.
- Black Hole: ember and frost palettes; Kerr shadow with a load-independent
  bake, cancel and ring state; mass-dependent tidal disruption and debris.
- Idle-aware Black Hole console saver daemon.
- Fixed stale test expectations on master (exposure, xshadertoy sync,
  magmasimplex options).

## 0.8.22 (2026-11-18)

- Lock-hosted saver: fixed the picture showing one magnified corner (the black
  hole off in a corner, one telemetry block) when the GPU got warm. The thermal
  resize recreated the feed's off-screen buffer without updating the hack's
  window size, so the hack kept drawing at the old size.

## 0.8.21 (2026-11-17)

* Platform GPU class: a SoC GPU such as the Sky1 Mali-G720 is no longer classed weak only because the GPU topology calls it integrated; the class follows the measured cache, then the renderer table, then the SoC hint. The lock-screen saver is no longer capped to 15 fps at half resolution on Sky1 before the calibration has run. The large-display render cap for integrated GPUs follows the same rule.

## 0.8.20 (2026-11-14)

* Black Hole: four-corner telemetry overlay on by default; Settings toggle can turn it off; composition envelope keeps the singularity centred in the random look (quasar stays in). Release branch content missing from the Oct 29 0.8.19 packages is now packaged.

## Unreleased

* ncz-console-saver: fix the evdev busy-loop on removed input devices (drop
  fds on POLLERR/POLLHUP/POLLNVAL or ENODEV/EBADF, hotplug rescan, spin
  backstop) and wire in the verified-free-VT selection (utmp + TIOCSCTTY
  probe, immediate failover, automatic re-arm with doubling back-off).

* Black Hole: `flyby=sweep`, a continuous inclination sweep (Black Hole spec
  item 11). The camera holds its azimuth and distance and sweeps the viewing
  inclination from near-equatorial to near-face-on and back, one full cycle
  per `duration`, cosine-eased (zero speed at the reversal, no jump) and
  deterministic for a given seed. Two new options: `sweep-range` (0 to 90,
  default 60, the half-amplitude in degrees) and `sweep-phase` (0 to 360,
  default 0, the starting phase). `distance-min`, `distance-max`, `speed`,
  `duration`, `frame-x` and `frame-y` apply as for the other paths.
  `flyby=random` re-rolls among the seven motion paths as before; the sweep
  is a distinct, opt-in path, not part of the random pool. With
  `disk-inclination=auto` the disk follows the camera as it always has; pin
  `disk-inclination` to sweep the camera around a fixed disk instead. New
  preset `sweep` (faithful palette, sweep-range 75, duration 60).
## render-scale controller (unreleased, feat/render-continuous-scale-20261029)

`--render-scale-mode=auto` now moves the render scale continuously instead of
walking the 1.0/0.75/0.5/0.35 ladder.

* Every presented frame feeds its measured frame time into an EMA (alpha 0.25)
  and the scale steps towards the 40 ms pacer target, only outside the
  [0.85, 1.10] dead band (2 slow samples to shrink, 30 fast samples to grow).
* Step size `sqrt(target / frame_time)` (the render target is scale^2 pixels),
  quantised onto the 1/32 grid; a single shrink is capped at 1/8 and a single
  grow at 1/32, and the render target is reallocated at most once per 30
  frames.
* The scale never goes above the configured `--render-scale` and never below
  11/32; `--max-render-height` is applied after the scale, unchanged.
* New unit test `tests/test_render_scale.c` (meson `render_scale_controller`);
  design note in `docs/RENDER-SCALE-CONTINUOUS.md`.

## 0.8.16 - 2026-10-14

Tag `v0.8.16`. Package `ncz-screensavers 0.8.16` (amd64, arm64); settings
plugin `ncz-screensavers-plugin 0.3.23`.

* The saver behind the lock runs at 30 fps and full resolution by default
  (display refresh cap; 15 fps on battery; 15 fps at half resolution on a weak
  GPU). Settings: Frame rate and Render resolution on the Screensaver and Lock
  page (keys `lock-fps`, `lock-render-divisor`).
* The CPU no longer touches pixels: GPU flip/scale/swizzle into reused shared
  buffers (3072x1920 on AMD: 39 ms CPU per frame at about 10 fps before, 2 ms
  at 30 fps now).
* The unlock prompt suspends the saver (no rendering) and it continues from the
  same frame when the prompt is dismissed.
* `NCZ_FEED_RENDER_DRIVER` / `NCZ_FEED_RENDER_NODE` pin the saver's GPU;
  `NCZ_SAVER_AUTO_FPS` lowers Auto on hot-running hardware.
* Thermal warm band 15 fps (was 10); the feed logs its frame cadence and the
  renderer its cost per frame.

## 0.8.15 - 2026-10-13

Tag `v0.8.15`. Package `ncz-screensavers 0.8.15` (amd64, arm64); the settings
plugin stays `ncz-screensavers-plugin 0.3.21`.

* `ncz-screensaver-idled` honours the Singularity "Lock on Suspend" setting
  and leaves the lock before sleep to a shell that does it itself, so resume
  shows one lock screen.

## 0.8.14 - 2026-10-13

Tag `v0.8.14`. Package `ncz-screensavers 0.8.14` (amd64, arm64); the settings
plugin shipped alongside stays `ncz-screensavers-plugin 0.3.21`.

* Savers that draw their final pass to the window (Cubestorm, Noof and the
  other classics with post-processing, Magmasimplex) render behind the lock
  instead of showing a black screen.
* Magmasimplex renders on Arm Mali (Sky1).

* Lock-hosted saver: no timer freeze by default. The new default freeze mode
  `prompt` keeps the saver animating for as long as nobody touches the
  machine; it freezes on a frame only when input raises the unlock prompt (the
  lock client freezes it and draws the prompt over that frame). Before this,
  the idle saver stopped on a frame 15 seconds after it started on every
  system, because on NCZ-OS the idle saver is hosted by the lock.
* `NCZ_SAVER_FREEZE=always` keeps the old intro-then-freeze behaviour as an
  opt-in; `auto` does that on Apple T2 Macs only; an unknown value means
  `prompt`. `--print-policy` now reports `freeze=prompt`.
* The thermal governor is unchanged and remains the protection for a saver
  that animates indefinitely.

## 0.8.12 - 2026-10-12 (shipped in NCZ-OS 26.10 Preview 1)

Tag `v0.8.12`. Package `ncz-screensavers 0.8.12` (amd64, arm64); the settings
plugin shipped alongside is `ncz-screensavers-plugin 0.3.20`.

* Lock-hosted saver (`ncz-screensaver-feed`) runs cool by default. While the
  session is locked the saver renders a short intro at a capped 8 fps and half
  render resolution, then freezes after 15 seconds and hands the lock its last
  frame to keep. The freeze applies on every system.
* The freeze is negotiated: the feed sends HOLD only to a lock that announces
  HOLD support. Against an older lock it keeps the low frame rate and never
  sends HOLD, so it degrades quietly instead of faulting.
* Thermal governor: rendering pauses when a thermal sensor approaches about
  85 C and resumes once it cools. Battery-powered systems use a lower frame
  rate.
* Off-screen renderer: a GBM EGL platform fallback lets the lock-hosted saver
  animate on GPUs whose drivers lack the surfaceless platform (Arm Mali
  proprietary driver). Mesa drivers keep the surfaceless path.
* Hardening of the off-screen renderer after review: explicit thermal failure
  paths, overflow-checked readback sizes, allocate-before-free on resize and a
  GBM teardown invariant.
* `ncz-screensaver-feed --print-policy` prints the compiled-in policy
  (`lock_fps=8 render_div=2 freeze=always freeze_after_s=15` plus the battery
  frame rate) so an installed system can be verified.
* Catalog: 74 screensavers (Black Hole, 30 hyprsaver shaders, 30 xshadertoy
  shaders, 11 classics, Fractasia, Magmasimplex). Each has a minimum GPU class
  (weak, mid, strong) in `assets/screensaver-chooser/tiers.tsv`, measured with
  `tools/measure-tiers.py`; the launcher uses it to pick savers a GPU can run.

## 0.8.11 - 2026-10-11

* `ncz-screensaver-feed`: the producer half of the lock-hosted screensaver.
  A lock client built with an out-of-process frame source presents saver frames
  instead of a static prompt; every hack gained an off-screen FBO mode.
* `ncz-screensaver-idled` delegated mode: with a lock renderer configured the
  daemon asks the shell to lock at the saver delay and the lock hosts the saver.

## 0.8.10 and earlier

See `debian/changelog`.

## Next release (not shipped)

Work on branches, not yet on `master`:

* `feat/saver-tier-manifest-20261012` - a generated saver manifest and a
  measured first-boot saver pool per GPU.
* `fix/saver-kickin-20261013` - in delegated mode the idle daemon arms no
  idle lock of its own, so the shell is the single idle-lock owner.
* `fix/plugin-settings-pane-20261012` - the settings plugin is declared
  app-shipped so its settings page is populated however late it is enabled.
* `docs/unshipped-savers-catalog-20261012` - catalog of buildable savers that
  are not in the shipped set.
