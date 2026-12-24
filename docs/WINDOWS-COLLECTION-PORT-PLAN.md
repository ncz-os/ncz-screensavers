# Windows collection port plan: one `.scr` that runs any shipped saver

Status: audit and plan, 2026-12-14. Nothing here changes code. Every claim below
was read out of the tree at this commit; a claim that could not be settled is
marked **unknown** rather than guessed. The companion user-facing page is
[WINDOWS-INSTALL.md](WINDOWS-INSTALL.md), which describes today's single-saver
installer as shipped.

Scope of the question: today `ports/windows` ships one `.scr` that runs Black
Hole only. The goal is one `.scr` that can run any of the 74 shipped savers,
chosen from a list, with the Screen Saver Settings dialog, the installer, the
configuration storage and the uninstaller all coping with that.

## 1. How the Black Hole `.scr` works today

Five files build the whole Windows saver. `ports/windows/package.sh` is the
driver: it stages files from a Meson build directory, compiles the resource
script, compiles the stub, and runs NSIS twice (once per installer flavor).

| File | Role |
|---|---|
| `ports/windows/saver_stub.c` | the `.scr` program: argument handling, monitor scan, child process management, preview painting |
| `ports/windows/saver_plan.h` | the pure decision logic of the stub: command-line parsing, the display plan, the second-screen roles, the early-failure rule. No Windows headers, so `tests/test_windows_saver_plan.c` builds and runs it on any host |
| `ports/windows/saver_resources.rc` | string resource ID 1 (the name Screen Saver Settings lists) plus a `VERSIONINFO` block |
| `ports/windows/installer.nsi` | one NSIS script, two flavors: machine-wide by default, per-user with `-DPERUSER` |
| `ports/windows/package.sh` | staging, `zig rc`, `zig cc`, two `makensis` runs |

### 1.1 The engine it launches

The stub does not render. It launches `blackhole_gles3.exe`, built by
`ports/sdl/meson.build` from `src/gles3_harness_sdl.c` plus the Black Hole
engine sources. That Meson file builds exactly one executable
(`ports/sdl/meson.build:26`, `executable('blackhole_gles3', ...)`) and nothing
else; there is no hyprsaver, xshadertoy, classics, fractasia or megacity target
in it. `ports/sdl/meson.build:42` refuses to configure below Meson 1.10, and
`ports/sdl/meson.build:55` states the reason: the build has to place `shaders/`
and `presets/` beside the executable.

The Windows cross build is `ports/sdl/zig-windows.ini`: `zig cc -target
x86_64-windows-gnu` as the C compiler, `needs_exe_wrapper = true`, host system
`windows`. `ports/sdl/README.md` documents the whole cross build, including the
SDL3 MinGW SDK and the x64 ANGLE SDK the EGL/GLES3 headers and import libraries
come from.

Runtime dependencies staged beside the engine by `ports/windows/package.sh:15`:
`SDL3.dll`, `libEGL.dll`, `libGLESv2.dll`, `d3dcompiler_47.dll` (ANGLE over
D3D11), plus the `shaders/` and `presets/` trees and
`blackhole-options.tsv` (copied from `assets/screensaver-chooser/options/blackhole.tsv`,
`package.sh:22`).

The engine already carries Windows code paths, so it is not a POSIX-only
program that happens to cross compile:

- `src/gles3_harness_sdl.c` has 11 `_WIN32` blocks, including
  `ncz_windows_open_parent()` (`src/ncz_windows_parent.h`, a Toolhelp32 process
  snapshot that pins the creator PID) used instead of `getppid()` when the
  process must watch its parent.
- `src/ncz_options.c:393` resolves the config file under `%APPDATA%\ncz-os\blackhole\<group>.conf`
  on `_WIN32`, and honours `<PREFIX>_CONFIG` as an explicit override
  (`src/ncz_options.c:386`).
- `src/ncz_saver_relay.c:7` stubs the whole frame relay out under `_WIN32`;
  the relay is the macOS saver view's transport and the Windows engine never
  opens it.

### 1.2 Command line, run, preview and configure

`ports/windows/saver_plan.h` holds the parsing. Windows passes `/s`, `/c`,
`/c:<hwnd>`, `/p <hwnd>`, `/p:<hwnd>`, `/a <hwnd>`; `-` is accepted as well as
`/`; an empty command line means configure (the double-click convention);
anything unknown is ignored (`saver_plan.h`, `saver_parse`). `/p` without a
window handle degrades to ignore, because there is nothing to draw into.

