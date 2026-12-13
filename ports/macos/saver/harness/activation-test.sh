#!/bin/bash
# usage: ports/macos/saver/harness/activation-test.sh <X.saver> <SaverHarness binary> <evidence-dir> [seconds] [--dry-run]
#
# One real screen saver activation, with evidence. THIS TAKES OVER EVERY
# DISPLAY for [seconds] (default 15): run it only when the person at the Mac
# expects it. It
#   1. saves the wallpaper store (the file that holds the saver choice),
#   2. installs the saver for the test if it is not installed, and selects it,
#   3. starts the screen saver (open -a ScreenSaverEngine),
#   4. for [seconds] records, once a second, the saver processes and the
#      window stack (owner, level, size; no screen recording permission needed)
#      (NCZ_SCREENSHOT=1 adds one screenshot half way; without screen
#      recording permission for the terminal it shows only the desktop
#      picture and macOS may ask for the permission),
#   5. stops the saver, puts the saved store back byte for byte and removes
#      what it installed, also when interrupted,
#   6. writes the unified log of the test window to the evidence directory.
# --dry-run does everything except steps 2, 3 and 5: nothing on screen changes.
#
# Read the result in <evidence-dir>/summary.txt.
set -u
saver="${1:?saver bundle}"; harness="${2:?SaverHarness binary}"; ev="${3:?evidence dir}"; secs="${4:-15}"; dry=0
for a in "$@"; do [ "$a" = "--dry-run" ] && dry=1; done
case "$secs" in ''|*[!0-9]*) secs=15;; esac
[ -d "$saver" ] || { echo "saver not found: $saver" >&2; exit 2; }
[ -x "$harness" ] || { echo "harness not found: $harness" >&2; exit 2; }
store="$HOME/Library/Application Support/com.apple.wallpaper/Store/Index.plist"
[ -f "$store" ] || { echo "no wallpaper store at $store" >&2; exit 2; }
mkdir -p "$ev" || exit 2
name="$(basename "$saver")"
dest="$HOME/Library/Screen Savers/$name"
saved="$ev/Index.plist.before"
installed=0; changed=0; started=0

selection() { # prints the idle saver choices of a store file, with counts
    python3 - "$1" <<'PY'
import collections, plistlib, sys
d = plistlib.load(open(sys.argv[1], "rb"))
c = collections.Counter()
def walk(n):
    if isinstance(n, dict):
        idle = n.get("Idle")
        if isinstance(idle, dict):
            for ch in idle.get("Content", {}).get("Choices", []):
                try: cfg = str(plistlib.loads(ch.get("Configuration")))
                except Exception: cfg = "?"
                c[(ch.get("Provider"), cfg)] += 1
        for v in n.values(): walk(v)
    elif isinstance(n, list):
        for v in n: walk(v)
walk(d)
for k, v in sorted(c.items(), key=lambda kv: -kv[1]): print("  %d x %s %s" % (v, k[0], k[1]))
PY
}

restore() {
    trap - EXIT INT TERM HUP
    if [ "$started" = 1 ]; then killall ScreenSaverEngine 2>/dev/null; sleep 1; fi
    if [ "$changed" = 1 ]; then
        killall WallpaperAgent 2>/dev/null; sleep 1
        cp "$saved" "$store"
        if cmp -s "$saved" "$store"; then echo "store restored (identical to the saved copy)" | tee -a "$ev/summary.txt"
        else echo "STORE NOT RESTORED: copy $saved over $store by hand" | tee -a "$ev/summary.txt"; fi
    fi
    # The host process keeps the bundle loaded (and, with the helper-app saver, its engines running): end it.
    if [ "$started" = 1 ]; then killall legacyScreenSaver 2>/dev/null; fi
    if [ "$installed" = 1 ]; then rm -rf "$dest"; echo "removed test copy $dest" >> "$ev/summary.txt"; fi
}
trap 'restore; exit 1' INT TERM HUP
trap restore EXIT

: > "$ev/summary.txt"
{
    echo "saver=$saver seconds=$secs dry_run=$dry"
    echo "macos=$(sw_vers -productVersion) ($(sw_vers -buildVersion)) date=$(date '+%Y-%m-%d %H:%M:%S %z')"
    echo "signature: $(codesign -dv "$saver" 2>&1 | grep -E 'Signature|TeamIdentifier' | tr '\n' ' ')"
    echo "store selection before:"; selection "$store"
} >> "$ev/summary.txt"
cp "$store" "$saved" || exit 2
shasum -a 256 "$saved" >> "$ev/summary.txt"
t0="$(date '+%Y-%m-%d %H:%M:%S')"

if [ "$dry" = 0 ]; then
    if ! [ "$saver" -ef "$dest" ]; then
        if [ -e "$dest" ]; then echo "a different $name is already installed at $dest; move it away first" >&2; exit 2; fi
        mkdir -p "$HOME/Library/Screen Savers" && cp -R "$saver" "$dest" && installed=1 || exit 2
    fi
    changed=1
    killall WallpaperAgent 2>/dev/null; sleep 1
    python3 - "$store" "$dest" <<'PY' || exit 2
