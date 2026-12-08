# Black Hole screensaver 0.1.8: install

A real-time black hole you can leave running: ray-traced lensing, an accretion disk, jets, and seven scenes
(single, binary, merger, tidal disruption, galaxy zoom, three-body, quasar) plus named presets for M87* and
Sagittarius A*. Default scene is `random`; it changes every 5 minutes. Each launch shows a real object from a catalog
of 94 black holes, whose measured mass, spin, viewing angle, accretion state and jets set up the scene, and a marquee
along the bottom scrolls what the catalog records about it.

How close to real it is, where it is artistic, and where the data comes from: [BLACKHOLE-FIDELITY.md](BLACKHOLE-FIDELITY.md).

![single](screenshots/blackhole/black-hole-single.jpg)

## macOS (Apple silicon)

1. Download `NCZ-BlackHole-0.1.8.dmg` from the release page and open it.
2. Double-click **Install NCZ Black Hole.pkg** and follow the prompts. It installs the app and the settings app into
   Applications, installs the screensaver, selects it as your screensaver and sets a 5 minute idle timeout.
3. Some Macs need one more step: if System Settings > Screen Saver does not show NCZ Black Hole selected, scroll to "Other",
   click **NCZ Black Hole**, and check the start time.

The installer is not signed or notarized, so macOS blocks it the first time. Right-click the installer and choose Open, or go to
System Settings > Privacy & Security, scroll down and click **Open Anyway**. macOS asks for an administrator password.

To remove it all, open the disk image again and double-click **Uninstall NCZ Black Hole**. It removes both apps, the saver and
the settings and shader cache, and restores your previous screensaver choice.

More detail (multiple displays, making it the default saver): [BLACKHOLE-MACOS.md](BLACKHOLE-MACOS.md).

## Windows 10 and 11 (x64)

1. Download `NCZ-BlackHole-Setup-0.1.8.exe` and run it (administrator rights are needed for the screensaver file).
2. It installs to `C:\Program Files\NCZ-OS\BlackHole`, adds `NCZ-BlackHole.scr` to `System32`, and creates Start menu
   shortcuts for a preview and for Settings.
3. Open Settings > Personalization > Lock screen > Screen saver and pick **NCZ-BlackHole**.

Silent install: `NCZ-BlackHole-Setup-0.1.8.exe /S`. Uninstall from Apps > Installed apps.

The installer is not code-signed, so SmartScreen shows "Windows protected your PC": choose More info, then Run anyway.
The first run compiles its shaders through Direct3D, which depends on the CPU and driver: about 6 minutes on a Surface
with Intel Iris Xe. A "first run" message is shown meanwhile. The driver keeps the result, so later starts take seconds.
It uses OpenGL ES through ANGLE (Direct3D 11).

## Linux

Debian and Ubuntu packages for amd64 and arm64 are on the release page:

    sudo apt install ./ncz-screensavers_0.8.26_amd64.deb      # or _arm64.deb
    sudo apt install ./ncz-screensavers-gtk4-reference_0.8.26_all.deb   # optional GTK4 settings page

On laptops with NVIDIA hybrid graphics it renders on the NVIDIA GPU. To build from source, see
[BUILDING.md](BUILDING.md). Measured frame rates per scene and GPU are in [KNOWN-ISSUES.md](KNOWN-ISSUES.md).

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
