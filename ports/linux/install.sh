#!/bin/sh
# Installs Black Hole for this user: no root needed.
# usage: ./install.sh            copy to ~/.local/share/ncz-blackhole, add menu entries
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
data="${XDG_DATA_HOME:-$HOME/.local/share}"
dest="$data/ncz-blackhole"
[ "$here" != "$dest" ] || { echo "Already installed in $dest."; exit 0; }
"$here/blackhole_gles3" --version >/dev/null || { echo "This build does not run on this system." >&2; exit 1; }
rm -rf "$dest.new"
mkdir -p "$dest.new" "$data/applications" "$data/icons/hicolor/scalable/apps"
cp -R "$here/." "$dest.new/"
rm -rf "$dest"
mv "$dest.new" "$dest"
cp "$dest/ncz-blackhole.svg" "$data/icons/hicolor/scalable/apps/ncz-blackhole.svg"
entry() { # file, name, comment, command, extra line
    printf '[Desktop Entry]\nType=Application\nName=%s\nComment=%s\nExec=%s\nIcon=ncz-blackhole\nTerminal=false\nCategories=%s\n' \
        "$2" "$3" "$4" "$5" > "$data/applications/$1"
}
# Quoted for Exec: the characters it treats as special, then the backslashes, then percent.
# Both steps are needed: a desktop entry reads the escapes of a string first and the quoting
# of Exec second, so its specification asks for four backslashes for one, and \\$ for a dollar.
run="$(printf %s "$dest" | sed -e 's/[\\"`$]/\\&/g' -e 's/\\/\\\\/g' -e 's/%/%%/g')"
entry ncz-blackhole.desktop "Black Hole" "Show the black hole full screen; any key or mouse movement closes it" \
    "\"$run/blackhole_gles3\" --saver" "Graphics;Science;"
entry ncz-blackhole-settings.desktop "Black Hole Settings" "Choose the scene, colors and engine" \
    "\"$run/blackhole_settings\"" "Settings;DesktopSettings;"
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$data/applications" || true
echo "Installed in $dest. Look for Black Hole and Black Hole Settings in the application menu."
