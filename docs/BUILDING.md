# Building and testing ncz-screensavers

How to build, test and package the project, taken from `meson.build`,
`meson_options.txt`, `debian/`, `launcher/meson.build`,
`contrib/gtk4-reference-app/meson.build` and the test scripts in `tools/`.
Every command below was checked against those files. `tools/tests/
test_building_doc.py` (registered as the `building-doc` meson test when
`pytest` is on PATH) keeps this doc in sync with the build files: every
`tools/<script>` cited must exist, the meson options table must match
`meson_options.txt` (type and default for every option), the cited meson
test names must be declared, and every `ncz-screensaver <cmd> [--flag]`
line must use a subcommand and flags the launcher registers.

## Prerequisites

- `meson`, `ninja`, a C11 compiler, `python3`, `wayland-scanner` (all
  used by `meson.build`; `wayland-scanner` generates the protocol bindings
  under `protocols/`).
- pkg-config dependencies required by `meson.build`
  (`required: true`): `wayland-client`, `wayland-egl`, `egl`, `glesv2`.
  Optional: `libpng` (harness frame dump and the smoke testers;
  `required: false`), `m` (linked explicitly, `find_library('m',
  required: false)`).
- GPU: OpenGL ES 3.2 through EGL on a hardware renderer. The hacks refuse
  to run on a software renderer (exit status 3); on a machine with no GPU
  at all set `NCZ_ALLOW_SOFTWARE=1` (see
  `docs/IMPLEMENTING-ON-ANOTHER-DISTRO.md`).

## Build

```
meson setup build
meson compile -C build
```

The default options are `c_std=c11`, `warning_level=2` and `-O0/-g`
(`project(...)` in `meson.build`); downstream packagers usually override
the optimization. The build options are in `meson_options.txt` and can be
set at configure or reconfigured afterwards with `meson configure -C
build`:

| Option | Type | Default | Effect |
|---|---|---|
| `platform_backend` | combo | `wayland` | Select the Wayland suite or the [SDL3 Black Hole build](../ports/sdl/README.md) (`sdl`). |
| `sdl-collection` | boolean | `false` | Build all 74 shipped screensaver executables when `platform_backend=sdl`. |
| `install-extras` | boolean | `false` | Also install shaders of non-ship (development-only) hacks. |
| `magma-audio` | boolean | `true` | Build optional audio capture (`NCZ_AUDIO_CAPTURE`) into the beats a saver reacts to. |
| `gtk4-reference-app` | boolean | `false` | Also install the reference GTK4/libadwaita front end (`contrib/gtk4-reference-app`); the Debian packaging turns it on. |
| `singularity-plugin` | feature | `disabled` | Build the Singularity Settings plugin; needs the Singularity SDK (`valac`, `libsingularity` vapi and pkg-config file). |
| `singularity-vapidir` | string | `/opt/singularity/share/vala/vapi` | Directory holding `singularity-1.0.vapi`. |
| `singularity-plugin-dir` | string | `/opt/singularity/lib/singularity/plugins` | Where Singularity loads plugins from. |

The ship set is the `ncz_ship_bins` list at the top of `meson.build` —
the only executables the `ncz-screensavers` package installs (every
`hyprsaver_*`, `xshadertoy_*`, `blackhole_gles3`, `voronoi_gles3`, the
topology hacks, `fractasia_gles3`, `magmasimplex_gles3`, ...). Everything
else (smoke testers, headless renderers, dev helpers) builds with
`install: false`.

## Test

```
meson test -C build
meson test -C build --verbose
meson test -C build --suite gtk4-reference-app
```

The unit tests are C programs declared with `test(...)` in `meson.build`
and `launcher/meson.build` — the `ncz_options`, `blackhole-randomize-roll`,
`blackhole-cadence`, `blackhole-probe`, `magmasimplex-randomize`,
`xst-core`, `megacity-logic`, `neonspacewar-melee-battles`,
`fractasia-*` suites, the `idled-exit-status` / `idled-unit-lint` /
`idled-dryrun` daemon tests, plus the `gtk4-reference-app-dump` /
`gtk4-reference-app-smoke` / `gtk4-reference-app-model` front-end gates
(registered only when `-Dgtk4-reference-app=true`).
`tools/tests/test_building_doc.py` (registered as the `building-doc` meson
test when `pytest` is on PATH, like the `audio-options` test) pins this
doc against `meson.build`; the `blackhole-options-doc` meson test pins
`docs/BLACKHOLE-OPTIONS.md` the same way. The sky-object catalog generator
`tools/bh_sky_catalog.py` is gated by the `bh-sky-catalog` meson test
(`tools/tests/test_bh_sky_catalog.py`), which builds the notes under
`docs/research/sky-objects/` and validates `data/blackhole-sky-hero.tsv`
against them.

