# Black Hole: install

A real-time black hole you can leave running, with scenes of a black hole (single, binary, merger, tidal
disruption, galaxy zoom, three-body, quasar, birth by collapse and by merger) and of other objects (pulsar,
magnetar, X-ray binary, precessing jets, colliding winds, supernova remnant, Type Ia supernova, a hypothetical
wormhole, core-collapse supernova and gamma-ray burst), and presets for real objects such as M87*,
Sagittarius A* and TON 618. The default scene is `random`; it changes every 5 minutes.

What is real, what is artistic, and where the data comes from: [BLACKHOLE-FIDELITY.md](BLACKHOLE-FIDELITY.md).

![single](screenshots/blackhole/black-hole-single.jpg)

`<version>` stands for the version in the file name. Each release lists the SHA-256 sums of its files in `SHA256SUMS`.

## macOS 26 or later (Apple silicon)

1. Download the disk image (`NCZ-BlackHole-<version>.dmg`) from the release page and open it.
2. Double-click **Install NCZ Black Hole.pkg** and follow the steps. It installs NCZ Black Hole and NCZ Black Hole Settings
   into Applications, and starts a small helper with an icon in the menu bar.
3. Black Hole opens full screen after 5 minutes without input. A key, a click or a mouse movement closes it. The menu bar
   icon starts it at once, pauses it, and opens Settings, where you can change the time or turn the idle start off.

It runs as its own app. It does not appear in System Settings > Screen Saver, and it does not lock your Mac. To lock
the Mac, use the lock settings of macOS.

The installer is signed with a Developer ID certificate and notarized by Apple.

To remove it, open the disk image again and double-click **Uninstall NCZ Black Hole**.

## Windows 10 22H2 (build 19045) and Windows 11 (x64)

1. Download `NCZ-BlackHole-Setup-<version>.exe` and run it. Choose **Just me** (no administrator rights, the default) or
   **All users** (needs administrator rights).
2. Just me installs under `%LOCALAPPDATA%\Programs\NCZ-OS\BlackHole`; All users installs to
   `C:\Program Files\NCZ-OS\BlackHole` and adds `NCZ-BlackHole.scr` to `System32`. Either way it creates Start menu
   shortcuts for a preview and for Settings and makes Black Hole your screen saver unless you clear that choice.
3. Open Settings > Personalization > Lock screen > Screen saver to check that **NCZ Black Hole** is selected.

Silent install: `NCZ-BlackHole-Setup-<version>.exe /S` (add `/ALLUSERS` from an elevated prompt for all users; add
`/SETDEFAULT=0` to keep your current screen saver). Uninstall from Apps > Installed apps. Details:
[WINDOWS-INSTALL.md](WINDOWS-INSTALL.md).

The installer is not code-signed, so Windows SmartScreen shows "Windows protected your PC" the first time. Click **More
info**, then **Run anyway**. On a work or school PC an administrator policy may block unsigned installers.
The first run of a scene compiles its shaders, which takes several minutes on Intel integrated graphics. Later runs start
from a cache. It uses OpenGL ES through ANGLE (Direct3D 11).

## Linux

Most distributions: download the archive for your processor (`NCZ-BlackHole-<version>-linux-x86_64.tar.gz` or
`NCZ-BlackHole-<version>-linux-aarch64.tar.gz`), unpack it and run `./install.sh` in its folder. It installs Black Hole and
its settings app for your user, without administrator rights; `./uninstall.sh` removes them. It needs glibc 2.36 or later
(for example Debian 12). The `README.txt` inside says how to start it when the computer is idle.

NCZ-OS: Black Hole is part of the `ncz-screensavers` package in the NCZ apt repository. The release page has the same
packages (`ncz-screensavers_<version>_amd64.deb`, `ncz-screensavers_<version>_arm64.deb`) with the whole screensaver
collection. They need glibc 2.43 or later, so they do not install on Debian 13 and older.

To build from source, see [BUILDING.md](BUILDING.md).

## Options

Everything is a setting: [BLACKHOLE_OPTIONS.md](BLACKHOLE_OPTIONS.md). Settings apps ship for macOS, Windows and Linux.
Known problems, with measurements: [KNOWN-ISSUES.md](KNOWN-ISSUES.md).

Contact: contact@ncz-os.com

## Gallery

| | |
|---|---|
| ![binary](screenshots/blackhole/black-hole-binary.jpg) | ![merger](screenshots/blackhole/black-hole-merger.jpg) |
| ![tidal disruption](screenshots/blackhole/black-hole-tidal-disruption.jpg) | ![three-body](screenshots/blackhole/black-hole-three-body.jpg) |
| ![quasar](screenshots/blackhole/black-hole-quasar.jpg) | ![galaxy zoom](screenshots/blackhole/black-hole-galaxy-zoom.jpg) |
| ![M87*](screenshots/blackhole/black-hole-m87-star.jpg) | ![Sagittarius A*](screenshots/blackhole/black-hole-sagittarius-a-star.jpg) |

Screenshots are captures from the macOS build at 2560x1440.
