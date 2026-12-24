# Black Hole on macOS: install, multi-monitor, default screen saver

## Install

- Disk image: open `NCZ-BlackHole-<version>.dmg` and double-click Install NCZ Black Hole.pkg. It installs the apps and the saver; to remove them, use Uninstall NCZ Black Hole in the same image. The text below describes the manual route: copy NCZ Black Hole and NCZ Black Hole Settings to Applications, and double-click
  `NCZ Black Hole.saver` to install the screen saver (it is copied to `~/Library/Screen Savers`). See BLACKHOLE-INSTALL.md for the Gatekeeper prompt.
- Website download with the menu bar helper: `ports/macos/make-site.sh` puts the App Store app itself (signed with Developer ID),
  NCZ Black Hole Settings and an uninstaller in a notarized installer and disk image. It installs no screen saver module: the
  helper starts the view after the idle time. A new user starts with idle start on at 5 minutes, from
  `/Library/Preferences/com.ncz-os.blackhole.store.plist`; a choice saved in Settings overrides it.
- Building it yourself: `ports/macos/package.sh` builds the app, the settings app, the saver and the disk image.
  `ports/macos/saver/build-saver.sh <dist-dir> [version]` wraps the app in `NCZ Black Hole.saver` (ad-hoc signed,
  `codesign --verify --deep --strict` runs in the script). `ports/macos/install-saver.sh "<dist-dir>/NCZ Black Hole.saver"` copies it and opens System Settings.

## Multi-monitor

One engine process runs per display; nothing is shared between displays.

- Standalone app, fullscreen (the default): the first process takes display 0 and relaunches itself with
  `--display=N --watch-parent` for each other display (SDL3 `SDL_GetDisplays`). A separate process per display was chosen
  because the engine keeps one GL window and one context in global state, and one context cannot drive two windows.
  If any display's window is dismissed, or the parent exits, all of them quit; children also exit if their parent dies.
- `--display=N` runs only on display N (0-based, SDL order); `--display=all` or `--all-displays` is the default fullscreen behaviour.
  `--display-rect=x,y,w,h` picks the display with the most overlap with a global top-left-origin rectangle (what the saver passes).
- Screen saver bundle: each `ScreenSaverView` (the host makes one per screen) starts its own engine with
  `--saver --watch-parent --display-rect=<its screen's CGDisplayBounds>`. The engine stops on `stopAnimation`, window close and `dealloc`, and
  exits on its own if its parent process disappears, so none are left behind.
- Preview (the small thumbnail in settings) starts no engine; it draws a static "NCZ BLACK HOLE" card.

The mapping logic (option parsing, rectangle matching, plan of displays) is in `include/ncz_display_map.h` with
`tests/test_display_map.c` (`cc -Iinclude tests/test_display_map.c`).

## Making it the default screen saver

The installer does this for you (best effort; `ports/macos/set-default.sh`). By hand: On macOS 14 and later `defaults -currentHost write com.apple.screensaver moduleDict ...` is ignored:
the choice lives in `~/Library/Application Support/com.apple.wallpaper/Store/Index.plist`, which WallpaperAgent owns.

Supported way (two clicks):
1. Run `ports/macos/install-saver.sh "NCZ Black Hole.saver"` (or copy the bundle to `~/Library/Screen Savers`).
2. In System Settings > Screen Saver, scroll to the "Other" section and click NCZ Black Hole. Set the idle time under "Start Screen Saver when inactive".

Experimental: `ports/macos/set-default.sh` writes the saver into every idle entry of that store (backup kept as `Index.plist.ncz-backup`,
`--restore` undoes it) and restarts WallpaperAgent. The file is undocumented and may change between releases; check the result in the pane.