import datetime, plistlib, sys, urllib.parse
store, saver = sys.argv[1], sys.argv[2]
url = "file://" + urllib.parse.quote(saver.rstrip("/"))
cfg = plistlib.dumps({"module": {"relative": url}}, fmt=plistlib.FMT_BINARY)
opts = plistlib.dumps({"values": {"legacyScreenSaverGenerationCount": {"picker": {"_0": {"id": "2"}}}}}, fmt=plistlib.FMT_BINARY)
SAVER = "com.apple.wallpaper.choice.screen-saver"
d = plistlib.load(open(store, "rb"))
now = datetime.datetime.now(datetime.timezone.utc).replace(tzinfo=None)
def walk(n):
    if isinstance(n, dict):
        idle = n.get("Idle")
        if isinstance(idle, dict):
            content = idle.get("Content", {})
            hit = False
            for c in content.get("Choices", []):
                if c.get("Provider") in (SAVER, "com.apple.wallpaper.choice.aerials"):
                    c["Provider"] = SAVER; c["Configuration"] = cfg; hit = True
            if hit:
                content["EncodedOptionValues"] = opts; idle["LastSet"] = now
        for v in n.values(): walk(v)
    elif isinstance(n, list):
        for v in n: walk(v)
walk(d)
with open(store, "wb") as f: plistlib.dump(d, f, fmt=plistlib.FMT_BINARY)
PY
    sleep 3 # WallpaperAgent restarts on its own and reads the store
    { echo "store selection during the test:"; selection "$store"; } >> "$ev/summary.txt"
    t0="$(date '+%Y-%m-%d %H:%M:%S')"
    open -a ScreenSaverEngine && started=1
fi

owners="legacyScreenSaver,ScreenSaverEngine,WallpaperAgent,loginwindow,NCZ-BlackHole,NCZ Black Hole"
"$harness" --window-scan "$owners" --seconds "$secs" > "$ev/windows.txt" 2>&1 &
scan=$!
: > "$ev/processes.txt"
i=0
while [ "$i" -lt "$secs" ]; do
    { echo "t=$i"; ps -axo pid,ppid,etime,rss,comm | grep -E "legacyScreenSaver|ScreenSaverEngine|NCZ-BlackHole" | grep -v grep; } >> "$ev/processes.txt"
    [ -n "${NCZ_SCREENSHOT:-}" ] && [ "$i" -eq $((secs / 2)) ] && screencapture -x "$ev/screen.png" 2>> "$ev/summary.txt"
    pmset -g assertions 2>/dev/null | grep -E "NCZ|ScreenSaver" | sed "s/^/t=$i /" >> "$ev/assertions.txt"
    sleep 1; i=$((i + 1))
done
wait "$scan" 2>/dev/null
t1="$(date '+%Y-%m-%d %H:%M:%S')"
restore
sleep 2
/usr/bin/log show --start "$t0" --end "$(date '+%Y-%m-%d %H:%M:%S')" --style compact --predicate \
  'subsystem == "com.ncz-os.blackhole.saver" OR process == "legacyScreenSaver" OR process == "ScreenSaverEngine" OR process == "NCZ-BlackHole" OR (process == "WallpaperAgent" AND eventMessage CONTAINS[c] "screenSaver") OR (process == "WindowServer" AND eventMessage CONTAINS "NCZ") OR (process == "kernel" AND eventMessage CONTAINS "Sandbox" AND (eventMessage CONTAINS "legacyScreenSaver" OR eventMessage CONTAINS "NCZ")) OR (process == "powerd" AND eventMessage CONTAINS "NCZ")' \
  > "$ev/log.txt" 2>&1
{
    echo "window=$t0 .. $t1"
    echo "store selection after:"; selection "$store"
    echo "helper engine processes seen: $(grep -c 'NCZ-BlackHole' "$ev/processes.txt")"
    echo "host processes seen: $(grep -c 'legacyScreenSaver' "$ev/processes.txt")"
    echo "window levels (owner layer onscreen, count over all samples):"
    sed -n 's/.*owner=\(.*\) pid=[0-9]* layer=\(-*[0-9]*\) onscreen=\([01]\).*bounds=\([0-9]*x[0-9]*\).*/  \1 layer=\2 onscreen=\3 \4/p' "$ev/windows.txt" | sort | uniq -c
    echo "saver view log lines (in-process Metal saver only): $(grep -c 'com.ncz-os.blackhole.saver' "$ev/log.txt")"
    grep 'com.ncz-os.blackhole.saver' "$ev/log.txt" | grep -E "init view|window=|first frame|frames=|willstop|didstart|occluded|stopAnimation|dealloc|failed" | cut -c1-300 | tail -40
    echo "sandbox denials: $(grep -c -i 'deny' "$ev/log.txt")"
    grep -i 'deny' "$ev/log.txt" | cut -c1-260 | sort | uniq -c | sort -rn | head -15
    echo "front-process refusals: $(grep -c 'Denying NCZ' "$ev/log.txt")"
    echo "display-sleep assertions held by the helper: $(grep -c 'PreventUserIdleDisplaySleep' "$ev/log.txt")"
    [ -s "$ev/screen.png" ] && echo "screenshot: $ev/screen.png (shows only the desktop picture when the terminal has no screen recording permission)"
} >> "$ev/summary.txt"
cat "$ev/summary.txt"