A large part of the suite needs a live GPU. GPU-bound tests (for example
`xshadertoy-gl-clean`, `leviathan-randomize`, `blank-saver-*`,
`neongravity-inhouse-smoke`) are guarded by `if not meson.is_cross_build()`
or exit with status 77 (skip) on a software renderer, so `meson test`
completes without a GPU — it just skips those gates.

The Debian build adds two catalog sync checks in `debian/rules`
(`override_dh_auto_test`):

```
OUT=/tmp/out.tsv; python3 tools/generate-catalog.py meson.build "$OUT"   # diff against assets/screensaver-chooser/hacks.tsv
```

## Run and verify on a live session

```
build/launcher/ncz-screensaver list
build/launcher/ncz-screensaver status --json
build/launcher/ncz-screensaver calibrate --json
build/launcher/ncz-screensaver preview blackhole --seconds 10
build/launcher/ncz-screensaver start --hack blackhole --seconds 60
build/launcher/ncz-screensaver still blackhole --out /tmp/bh.png --size 1280x720
build/launcher/ncz-screensaver stop
build/launcher/ncz-screensaver doctor
```

The full CLI contract (all commands and their machine-readable output)
is in `docs/CLI-CONTRACT.md`. A hack can also be launched directly, for
example `build/blackhole_gles3 --palette=slingshot --seed=42` (option
precedence and per-hack options in `docs/BLACKHOLE-OPTIONS.md`); the
`hyprsaver-wrap.sh` and `rotation-launcher.sh` scripts in `tools/` wrap
single-hack launches on the live session.

The idle daemon installs as the user unit `ncz-screensaver-idled.service`
(`launcher/ncz-screensaver-idled.service`); its exit-status and dry-run
behaviour are covered by the `idled-*` meson tests and by
`launcher/tests/test-idled-dryrun.sh` / `launcher/tests/test-idled-exit-status.sh`.

## Package

Debian (the ratified packaging path, `debian/`):

```
dpkg-buildpackage -us -uc -b
```

`debian/rules` configures meson with `-Dinstall-extras=false
-Dgtk4-reference-app=true` and splits the install into the
`ncz-screensavers` engine package and the
`ncz-screensavers-gtk4-reference` package (the reference app binary and
desktop entry, moved in `override_dh_auto_install`). The plugin is not
built there: `singularity-plugin` stays at its `disabled` default, so the
plugin `.deb` is produced out of tree by `tools/make-plugin-deb.sh`
against a Singularity SDK. `tools/build-artifact-gate.sh [BUILD_DIR]
[WANT_PLUGIN]` validates the resulting build tree (the ELF machine, the
hack binaries, the calibrator, `idled`, and `libscreensaver.so` when the
plugin was requested) and is itself the `build-artifact-gate` meson test.

`tools/test-plugin-gear.sh REPO_DIR ENGINE_DEB SINGDEB [podman|docker]
[SELINUX_Z]` runs the headless GTK "gear" test against the real engine
inside a debian:forky container.

## Reproducible imagery (optional)

`tools/render-thumbnails.sh [--build DIR] [--out DIR] [--only ID[,...]]
[--timeout SECONDS] [--keep-work]` reproduces the thumbnails and
contact sheets under `docs/screenshots/` (environment knobs `WIDTH`,
`HEIGHT`, `FRAME_SKIP`, `SEED`, `THUMB_W`, `THUMB_H`); see
`docs/screenshots/README.md`. `tools/bh-sweep.sh RUNS_ROOT SEED [SEED...]`
runs seeded per-launch `blackhole_gles3` captures with the `[diag]`
stderr beside the PNGs.