`ports/windows/saver_stub.c` then does one of three things:

- **`/s` (run)** — `run_saver()` (`saver_stub.c:120`): `EnumDisplayMonitors`
  counts the monitors and notes the primary one (`scan_mon`, `saver_stub.c:45`);
  `saver_plan_displays` builds one `--display=N` per monitor, capped at
  `SAVER_MAX_DISPLAYS` (8); the `SecondScreen` registry value decides what the
  non-primary monitors do; processes are created suspended, assigned to a Job
  object with `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`, then resumed, so input on
  any monitor or a kill of the launcher ends every engine (`saver_stub.c:142`).
  A child that exits non-zero within `SAVER_EARLY_FAIL_MS` (5000) is treated as
  a launch failure of that one monitor and ignored
  (`saver_child_exit_ends_saver`, `saver_plan.h`). Any other normal exit ends
  the whole saver.
- **`/p <hwnd>` (preview)** — `run_preview()` (`saver_stub.c:110`) paints a
  static black-hole image with GDI (`paint_preview`, `saver_stub.c:75`): a black
  background, four concentric ellipses in a fixed color ramp, and a black hole
  in the middle. It repaints every 500 ms and returns when the window is
  destroyed. This is hand-drawn GDI, not a frame from the engine.
- **`/c` or no argument (configure)** — `run_config()` (`saver_stub.c:192`)
  launches `blackhole_gles3.exe /c`. The engine turns that into
  `launch_settings()` (`src/gles3_harness_sdl.c`), which starts
  `blackhole_settings.exe` beside itself. That program is built by
  `ports/settings/build-windows.sh` (zig c++, Dear ImGui over SDL3 and ANGLE)
  and is optional in a build: the installer only makes a shortcut when the file
  exists (`installer.nsi:105`).

Any text after `/s` is appended to the engine's command line as diagnostics
(`saver_stub.c:160`); Windows itself never sends it.

### 1.3 Where the engine directory comes from

`install_dir()` (`saver_stub.c:30`) tries three places in order:

1. beside the `.scr` itself (`GetModuleFileNameA`, the per-user layout);
2. `HKCU\Software\NCZ-OS\BlackHole` `InstallDir`;
3. `HKLM\Software\NCZ-OS\BlackHole` `InstallDir`.

Each candidate must pass `exe_exists()` (`saver_stub.c:11`), which checks for
`blackhole_gles3.exe` in that directory. Registry reads use
`KEY_WOW64_64KEY`, so a 32-bit loader still sees the 64-bit values.

### 1.4 Installer sections

`ports/windows/installer.nsi` defines three sections plus the uninstaller:

| Section | Flag | What it does |
|---|---|---|
| `SEC_MAIN` "Black Hole screensaver" | `SectionIn RO` (always on) | `File /r "${STAGE}\app\*"`, the `.scr` (into `$WINDIR\System32` machine-wide with FS redirection disabled, or beside the engine per-user), `InstallDir`, a default `SecondScreen=data` that never overwrites a user choice, the Uninstall registry key, `WriteUninstaller`, and two Start menu shortcuts |
| `SEC_DEF` "Make Black Hole my screensaver" | optional, on by default | saves the first-ever `SCRNSAVE.EXE`, `ScreenSaveActive` and `ScreenSaveTimeOut` under `HKCU\Software\NCZ-OS\BlackHole\Prev`, then writes them, refreshes the session with `UpdatePerUserSystemParameters` and `SystemParametersInfoW` so no logoff is needed |
| `SEC_WARM` "Prepare graphics" | optional | runs `blackhole_gles3.exe --warm-cache --windowed`, waiting (`nsExec::ExecToLog`, 420 s timeout) when `$WarmWait == 1` or fire-and-forget otherwise |

`.onInit` (`installer.nsi:154`) reads `/SETDEFAULT=0` and `/WARMCACHE=0|1` and
turns the matching section off or sets `$WarmWait`. Interactive installs set
`$WarmWait` to 1, so the warm-up is a visible step.

