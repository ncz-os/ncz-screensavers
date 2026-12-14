# Black Hole: data panel on the second screen

Status: draft. One screen renders the black hole; every other screen shows a live
data panel about the same object. A single scene render gets the whole GPU, and
the panel costs a few frames per second on the CPU plus one texture upload.

## What the panel shows

Object name, type, host and constellation, distance and how it was measured, mass
with range, method and confidence, spin, viewing angle, accretion state, jets,
the current scene and shot, and telemetry (physical time, time rate, frame rate,
render size, GPU class and name). Under it a marquee scrolls the object's
description, taken from the same catalog and fact text the scene's own marquee
uses, and a small schematic of the scene is drawn beside the text.

For a catalog object the panel adds a system block: the system class (for example
a high-mass X-ray binary), the companion star with its spectral type and mass where
the catalog gives them, the orbital period, the constellation and host, and the
light travel time (how many years the light left the object before it reaches
Earth). A column the catalog leaves empty adds no row, and an illustrative scene,
which is not a catalog object, shows none of them. On a canvas too small for every
row the least important system rows are dropped first.

During a flight encounter the panel also states the camera's trajectory: the plan name as a
flyby profile, the Kepler hyperbola's eccentricity e and closest approach r_p (in Schwarzschild
radii), the speed at r_p and far away, how far the path bends, and the closest distance in km
when the mass is known. The speeds follow from vis-viva with GM = R_s c^2 / 2:
v_peri = c sqrt((1+e) / (2 r_p/R_s)), v_inf = c sqrt((e-1) / (2 r_p/R_s)), bend = 2 asin(1/e).
This is the camera's Newtonian path through the scene, not a light ray and not a mission
ephemeris; the plan names only borrow the shape of a real flyby. The scene's own top-left
readout labels the same pass `traj <plan>` with e and r_p.

The panel never goes black. The whole sheet glides in a slow Lissajous path of up to
4 u pixels from centre (a lap in about 90 s across and 130 s down, u = 4 px at 1080p), so
no text edge stays on the same pixels (burn-in), and with no live scene (the scene process stopped, or the state
file is older than 8 s) it shows a dim standby sheet with the last object.

## Engine options

| option | values | default | meaning |
| --- | --- | --- | --- |
| `screen-role` | `scene`, `data` | `scene` | `data` runs the panel instead of the scene |
| `session` | text | empty | identity shared by the scene process and its data processes |
| `data-fps` | 1..60 | 15 | panel frame rate |

`NCZ_BLACKHOLE_SCREEN_ROLE=data` is accepted too. The session id can come from
`NCZ_SESSION_AUTO` when the option is empty (the SDL harness sets it).

## Session state file

The scene process writes `bh-<session>.state` once a second (atomic temp file and
rename) into `NCZ_SESSION_DIR`, else the runtime directory (`XDG_RUNTIME_DIR`,
`TMPDIR`, `%TEMP%`). It is plain `key=value` text with a version line and an
`end` marker, so a torn file is rejected. The data process reads it; values are
sanitized to one line. A state file is needed because the scene is not a pure
function of the seed (history, GPU filters, rotation). Stale files are removed
by the writer on exit; a reader ignores files older than 8 s.

## Platforms

### Linux (launcher and layer shell)

`launcher/ncz-screensaver` reads two settings (GSettings keys and CLI contract
entries):

- `second-screen`: `data` (default), `mirror`, `scene`, `off`.
- `primary-output`: output name for the scene; empty means the output at the
  layout origin.

For Black Hole only, with more than one output, the launcher asks the harness for
its outputs (`NCZ_LIST_OUTPUTS=1`), picks the primary, and starts one harness
process per output (`NCZ_OUTPUT=<name>`). The primary runs the scene; others run
`NCZ_BLACKHOLE_SCREEN_ROLE=data` with the shared `NCZ_BLACKHOLE_SESSION`
(mirror: same `NCZ_BLACKHOLE_FIXED_SEED`; scene: independent scenes). A crashed
helper restarts up to 3 times; a clean exit ends the session. One output, other
hacks, and `off` behave exactly as before. The idle daemon is unchanged: input
ends all processes through the launcher.

### Windows

