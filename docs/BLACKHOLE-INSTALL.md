# Black Hole screensaver 0.1.5: install

A real-time black hole you can leave running: ray-traced lensing, an accretion disk, jets, and seven scenes
(single, binary, merger, tidal disruption, galaxy zoom, three-body, quasar) plus named presets for M87* and
Sagittarius A*. Default scene is `random`; it changes every 5 minutes.

![single](screenshots/blackhole/black-hole-single.jpg)

## macOS (Apple silicon)

1. Download `NCZ-BlackHole-0.1.5.dmg` from the release page and open it.
2. Drag **NCZ Black Hole** to Applications. The **NCZ Black Hole Settings** app and the screen saver
   (`NCZ Black Hole.saver`) are in the same disk image.
3. Double-click the `.saver` to install it, then choose it in System Settings > Screen Saver (under "Other").

The builds are ad-hoc signed, not notarized, so macOS blocks the first launch. On macOS 15 and later, open the app once,
then go to System Settings > Privacy & Security, scroll down and click **Open Anyway** next to the message about
NCZ Black Hole. On older macOS, right-click the app and choose Open. To skip the prompt, remove the download quarantine from
the disk image's contents after copying them:

    xattr -dr com.apple.quarantine "/Applications/NCZ Black Hole.app" "/Applications/NCZ Black Hole Settings.app"
    xattr -dr com.apple.quarantine "$HOME/Library/Screen Savers/NCZ Black Hole.saver"

To remove it all: delete the two apps from Applications, the `.saver` from `~/Library/Screen Savers`, and the settings and
shader cache in `~/Library/Application Support/ncz-os`.

More detail (multiple displays, making it the default saver): [BLACKHOLE-MACOS.md](BLACKHOLE-MACOS.md).

## Windows 10 and 11 (x64)

1. Download `NCZ-BlackHole-Setup-0.1.5.exe` and run it (administrator rights are needed for the screensaver file).
2. It installs to `C:\Program Files\NCZ-OS\BlackHole`, adds `NCZ-BlackHole.scr` to `System32`, and creates Start menu
   shortcuts for a preview and for Settings.
3. Open Settings > Personalization > Lock screen > Screen saver and pick **NCZ-BlackHole**.

Silent install: `NCZ-BlackHole-Setup-0.1.5.exe /S`. Uninstall from Apps > Installed apps.

The installer is not code-signed, so SmartScreen shows "Windows protected your PC": choose More info, then Run anyway.
The first run compiles its shaders, which can take several minutes on integrated graphics; later runs start from a cache.
It uses OpenGL ES through ANGLE (Direct3D 11).

## Linux

Build from source; see [BUILDING.md](BUILDING.md). The default scene runs at about 9 ms per frame on an RTX 2060,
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