The two flavors differ only inside `!ifdef PERUSER` / `!else` blocks:
`ROOT` is `HKCU` or `HKLM`, `SCRPATH` is `$INSTDIR\NCZ-BlackHole.scr` or
`$WINDIR\System32\NCZ-BlackHole.scr`, `InstallDir` is `$LOCALAPPDATA\NCZ-OS\BlackHole`
or `$PROGRAMFILES64\NCZ-OS\BlackHole`, and `RequestExecutionLevel` is `user` or
`admin`.

### 1.5 User versus system setup

| | machine-wide (`NCZ-BlackHole-Setup-<ver>.exe`) | per-user (`NCZ-BlackHole-UserSetup-<ver>.exe`) |
|---|---|---|
| Elevation | `RequestExecutionLevel admin` | `RequestExecutionLevel user` |
| Install dir | `$PROGRAMFILES64\NCZ-OS\BlackHole` | `$LOCALAPPDATA\NCZ-OS\BlackHole` |
| `.scr` location | `%WINDIR%\System32`, written with `${DisableX64FSRedirection}` | beside the engine |
| Registry root | `HKLM` | `HKCU` |
| Listed in Screen Saver Settings | yes (System32 is on the default search path) | yes, once `SCRNSAVE.EXE` points at it |
| Warm cache | warms the installing account | warms the account that runs it |

`SCRNSAVE.EXE` is always per-user (`HKCU\Control Panel\Desktop`), in both
flavors: the installer writes the installing account's profile. An admin
installing for a different standard user through another admin account lands
the setting in the admin profile; the per-user installer from the user's own
session is the way around that (`docs/WINDOWS-INSTALL.md`).

### 1.6 Uninstall

The `Section "Uninstall"` block (`installer.nsi:182`) restores the saved
screensaver values only while `SCRNSAVE.EXE` still equals `${SCRPATH}`, deletes
the `Prev` key, removes the `.scr` (System32 with redirection disabled, or
beside the engine), removes the two shortcuts and the `NCZ-OS` Start menu
folder, then deletes named files only: `blackhole_gles3.exe`,
`blackhole_settings.exe`, the four DLLs, `blackhole-options.tsv`,
`Uninstall.exe`, and the `shaders` and `presets` trees with `RMDir /r`. It
never globs and never removes a directory it does not own, because the install
directory may be one the user picked. `RMDir "$INSTDIR"` runs only after those
deletions, and the parent `NCZ-OS` folder goes only when the path suffix still
matches `\NCZ-OS\BlackHole`. Registry: the install key under `${ROOT}`, the
`NCZ-OS` key under `HKCU` `/ifempty` in the machine-wide flavor (so a per-user
install of the same account keeps its own values), and the Uninstall key.

`tests/test_windows_installer.py` pins all of this without Windows: the flavor
blocks, the "no HKLM, System32, `$SYSDIR`, `$PROGRAMFILES` or admin elevation
in the per-user flavor or outside the machine blocks" rule, "every `${STAGE}`
path the script packs is staged by `package.sh`", "the uninstaller removes
exactly what `package.sh` staged, by name, with no wildcards and no `RMDir /r`
outside `shaders` and `presets`", the `install_dir()` lookup order, and the
version source. With `makensis` on `PATH` it also compiles both flavors against
a stand-in stage directory.

### 1.7 The name in Screen Saver Settings

Screen Saver Settings lists a saver by string resource ID 1 inside the `.scr`
and falls back to the file name when there is none, which is how
`NCZ-BlackHole.scr` would appear as "Ncz-blackhole".
`ports/windows/saver_resources.rc:14` defines `IDS_SAVER_NAME "NCZ Black Hole"`
at ID 1, and `package.sh:30` compiles it with `zig rc /:auto-includes gnu` and
links it into the one `.scr` both installers ship (`package.sh:31`).
`tests/test_windows_saver_name.py` checks the `.rc`, the packaging, and a real
PE resource table when `NCZ_SCR` names a built `.scr`; it filters on resource
type 6 (`RT_STRING`) so the `VS_VERSION_INFO` block cannot leak into the string
table.

## 2. The catalog: 74 shipped savers

`meson.build:33` declares `ncz_ship_bins`, the operator-ratified ship set: 74
entries, and `tools/generate-catalog.py` regenerates
`assets/screensaver-chooser/hacks.tsv` from it, so the catalog cannot drift
from what the build installs. `assets/screensaver-chooser/categories.tsv` has
one row per shipped id (74 rows). `docs/savers.md` and
`docs/CHOOSER-TAXONOMY.md` describe the same set from the user side: eight style
categories, engine as a secondary filter.

