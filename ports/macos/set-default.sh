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
    cp "$backup" "$store"
    pkill -x WallpaperAgent 2>/dev/null || true
    echo "restored the previous wallpaper store"
    exit 0
fi
saver="${1:-$HOME/Library/Screen Savers/NCZ Black Hole.saver}"
[ -d "$saver" ] || { echo "saver not found: $saver" >&2; exit 1; }
[ -f "$store" ] || { echo "no wallpaper store at $store (set a Screen Saver once in System Settings first)" >&2; exit 1; }
# Refresh the backup unless the store already selects this saver (then it holds the earlier, real original).
grep -aq "NCZ%20Black%20Hole" "$store" || cp "$store" "$backup"
# WallpaperAgent keeps the whole store in memory and writes it back on its next change (for example when a
# screen saver stops), which silently undoes an edit made while it was running: only the entries it had
# re-read survive, so a second display kept its old saver ("two screen savers at once"). So: write the file,
# THEN restart the agent so it reloads it, then verify that every idle entry still selects the saver and
# repeat if it does not.
cat > "${TMPDIR:-/tmp}/ncz-set-default.$$.py" <<'PY'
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
cat > "${TMPDIR:-/tmp}/ncz-check-default.$$.py" <<'PY'
import plistlib, sys
store = sys.argv[1]
d = plistlib.load(open(store, "rb"))
total = ours = 0
def walk(node):
    global total, ours
    if isinstance(node, dict):
        idle = node.get("Idle")
        if isinstance(idle, dict):
            total += 1
            blob = repr(idle)
            if "NCZ%20Black%20Hole" in blob or "NCZ Black Hole" in blob:
                ours += 1
        for v in node.values():
            walk(v)
    elif isinstance(node, list):
        for v in node:
            walk(v)
walk(d)
print(total, ours)
sys.exit(0 if total and total == ours else 1)
PY
tries=0
until [ "$tries" -ge 3 ]; do
    tries=$((tries + 1))
    python3 "${TMPDIR:-/tmp}/ncz-set-default.$$.py" "$store" "$saver"
    pkill -x WallpaperAgent 2>/dev/null || true
    sleep 4
    if counts="$(python3 "${TMPDIR:-/tmp}/ncz-check-default.$$.py" "$store")"; then
        echo "verified: every idle entry selects NCZ Black Hole ($counts total/ours)"
        break
    fi
    echo "attempt $tries: only $counts (total ours) idle entries select NCZ Black Hole; retrying" >&2
done
rm -f "${TMPDIR:-/tmp}/ncz-set-default.$$.py" "${TMPDIR:-/tmp}/ncz-check-default.$$.py"
[ "$tries" -lt 3 ] || python3 - "$store" <<'PY' || { echo "could not make NCZ Black Hole the screen saver on every display; pick it in System Settings > Screen Saver" >&2; exit 1; }
import plistlib, sys
d = plistlib.load(open(sys.argv[1], "rb"))
t = o = 0
def w(n):
    global t, o
    if isinstance(n, dict):
        i = n.get("Idle")
        if isinstance(i, dict):
            t += 1
            o += "NCZ%20Black%20Hole" in repr(i)
        for v in n.values():
            w(v)
    elif isinstance(n, list):
        for v in n:
            w(v)
w(d)
sys.exit(0 if t and t == o else 1)
PY
echo "done; WallpaperAgent restarts on its own. Verify in System Settings > Screen Saver."
