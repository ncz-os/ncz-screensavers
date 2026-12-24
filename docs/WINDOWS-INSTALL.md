# Black Hole screensaver on Windows

One installer is built by `ports/windows/package.sh <abs build-dir> <abs out-dir> [version]` (needs zig and makensis), from `ports/windows/installer.nsi` (NSIS MultiUser). Without a version argument the packager uses the Black Hole release version printed by `ports/bh-version.sh` (the newest `## Black Hole x.y.z` heading of `CHANGELOG.md`); the macOS packager uses the same helper, so the packages of one release carry one version.

`NCZ-BlackHole-Setup-<ver>.exe` asks where to install:

| Mode | Needs admin | Installs to | Writes |
|---|---|---|---|
| Just me (default) | no | `%LOCALAPPDATA%\Programs\NCZ-OS\BlackHole`, `.scr` beside the engine | HKCU only |
| All users | yes | `%ProgramFiles%\NCZ-OS\BlackHole`, `.scr` in `%WINDIR%\System32` (shown in the Screen Saver Settings list) | HKLM (install info) + HKCU (screensaver values) |

The installer is built with the highest available execution level, so an administrator account sees one UAC prompt at start even for Just me; a standard account sees none and is offered Just me only. Silent: `/S /CURRENTUSER` (default) or `/S /ALLUSERS` from an elevated prompt. An upgrade over an older install keeps its mode and folder. The uninstaller works out its mode from the folder it runs from.

## Default screensaver

The installer makes Black Hole the screensaver of the installing user (interactive: the "Make Black Hole my screensaver" component is ticked by default; silent: on by default).
It writes `SCRNSAVE.EXE`, `ScreenSaveActive=1` and keeps an existing `ScreenSaveTimeOut` (600 seconds when none or 0), then refreshes the session with `UpdatePerUserSystemParameters` and `SystemParametersInfo` so no logoff is needed.
The values it replaces are saved once under `HKCU\Software\NCZ-OS\BlackHole\Prev`; uninstall restores them exactly (a value that did not exist is deleted) but only while the saver is still Black Hole, so a later user choice is never overwritten. Upgrades do not overwrite the saved originals.
HKCU is the profile of the account that runs the installer. If an admin installs for a standard user through a different admin account, the setting lands in the admin profile; run the installer from the user's own session in Just me mode instead. A Group Policy that forces a screensaver overrides these values.

## Silent switches

```
NCZ-BlackHole-Setup-<ver>.exe /S [/SETDEFAULT=0] [/WARMCACHE=0|1] [/D=<dir>]
```

- `/SETDEFAULT=0` leave the current screensaver alone (default: set Black Hole).
- `/WARMCACHE=0` skip the shader warm-up; `/WARMCACHE=1` make a silent install wait for it (seconds where `auto` draws with the voxel engine, else up to about 5 minutes). Default for `/S`: start it in the background and return; interactive installs run it as a visible step with a progress note.
- `/D=` must be last and unquoted (NSIS rule).

## Multi-monitor

`NCZ-BlackHole.scr /s` counts monitors with `EnumDisplayMonitors` and starts one `blackhole_gles3.exe /s --display=N` per monitor (SDL display N, fullscreen on that display), all inside a Job object with kill-on-close. When any process exits normally (input on any monitor), or the launcher is killed, every engine is terminated; no orphans. An engine that fails within 5 s with a non-zero code (for example a display that vanished) is ignored and the other monitors keep running. Up to 8 monitors. The decision logic (command-line parsing, monitor to launch plan, early-failure rule) is in `ports/windows/saver_plan.h` and tested without a GPU by `tests/test_windows_saver_plan.c` (`meson test windows-saver-plan`).
Each engine renders its own copy of the scene (separate seeds), they are not synchronised.

`/p <hwnd>` draws a small static black-hole image (GDI) into the preview window and stays until that window is destroyed. `/c` and no argument open the settings program. Explorer's "Test" and double-click launch `/s` and `/c` as usual. Any extra text after `/s` is passed to the engine (diagnostics only, for example `/s --preset=ton-618`); Windows itself never sends it.