The family split, counted from `ncz_ship_bins`:

| Family | Shipped | Binaries |
|---|---|---|
| `xshadertoy` | 30 | `xshadertoy_<shader>_gles3`, one per shipped `.glsl`; the vendored directory `vendor/xshadertoy/glsl/` holds 51 `.glsl` files, and `meson.build:417` lists 47 names in `xshadertoy_shaders`, shipping only those in `ncz_ship_bins` |
| `hyprsaver` | 30 | `hyprsaver_<shader>_gles3`, one per shipped `.frag`; `vendor/hyprsaver/shaders/` holds 35 `.frag` files and `meson.build:373` maps three vendored names to catalog ids (`matrix` to `digitalrain`, `stonks` to `ticker`, `tesla` to `arccoil`) |
| `classics` | 11 | `voronoi`, `projectiveplane`, `klein`, `hypertorus`, `cubestorm`, `hexstrut`, `crackberg`, `cityflow`, `geodesic`, `noof`, `datatowers` |
| in-house engines | 3 | `blackhole_gles3`, `magmasimplex_gles3`, `fractasia_gles3` |
| **total** | **74** | |

`xshadertoy_neonhorizon` is written in house and also ships as one of the
thirty `xshadertoy_*` binaries, which is why `docs/savers.md` counts 75 catalog
rows for 74 binaries.

Note on the two families the task lists separately:

- **fractasia** is not a family of many savers. It is one binary,
  `fractasia_gles3` (`meson.build:2139`), with seven algorithm families inside
  it selected by `--family` and `--seed`. It counts as one of the 74.
- **megacity** is not shipped. `megacity_gles3` is declared at
  `meson.build:950` but `ncz_ship_bins.contains('megacity_gles3')` is false, so
  `install:` is false and the binary is a development target only. It has no
  row in `hacks.tsv` and no entry in the 74. The same is true of
  `genxvectorcade_gles3`, `ephemeris_gles3`, `xshadertoy_leviathan_gles3` and
  `neonspacewar_gles3`: targets exist, they are not in the ship set.

## 3. Per-family table: what already builds for Windows

"Builds for Windows" means one of three things here, and the table keeps them
apart:

- **engine sources** — the C and GLSL that would have to compile under
  `x86_64-windows-gnu`;
- **Meson target** — a target that exists in a build configuration that can run
  on Windows;
- **shipped in the `.scr`** — staged by `ports/windows/package.sh` today.

| Family | Savers | Engine sources | Meson target reachable from a Windows cross build | Shipped in the Windows `.scr` today | Notes |
|---|---|---|---|---|---|
| `xshadertoy` | 30 | yes: `src/gles3_xshadertoy.c` + `src/xst_core.c` + one `.glsl` each, plus the shared `vendor/xshadertoy/glsl/xst_common.glsl` | no: only `meson.build` (Wayland) declares them; `ports/sdl/meson.build` has no such target | no | The driver has 0 `_WIN32` blocks, so it has never been compiled for Windows. Options come from `//@` directives in the shader (`docs/XSHADERTOY-OPTIONS.md`), parsed at runtime by `src/xst_core.c:322`, which builds the env prefix `NCZ_XSHADERTOY_<ID>_` and the config group `xshadertoy_<id>` |
| `hyprsaver` | 30 | yes: `src/gles3_hyprsaver.c` + one `.frag` each | no: Wayland `meson.build` only | no | The driver has 0 `_WIN32` blocks. `src/gles3_hyprsaver.c` defines no `ncz_hack_options`, so these savers expose only the three common options (`docs/catalogue/hyprsaver.md`, "Options") |
| `classics` | 11 | yes: 9 shader-engine ports in `src/classics_shader/` (`cs_voronoi.c`, `cs_cubestorm.c`, `cs_crackberg.c`, `cs_cityflow.c`, `cs_geodesic.c`, `cs_hexstrut.c`, `cs_noof.c`, `cs_gravitywell.c` and `cs_gibson.c`, which ships as `datatowers_gles3`), of which 8 ship, plus 3 upstream-GLSL ports (`src/hypertorus.c`, `src/klein.c`, `src/projectiveplane.c`) | no: Wayland `meson.build` only (`meson.build:316` lists the ports, `meson.build:2254` builds them) | no | `meson.build:2253` maps `gibson` to the neutral catalog id `datatowers`, so the shipped binary is `datatowers_gles3` while the source and symbols keep the upstream name. `gravitywell_gles3` is built but not shipped (`docs/PROVENANCE.tsv` marks it `displaced-by:xshadertoy_neongravity`). The shader-engine ports define `ncz_hack_options` with a per-saver prefix and group, for example `NCZ_CITYFLOW_` / `cityflow` (`src/classics_shader/cs_cityflow.c:63`); the three upstream-GLSL ports define none |
| `fractasia` | 1 | yes: `src/fractasia/gles3_fractasia.c` + `fractasia_data.c` + 17 `.frag` in `vendor/fractasia/glsl/` | no: Wayland `meson.build:2139` only | no | One binary, seven algorithm families, 12 options declared in `assets/screensaver-chooser/options/fractasia.tsv` |
| `megacity` | 0 (not shipped) | yes: `src/gles3_megacity.c` + `src/megacity_logic.h` + `vendor/megacity/megacity.glsl` | target exists (`meson.build:950`) but `install:` is false | no | Would need a ship-set decision first; see section 2 |
| other (in-house engines) | 3 | `blackhole_gles3` yes and ported; `magmasimplex_gles3` and `fractasia_gles3` not ported | `blackhole_gles3` yes, through `ports/sdl/meson.build`; the other two no | `blackhole_gles3` only | Black Hole is the only saver in the Windows `.scr` today |

