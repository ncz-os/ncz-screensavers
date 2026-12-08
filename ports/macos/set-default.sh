#!/bin/bash
# usage: ports/macos/set-default.sh [--restore] [path-to-.saver]
# Selects NCZ Black Hole as the idle screen saver on macOS 14+ by editing the
# wallpaper store (the `defaults -currentHost ... moduleDict` route is ignored
# there). Experimental: this is an undocumented file. The original store is
# saved next to it as Index.plist.ncz-backup and --restore puts it back.
set -eu
store="$HOME/Library/Application Support/com.apple.wallpaper/Store/Index.plist"
backup="$store.ncz-backup"
if [ "${1:-}" = "--restore" ]; then
    [ -f "$backup" ] || { echo "no backup at $backup" >&2; exit 1; }
    pkill -x WallpaperAgent 2>/dev/null || true
    cp "$backup" "$store"
    echo "restored the previous wallpaper store"
    exit 0
fi
saver="${1:-$HOME/Library/Screen Savers/NCZ Black Hole.saver}"
[ -d "$saver" ] || { echo "saver not found: $saver" >&2; exit 1; }
[ -f "$store" ] || { echo "no wallpaper store at $store (set a Screen Saver once in System Settings first)" >&2; exit 1; }
# Refresh the backup unless the store already selects this saver (then it holds the earlier, real original).
grep -aq "NCZ%20Black%20Hole" "$store" || cp "$store" "$backup"
pkill -x WallpaperAgent 2>/dev/null || true
sleep 1
python3 - "$store" "$saver" <<'PY'
import plistlib, sys, urllib.parse
store, saver = sys.argv[1], sys.argv[2]
import datetime
# Same form System Settings writes when the saver is picked by hand.
url = "file://" + urllib.parse.quote(saver.rstrip("/"))
cfg = plistlib.dumps({"module": {"relative": url}}, fmt=plistlib.FMT_BINARY)
opts = plistlib.dumps({"values": {"legacyScreenSaverGenerationCount": {"picker": {"_0": {"id": "2"}}}}},
                      fmt=plistlib.FMT_BINARY)
SAVER = "com.apple.wallpaper.choice.screen-saver"
# "Use Screen Saver: Automatic" is an Idle choice with the aerials provider;
# that one is the choice in use on such Macs, so it is switched too.
SWITCH = (SAVER, "com.apple.wallpaper.choice.aerials")
d = plistlib.load(open(store, "rb"))
n = 0
now = datetime.datetime.now(datetime.timezone.utc).replace(tzinfo=None)
def walk(node):
    global n
    if isinstance(node, dict):
        idle = node.get("Idle")
        if isinstance(idle, dict):
            content = idle.get("Content", {})
            hit = False
            for c in content.get("Choices", []):
                if c.get("Provider") in SWITCH:
                    c["Provider"] = SAVER
                    c["Configuration"] = cfg
                    n += 1
                    hit = True
            if hit:
                content["EncodedOptionValues"] = opts
                idle["LastSet"] = now
        for v in node.values():
            walk(v)
    elif isinstance(node, list):
        for v in node:
            walk(v)
walk(d)
with open(store, "wb") as f:
    plistlib.dump(d, f, fmt=plistlib.FMT_BINARY)
print("updated %d idle entries -> %s" % (n, url))
PY
# WallpaperAgent relaunches at once and keeps its own copy of the store, which
# it writes back later; restart it after the write so it loads the new choice.
pkill -x WallpaperAgent 2>/dev/null || true
echo "done; WallpaperAgent restarts on its own. Verify in System Settings > Screen Saver."
