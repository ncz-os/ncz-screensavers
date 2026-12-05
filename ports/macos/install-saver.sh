#!/bin/bash
# usage: ports/macos/install-saver.sh ["NCZ Black Hole.saver"] [--select]
# Installs the saver for the current user and opens the Screen Saver settings.
# Selecting it is not automatic by default: pass --select to try set-default.sh.
set -eu
saver="${1:-NCZ Black Hole.saver}"
[ -d "$saver" ] || { echo "saver not found: $saver" >&2; exit 1; }
mkdir -p "$HOME/Library/Screen Savers"
rm -rf "$HOME/Library/Screen Savers/$(basename "$saver")"
cp -R "$saver" "$HOME/Library/Screen Savers/"
echo "installed to ~/Library/Screen Savers"
if [ "${2:-}" = "--select" ]; then
    "$(cd "$(dirname "$0")" && pwd)/set-default.sh"
fi
open "x-apple.systempreferences:com.apple.ScreenSaver-Settings" 2>/dev/null || open -b com.apple.systempreferences || true
echo "In System Settings > Screen Saver, scroll to 'Other' and click NCZ Black Hole."