The single reason the other 73 do not build for Windows is that
`ports/sdl/meson.build` builds one executable. The Wayland `meson.build`
declares all 74, but it is not a Windows build: `meson.build:131` requires
`wayland-client` and `meson.build:132` requires `wayland-egl`,
`meson.build:157` requires `wayland-scanner`, `src/gles3_harness.c:65` includes
`<wayland-client.h>` and `src/gles3_harness.c:66` includes `<wayland-egl.h>`
with no `_WIN32` guard anywhere in that file, and `src/ncz_platform.c:2` is the
Wayland backend implementation ("For now this is the only backend",
`src/ncz_platform.c:6`). The
platform abstraction rule (`src/ncz_platform.h`) already names `win32` as a
backend to add, and `src/ncz_platform_portable.c` is the SDL-backend
implementation the Windows build uses instead.

What is already portable and needs no work per saver:

- the option, config, preset and environment layer (`src/ncz_options.c`,
  `src/ncz_harness_cfg.c`), including the `%APPDATA%` config path;
- the render, GPU-tier, guard and stats layers (`src/ncz_render.c`,
  `src/ncz_gpu_tier.c`, `src/ncz_gpu_guard.c`, `src/ncz_stats.c`);
- the audio bus and mapping (`src/ncz_audio_*.c`);
- the SDL window, ANGLE context and presentation host
  (`src/gles3_harness_sdl.c`), which already has the Windows parent-watch path.

What is not, per saver: a Windows target in a Meson configuration that can
cross compile, and the shader/asset placement beside the executable that
`ports/sdl/meson.build:43` does for Black Hole alone.

## 4. What generalizing to one `.scr` needs

### 4.1 Selection: which saver runs

Today the stub hard-codes one executable name in three places:
`exe_exists()` (`saver_stub.c:14`), `run_saver()` (`saver_stub.c:140`) and
`run_config()` (`saver_stub.c:195`). Generalizing needs a chosen-saver value
and a mapping from it to an executable name plus its assets.

The mapping has to be data, not code, because the stub is compiled once and
must not be rebuilt when the catalog changes. Two candidate shapes:

- a catalog file staged beside the engine, one row per saver: id, executable
  name, display name, family, whether it has a settings schema, and its asset
  directory. `assets/screensaver-chooser/hacks.tsv` is the existing generated
  artifact of exactly this shape (id, title, category, group, audio) and
  `tools/generate-catalog.py` already regenerates it from `ncz_ship_bins`.
- the same rows compiled into the stub as a table. Cheaper at runtime, but it
  freezes the catalog into the binary and breaks the "one `.scr`, updated
  catalog" property.

The first is the recommendation: the stub reads the staged catalog, and
`tests/test_windows_installer.py` can check that every executable the catalog
names is staged by `package.sh`, the same way it already checks
`${STAGE}` paths.

