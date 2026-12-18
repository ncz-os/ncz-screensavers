# Black Hole screensaver 0.1.11: install

A real-time black hole you can leave running: ray-traced lensing, an accretion disk, jets, and seven scenes
(single, binary, merger, tidal disruption, galaxy zoom, three-body, quasar) plus named presets for M87* and
Sagittarius A*. Default scene is `random`; it changes every 5 minutes.

How close to real it is, where it is artistic, and where the data comes from: [BLACKHOLE-FIDELITY.md](BLACKHOLE-FIDELITY.md).

![single](screenshots/blackhole/black-hole-single.jpg)

## macOS (Apple silicon)

1. Download `NCZ-BlackHole-0.1.11.dmg` from the release page and open it.
2. Double-click **Install NCZ Black Hole.pkg** and follow the prompts. It installs the app and the settings app into
   Applications, installs the screensaver, selects it as your screensaver and sets a 5 minute idle timeout.
3. Some Macs need one more step: if System Settings > Screen Saver does not show NCZ Black Hole selected, scroll to "Other",
   click **NCZ Black Hole**, and check the start time.

The installer is signed with a Developer ID certificate and notarized by Apple, so it opens normally. If macOS still asks, choose Open.

To remove it all, open the disk image again and double-click **Uninstall NCZ Black Hole**. It removes both apps, the saver and
the settings and shader cache, and restores your previous screensaver choice.

More detail (multiple displays, making it the default saver): [BLACKHOLE-MACOS.md](BLACKHOLE-MACOS.md).

## Windows 10 and 11 (x64)

1. Download `NCZ-BlackHole-Setup-0.1.11.exe` and run it. Choose **Just me** (no administrator rights, the default) or
   **All users** (needs administrator rights).
2. Just me installs under `%LOCALAPPDATA%\Programs\NCZ-OS\BlackHole`; All users installs to
   `C:\Program Files\NCZ-OS\BlackHole` and adds `NCZ-BlackHole.scr` to `System32`. Either way it creates Start menu
   shortcuts for a preview and for Settings and makes Black Hole your screen saver unless you clear that choice.
3. Open Settings > Personalization > Lock screen > Screen saver to check that **NCZ Black Hole** is selected.

Silent install: `NCZ-BlackHole-Setup-0.1.11.exe /S` (add `/ALLUSERS` from an elevated prompt for all users; add `/SETDEFAULT=0` to keep your current screen saver). Uninstall from
Apps > Installed apps. Details: [WINDOWS-INSTALL.md](WINDOWS-INSTALL.md).

The installer is not code-signed, so Windows SmartScreen shows "Windows protected your PC" the first time. Click **More info**, then **Run anyway**. On a work or school PC an administrator policy may block unsigned installers.
The first run compiles its shaders: about 4 minutes on Intel integrated graphics, where only the default scene is used, and expected to be shorter on a discrete card (not measured). Later runs start from a cache.
It uses OpenGL ES through ANGLE (Direct3D 11).

## Linux

Debian and Ubuntu: install `ncz-screensavers_0.8.30_amd64.deb` or `ncz-screensavers_0.8.30_arm64.deb` from the release page
(`sudo apt install ./ncz-screensavers_0.8.30_amd64.deb`). The package carries the engine, shader, presets and catalog.
To build from source, see [BUILDING.md](BUILDING.md). The default scene runs at about 9 ms per frame on an RTX 2060,
13 ms on a Radeon RX 5500M and about 100 ms on Intel UHD 630 (1536x960).

## Options

Everything is a setting: [BLACKHOLE_OPTIONS.md](BLACKHOLE_OPTIONS.md). Settings apps ship for macOS and Windows.
Known problems, with measurements: [KNOWN-ISSUES.md](KNOWN-ISSUES.md).

## Gallery

| | |
|---|---|
| ![binary](screenshots/blackhole/black-hole-binary.jpg) | ![merger](screenshots/blackhole/black-hole-merger.jpg) |
| ![tidal disruption](screenshots/blackhole/black-hole-tidal-disruption.jpg) | ![three-body](screenshots/blackhole/black-hole-three-body.jpg) |
| ![quasar](screenshots/blackhole/black-hole-quasar.jpg) | ![galaxy zoom](screenshots/blackhole/black-hole-galaxy-zoom.jpg) |
| ![M87*](screenshots/blackhole/black-hole-m87-star.jpg) | ![Sagittarius A*](screenshots/blackhole/black-hole-sagittarius-a-star.jpg) |

Screenshots are captures from the macOS build at 2560x1440.