`NCZ-BlackHole.scr` (`ports/windows/saver_stub.c`) finds the primary monitor,
starts it first as the scene, and starts the others with
`--screen-role=data --session=<id>`. Registry value
`Software\NCZ-OS\BlackHole\SecondScreen` (HKCU, then HKLM) selects
`data`/`mirror`/`scene`/`off`; both installer flavors write `data` if unset and
never overwrite a choice. The per-monitor Job object still ends everything on
input. Planning logic is in `ports/windows/saver_plan.h` and
`include/ncz_display_map.h`, covered by `windows-saver-plan`. The plain SDL
harness (`gles3_harness_sdl.c`, used for the Windows exe run directly and for
macOS) applies the same split via `NCZ_SECOND_SCREEN`.

### macOS (relay saver)

Not wired in this branch (the relay saver lives on a separate branch and was
only read). The data role needs no engine change in the relay path: the relay
capture runs after `draw_cb`, so a data helper publishes frames like any scene
helper. Integration steps for `ports/macos/saver/NCZBlackHoleSaverView.m`:

1. Per view, decide the role: the view on `[NSScreen screens][0]` (or the screen
   with the menu bar) is `scene`; others are `data`.
2. Share one session id per host process, for example
   `ncz<getpid()>`, and set in `task.environment` for every helper:
   `NCZ_SESSION_DIR=NSTemporaryDirectory()` (sandboxed helpers share the
   container, so the state file is visible to both).
3. For a data view add to `task.arguments`:
   `--screen-role=data`, `--session=<id>`; scene views add `--session=<id>` only.
   The existing `--watch-parent`, `--saver-relay=<shm>`, `--relay-size=WxH`
   remain.
4. Data helpers can use a lower `--relay-fps` (for example `--data-fps=15` and
   `--relay-fps=15`).
5. `helper_count()` limits (never more helpers than displays) stay valid.

Untested on a real Mac.

## Tests

- `blackhole-datapanel`: formatting, state round trip and corruption cases,
  composition, and rendering of five catalog objects (landscape and portrait):
  deterministic, non-blank, in frame, drift and marquee change the picture.
- `blackhole-datapanel-generated`: generated catalog data is up to date.
- `blackhole-datapanel-gl`: GL presenter output equals the CPU image.
- `blackhole-schema-in-sync`: option schema.
- `windows-saver-plan`, `windows-installer`, `test_second_screen.py` (launcher
  planning, restart policy).
- Headless end to end: scene writes the state, `bh_datapanel_cli --state=` reads
  it.

Samples: `bh_datapanel_cli --object=<id> --size=1920x1080 --out=x.png`.

## Not tested

Linux layer-shell with several real outputs, the Windows launcher on Windows, and
macOS on a real host.

## Fact engine (single and dual layouts)

`src/blackhole_factengine.[ch]` is one module for every fact the saver shows: marquee/caption facts on the scene screen and the notes, rows and references on the data screen. Shared C, so Linux, Windows and macOS behave the same.

- Layouts: `single` (scene screen shows short rotating facts tied to the current shot), `dual` (scene screen keeps a minimal caption, the data screen shows look line, science note, tagged rows, did-you-know and references). Option `fact-layout` (`NCZ_BLACKHOLE_FACT_LAYOUT`); the launcher, SDL harness and Windows stub set `dual` on the scene process when a data screen runs.
- Scheduler: seeded, deterministic; no repeat of a fact until the eligible ones are used up (the last pick is kept out after a reset); phase-aware (the seven flight shots); length-aware per layout and aspect (wide, square, portrait). A fact that does not fit counts as shown and the next is tried.
- Rows: every value carries a confidence tag (measured, estimated, class-typical, illustrative, unverified, contested) and, on the data screen, a method note when it fits. Values drawn for the launch are labelled illustrative. Missing fields are omitted, never blank.
- Catalog input: `tools/bh_enrichment_gen.py` turns `data/blackhole-enrichment.json` and `data/blackhole-references.tsv` (catalog branch) into `src/blackhole_enrichment_gen.h`. Without those inputs the engine falls back to the object's catalog text and the illustrative-scene text.
- macOS relay: the data helper runs with `--screen-role=data --session=<id>` and a shared `NCZ_SESSION_DIR`; the scene helper gets `--fact-layout=dual`.