Selection state has to live somewhere the `.scr` can read at run time and the
settings program can write. Section 4.2 covers where.

The `/s` extra-argument path (`saver_stub.c:160`) already forwards arbitrary
text to the engine, so a diagnostic override of the chosen saver needs no new
command-line surface; it needs the engine to accept it. Whether any engine
today accepts a "run this other saver" argument: **unknown**, none was found in
`src/gles3_harness_sdl.c`, which forwards unrecognised arguments to the engine
option parser (`src/ncz_harness_cfg.c:251`, where an unknown option is an error
with exit 2, `src/ncz_harness_cfg.h:14`).

### 4.2 Config storage

Three separate stores are in play, and a collection needs a rule for each.

1. **The chosen saver.** New state. It must be readable by the `.scr` before
   any engine starts, and writable by whatever UI makes the choice. The
   existing precedent is `SecondScreen` (`saver_stub.c:58`): a `REG_SZ` under
   `Software\NCZ-OS\BlackHole`, read from `HKCU` then `HKLM`, default when
   absent or unparseable. A `Saver` (or `SelectedSaver`) value under the same
   key follows that pattern exactly and inherits its per-user/system
   precedence for free. The engine side already has an analogue:
   `<PREFIX>_CONFIG` names the config file explicitly (`src/ncz_options.c:384`).
2. **Per-saver options.** Already solved, and already per-saver. Each saver's
   option table carries its own env prefix and config group from
   `ncz_hack_options()`: Black Hole is `NCZ_BLACKHOLE_` / `blackhole`
   (`src/gles3_blackhole.c:464`), cityflow is `NCZ_CITYFLOW_` / `cityflow`
   (`src/classics_shader/cs_cityflow.c:63`), an xshadertoy is
   `NCZ_XSHADERTOY_<ID>_` / `xshadertoy_<id>` (`src/xst_core.c:322`). The
   config file path is `%APPDATA%\ncz-os\blackhole\<group>.conf` on Windows
   (`src/ncz_options.c:393`), overridable by `<PREFIX>_CONFIG`. So a second
   saver's settings land in a different file with no engine change. What does
   **not** exist is a UI that writes them: `ports/settings/settings_main.cpp`
   reads `blackhole-options.tsv` from its own directory (`settings_main.cpp:63`)
   and writes `%APPDATA%\ncz-os\blackhole\blackhole.conf`
   (`settings_main.cpp:90`), both hard-coded to Black Hole.
3. **Installer state.** `InstallDir`, `SecondScreen` and the `Prev` backup all
   live under `Software\NCZ-OS\BlackHole`. A collection either keeps that key
   name (the product is still the Black Hole collection) or moves to a product
   key; moving it is a migration, and the uninstaller and the stub both read
   the old name today (`saver_stub.c:22`, `installer.nsi:91`).

The settings program's debug log goes to `%TEMP%\bh-settings.log` when
`NCZ_SETTINGS_DEBUG` is set (`settings_main.cpp:38`); that is unchanged by any
of this.

### 4.3 Preview in the Windows screensaver dialog

`run_preview()` draws a fixed black-hole image with GDI
(`saver_stub.c:75`). For a collection it has to draw the chosen saver, and
there are three routes, in increasing cost:

- **Per-family static art.** A small image or draw routine per family, chosen
  by the catalog row's family column. Cheap, honest, and it is what the current
  code already is, generalized.
- **A thumbnail from the catalog.** `docs/screenshots/thumbs/` already holds one
  thumbnail per saver, produced by `tools/render-thumbnails.sh`. Shipping the
  chosen one and blitting it is more work than the static art and needs the
  image decoded or pre-converted to a format GDI can load.
- **A live engine preview.** Launch the chosen engine windowed into the preview
  rectangle. The engine can already do this: `--windowed` gives a 960x540 window
  and Escape quits (`ports/sdl/README.md`), `--display-rect=x,y,w,h` exists in
  `src/ncz_sdl_args.h:27`, and `--saver-relay=` with `--relay-size=` drives an
  offscreen frame relay (`src/gles3_harness_sdl.c`). The relay is stubbed out
  under `_WIN32` (`src/ncz_saver_relay.c:7`), so a live Windows preview would
  need the relay ported to Windows or a different transport. The cost is real:
  the first shader compile on ANGLE/D3D11 takes 2 to 5 minutes
  (`docs/WINDOWS-INSTALL.md`, "Cold shader cache"), which is far longer than a
  preview stays open.

