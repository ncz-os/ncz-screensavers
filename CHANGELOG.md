# Changelog

Release history of `ncz-screensavers` (engine, launcher and lock-hosted feed).
The Debian changelog in `debian/changelog` carries the same entries in package
form, plus every release before 0.8.10.

## 0.8.21 (2026-11-17)

* Platform GPU class: a SoC GPU such as the Sky1 Mali-G720 is no longer classed weak only because the GPU topology calls it integrated; the class follows the measured cache, then the renderer table, then the SoC hint. The lock-screen saver is no longer capped to 15 fps at half resolution on Sky1 before the calibration has run. The large-display render cap for integrated GPUs follows the same rule.

## 0.8.20 (2026-11-14)

* Black Hole: four-corner telemetry overlay on by default; Settings toggle can turn it off; composition envelope keeps the singularity centred in the random look (quasar stays in). Release branch content missing from the Oct 29 0.8.19 packages is now packaged.

## Unreleased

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
