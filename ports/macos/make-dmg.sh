#!/bin/bash
# usage: ports/macos/make-dmg.sh <installer.pkg> <out.dmg> <background-source.png> <uninstaller.app>
# Themed disk image holding the single installer package.
set -eu
pkg="$1"; dmg="$2"; src="$3"; unins="$4"
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d "${TMPDIR:-$HOME/Projects}/dmgwork.XXXXXX")"
trap 'rm -rf "$work"' EXIT
vol="NCZ Black Hole"
mkdir -p "$work/stage/.background"
cp "$pkg" "$work/stage/Install NCZ Black Hole.pkg"
cp -R "$unins" "$work/stage/Uninstall NCZ Black Hole.app"
python3 "$here/dmg-background.py" "$src" "$work/stage/.background/background.png"
rw="$work/rw.dmg"
hdiutil create -srcfolder "$work/stage" -volname "$vol" -fs HFS+ -format UDRW -ov "$rw" >/dev/null
hdiutil detach "/Volumes/$vol" >/dev/null 2>&1 || true
hdiutil attach "$rw" -noverify >/dev/null
mnt="/Volumes/$vol"
icon="$here/../../assets/brand/blackhole-icon-1024.png"
[ -f "$icon" ] && osascript -l JavaScript -e 'ObjC.import("AppKit"); var i=$.NSImage.alloc.initWithContentsOfFile("'"$icon"'"); $.NSWorkspace.sharedWorkspace.setIconForFileOptions(i,"'"$mnt/Install NCZ Black Hole.pkg"'",0)' >/dev/null 2>&1 || true
osascript <<OSA
tell application "Finder"
  tell disk "$vol"
    open
    set current view of container window to icon view
    set toolbar visible of container window to false
    set statusbar visible of container window to false
    set the bounds of container window to {200, 120, 860, 548}
    set opts to the icon view options of container window
    set arrangement of opts to not arranged
    set icon size of opts to 112
    set text size of opts to 12
    set background picture of opts to file ".background:background.png"
    set position of item "Install NCZ Black Hole.pkg" of container window to {215, 178}
    set position of item "Uninstall NCZ Black Hole.app" of container window to {445, 178}
    close
    open
    update without registering applications
    delay 2
    close
  end tell
end tell
OSA
sync
hdiutil detach "$mnt" >/dev/null
rm -f "$dmg"
hdiutil convert "$rw" -format UDZO -imagekey zlib-level=9 -o "$dmg" >/dev/null
ls -la "$dmg"