Recommendation: static or thumbnail preview per family for the first cut, with
the live path left as the follow-up it is. Whichever is chosen, the preview
must keep the current contract: paint until the window is destroyed, and never
leave a child process behind.

### 4.4 Installer sections

`SEC_MAIN` is the section that changes shape. Today it does `File /r
"${STAGE}\app\*"` and installs one `.scr`. A collection needs:

- the chosen-saver catalog staged into `$INSTDIR` (and removed by name in the
  uninstaller, which `tests/test_windows_installer.py` already enforces as a
  pair);
- one `.scr` still, since the `.scr` is the same program regardless of which
  saver it runs;
- a component per saver, or one component for the whole collection. NSIS
  components are declared with `Section` / `SectionGroup` and the choices page
  is already inserted (`installer.nsi:48`, `MUI_PAGE_COMPONENTS`), with
  descriptions at `installer.nsi:176`. A per-saver component means 74 sections
  or a `SectionGroup` with 74 entries; the size cost is the staged engines and
  their shaders, which is the real constraint, not the section count.
- `SEC_DEF` needs its description and its `DetailPrint` reworded, because
  "Black Hole is now the screensaver" is no longer accurate when the chosen
  saver is, say, Arc Coil. The registry writes themselves do not change:
  `SCRNSAVE.EXE` points at the `.scr`, and the `.scr` decides what to run.
- `SEC_WARM` is Black Hole specific: `--warm-cache` is a Black Hole engine flag
  (`src/gles3_harness_sdl.c`, handled at the `--warm-cache` branch which sets
  `NCZ_BLACKHOLE_WARM`). Whether the other 73 savers have an equivalent warm-up:
  **unknown**; none was found. The section must become conditional on the chosen
  saver having one, or it must be dropped from the collection installer.
- the Start menu shortcuts (`installer.nsi:105`, `installer.nsi:108`) name
  `blackhole_settings.exe` and `blackhole_gles3.exe /s`. A collection needs one
  shortcut to the collection settings and one preview shortcut that does not
  hard-code an engine name.

### 4.5 User versus system setup

The flavor split itself does not change: `ROOT`, `SCRPATH`, `InstallDir` and
`RequestExecutionLevel` stay as they are, and
`tests/test_windows_installer.py` keeps the per-user flavor free of HKLM,
System32, `$SYSDIR`, `$PROGRAMFILES` and admin elevation.

What does change is the shape of the state each flavor owns:

- machine-wide: the catalog, the engines and their assets are machine state
  under `HKLM` + `Program Files`; the chosen saver is a question of scope. A
  machine-wide default (`HKLM`) with a per-user override (`HKCU`) is the shape
  `SecondScreen` already implies, since `second_screen_value()` reads `HKCU`
  then `HKLM` (`saver_stub.c:60`). The same two-step read gives the chosen
  saver its precedence for free.
- per-user: everything is `HKCU` + `%LOCALAPPDATA%`, and the `.scr` sits beside
  the engine, so `install_dir()` finds it by path and never touches the
  registry.
- the warm cache is per user and per GPU/driver and lives under
  `%LOCALAPPDATA%\ncz-os\blackhole` (`docs/WINDOWS-INSTALL.md`). A collection
  that warms several savers warms several cache entries, and the per-user
  installer is the only way to warm a given account.

### 4.6 Uninstall

The uninstaller's rule is "delete what we put there, by name, and nothing
else", and `tests/test_windows_installer.py` enforces it: no wildcards, and
`RMDir /r` only for `$INSTDIR\shaders` and `$INSTDIR\presets`
(`check_uninstall`). A collection scales that rule, it does not change it:

- every staged executable, DLL and asset file gets a named `Delete`;
- per-saver shader and asset directories each get an explicit `RMDir /r` of a
  directory the installer created, or the test fails;
- the chosen-saver value and the catalog are removed with the install key,
  which already happens (`DeleteRegKey ${ROOT} "Software\NCZ-OS\BlackHole"`);
