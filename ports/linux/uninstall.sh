#!/bin/sh
# Removes what install.sh added. Your settings in ~/.config/ncz-screensavers stay.
set -eu
data="${XDG_DATA_HOME:-$HOME/.local/share}"
rm -f "$data/applications/ncz-blackhole.desktop" "$data/applications/ncz-blackhole-settings.desktop" \
    "$data/icons/hicolor/scalable/apps/ncz-blackhole.svg"
rm -rf "$data/ncz-blackhole"
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$data/applications" || true
echo "Black Hole is removed."