## Name in Screen Saver Settings

Screen Saver Settings lists a saver by its string resource ID 1, and falls back to the file name when there is none; `NCZ-BlackHole.scr` would otherwise appear as "Ncz-blackhole". `ports/windows/saver_resources.rc` defines that string (`IDS_SAVER_NAME "NCZ Black Hole"`) plus a matching version block, and `package.sh` compiles it with `zig rc` and links the result into the one `.scr` both installers ship. `tests/test_windows_saver_name.py` (`meson test windows-saver-name`) checks the source and parses a PE resource table, so a saver built without the string fails the test.

## Cold shader cache

On ANGLE/D3D11 the first compile of the Black Hole shader takes 2 to 5 minutes (about 2 minutes measured on an Intel Iris Xe); the result is cached per user and per GPU/driver in `%LOCALAPPDATA%\ncz-os\blackhole`, after which start-up is about 2 seconds. Until then the saver shows its progress for 30 seconds and then draws with the voxel engine while the build goes on (`docs/BLACKHOLE-ENGINE-DEFAULTS.md`). GPUs that get the voxel engine under `auto` skip the build. The installer warm-up (`blackhole_gles3.exe --warm-cache --windowed`) fills that cache for the installing user. Limits: it warms the installing account only (other users compile on their first run, and the per-user installer is the way to warm a given user), a GPU or driver update invalidates it, and the cache is keyed by the shader source, so a preset that selects a different shader compiles once more.

## Installing over a running Black Hole

Windows locks the file of a running program. Before it writes or removes anything, the installer (and the uninstaller) checks whether the engine, the `.scr` and the settings app are in use. A running saver is closed: a normal install asks first, a silent one does not. An open settings app is never closed, because it may hold unsaved changes: a normal install asks to close it, a silent one stops with exit code 3. In that case nothing was changed.

## Checks that run without Windows

* `meson test windows-installer` (`tests/test_windows_installer.py`): the script is a MultiUser installer that defaults to the current user and names HKLM, System32 and Program Files only in all-users branches; every file the script installs is staged by `package.sh`; the launcher looks beside itself, then in HKCU, then in HKLM; the packagers take their default version from `ports/bh-version.sh`. With `makensis` on `PATH` it also compiles both flavors (`makensis -V2 -WX`) against a stand-in stage.
* `meson test windows-saver-plan` (`tests/test_windows_saver_plan.c`): the launcher's argument parsing and its one-engine-per-monitor plan.
* `meson test windows-saver-name`: the name string in the resource script, and in a built `.scr` when `NCZ_SCR` names one.

## Test plan on Windows

Not run for this revision; none of the checks above starts an installer. On a Windows 10 or 11 machine, with a standard (non-admin) account for Just me:

1. Run `NCZ-BlackHole-Setup-<ver>.exe` and choose Just me. A standard account sees no elevation prompt. Files land in `%LOCALAPPDATA%\Programs\NCZ-OS\BlackHole`, with `NCZ-BlackHole.scr` beside `blackhole_gles3.exe`; the Start menu has an `NCZ-OS` folder; Apps > Installed apps lists the saver for the current user.
2. With "Make Black Hole my screensaver" checked, `HKCU\Control Panel\Desktop\SCRNSAVE.EXE` points at the installed `.scr` and Screen Saver Settings shows "NCZ Black Hole" as the current saver.
3. Right-click the `.scr` > Test, and Preview in Screen Saver Settings: one engine per monitor, any key or mouse move ends all of them.
4. Uninstall from Installed apps: the folder, the Start menu entries and the registry values are gone, and the saver chosen before the install is back.
5. Repeat 1 to 4 choosing All users from an admin account (`.scr` in `%WINDIR%\System32`, install info under HKLM).
6. Silent runs: `/S /CURRENTUSER`, `/S /ALLUSERS`, `/S /SETDEFAULT=0`, `/S /WARMCACHE=0`, and the uninstaller with `/S`.