- per-saver option files under `%APPDATA%\ncz-os\blackhole\` are user data
  written by the user's own choices. Whether the uninstaller should remove
  them is a product decision, not a technical one; the current code removes
  none of `%APPDATA%`, and the "only what the installer put there" rule argues
  for keeping it that way.
- the `Prev` restore logic is saver-agnostic already: it compares
  `SCRNSAVE.EXE` against `${SCRPATH}` and restores only on a match.

### 4.7 The installer title

The title must become:

```
NCZ Black Hole (plus N extras) Screensaver Collection
```

with `N` computed from the catalog, not typed by hand. Concretely:

- `N` is the number of shipped savers the installer actually stages, minus the
  one already named in the title (Black Hole). With the full 74-saver ship set
  that is `74 - 1 = 73`. If the installer stages a subset, `N` is the size of
  that subset minus one.
- NSIS computes it at compile time from the staged catalog, so a rebuild after
  a catalog change cannot leave a stale number. `!define` with a
  `!execute`/`FileRead` over the catalog, or a small generator run by
  `package.sh` before `makensis`, both work; the generator is the more
  testable of the two because a Python test can run it.
- The title appears in at least three places that must stay in step:
  `Name "NCZ-OS Black Hole Screensaver"` (`installer.nsi:36`), the
  `DisplayName` in the Uninstall key (`installer.nsi:97`), and the string
  resource ID 1 in `ports/windows/saver_resources.rc:14`, which is what Screen
  Saver Settings actually lists. The `.rc` cannot compute `N` at NSIS compile
  time, so `package.sh` must pass it in: it already passes `-DVER=` for the
  version block (`package.sh:13`, `package.sh:30`), and the same mechanism
  carries the name. `tests/test_windows_saver_name.py` pins the current literal
  `"NCZ Black Hole"` and would have to be updated with the change, along with
  its `NAME` constant (`test_windows_saver_name.py:29`).
- `ProductName` in the version block (`saver_resources.rc:42`) and the section
  descriptions (`installer.nsi:177`) are user-visible and need the same
  treatment.

## 5. Order of work

1. Decide the ship scope for Windows: all 74, or a subset. This fixes `N` and
   the staged size, and it decides whether `megacity` and the other non-ship
   targets enter the conversation at all.
2. Port the engine targets to a Windows-reachable Meson configuration. The
   blocker is `ports/sdl/meson.build` building one executable, not the engine
   code: the option, config, render and audio layers are already shared, and
   `src/gles3_harness_sdl.c` already carries the Windows paths.
3. Stage a catalog file and teach the stub to read the chosen saver from it,
   with `HKCU` then `HKLM` precedence like `SecondScreen`.
4. Generalize the preview (static or thumbnail per family first).
5. Reshape the installer sections, the shortcuts and the warm-up section.
6. Compute the title from the catalog and update the `.rc`, the NSIS `Name`
   and `DisplayName`, and `tests/test_windows_saver_name.py` with it.
7. Extend the uninstaller's named deletions and the `check_stage` pair in
   `tests/test_windows_installer.py`.

## 6. Open questions

- Whether the Windows ship set is all 74 or a subset. Not decided in this tree.
- Whether `magmasimplex_gles3` and `fractasia_gles3` are worth porting before
  the shader families, since each is one binary rather than thirty.
- Whether any non-Black-Hole saver has a shader warm-up equivalent to
  `--warm-cache`. **unknown**: `--warm-cache` is handled in
  `src/gles3_harness_sdl.c` by setting `NCZ_BLACKHOLE_WARM`, a Black Hole
  variable, and no equivalent was found for the other families.
- Whether a live engine preview is worth the relay port given the 2 to 5 minute
  first compile on ANGLE/D3D11.
- Whether the product key stays `Software\NCZ-OS\BlackHole` or moves. Moving it
  is a migration for both the stub and the uninstaller.

## 7. Checks that exist today

None of these needs Windows, and all of them are meson tests:

| Command | File | What it covers |
|---|---|---|
| `meson test windows-installer` | `tests/test_windows_installer.py` | flavor blocks, per-user hygiene, staging/uninstall pairing, `install_dir()` order, version source; compiles both flavors when `makensis` is present |
| `meson test windows-saver-plan` | `tests/test_windows_saver_plan.c` | the stub's argument parsing, display plan and early-failure rule |
| `meson test windows-saver-name` | `tests/test_windows_saver_name.py` | the display-name string resource, the packaging that compiles it, and a real PE resource table when `NCZ_SCR` names one |

A collection port touches all three, and the plan above names where.