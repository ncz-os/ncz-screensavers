#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# The idle daemon against a real compositor, delegated mode: with the shell's
# screen lock off it runs its own saver and locks nothing; turning the lock on
# and off again while it runs changes the plan. Skips (77) without labwc.
# usage: test-idled-lock-off.sh /path/to/ncz-screensaver-idled
set -eu
BIN=$(readlink -f "${1:?usage: $0 IDLED_BINARY}")
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
command -v labwc >/dev/null 2>&1 || { echo "SKIP: no labwc"; exit 77; }
T=$(mktemp -d)
COMP=''
DAEMON=''
cleanup() {
    [ -z "$DAEMON" ] || kill "$DAEMON" 2>/dev/null || true
    [ -z "$COMP" ] || kill "$COMP" 2>/dev/null || true
    wait 2>/dev/null || true
    rm -rf "$T"
}
trap cleanup EXIT
mkdir -p "$T/schemas" "$T/cfg/labwc" "$T/run" "$T/bin"
chmod 700 "$T/run"
cp "$ROOT/config/dev.ncz.screensaver.gschema.xml" "$T/schemas/"
cat > "$T/schemas/dev.sinty.lockscreen.gschema.xml" <<'XML'
<schemalist>
  <schema id="dev.sinty.lockscreen" path="/dev/sinty/lockscreen/">
    <key name="lock-on-suspend" type="b"><default>true</default></key>
    <key name="lock-enabled" type="b"><default>false</default></key>
    <key name="idle-delay" type="i"><default>2</default></key>
  </schema>
</schemalist>
XML
glib-compile-schemas "$T/schemas"
# Stand-ins that only record how the daemon called them.
for n in ncz-screensaver lock; do
    printf '#!/bin/sh\necho "%s $*" >> "%s/calls"\n' "$n" "$T" > "$T/bin/$n"
    chmod +x "$T/bin/$n"
done
: > "$T/calls"
export PATH="$T/bin:$PATH" XDG_RUNTIME_DIR="$T/run" XDG_CONFIG_HOME="$T/cfg"
export GSETTINGS_BACKEND=keyfile GSETTINGS_SCHEMA_DIR="$T/schemas"
export NCZ_LOCKSAVER_ENABLE=1 NCZ_LOCK_CMD="$T/bin/lock" DBUS_SESSION_BUS_ADDRESS="unix:path=$T/nobus"
unset WAYLAND_DISPLAY WAYLAND_SOCKET DISPLAY
gsettings set dev.ncz.screensaver mode one
gsettings set dev.ncz.screensaver hack-idle-delay 2
WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 WLR_RENDERER=pixman \
    labwc -C "$T/cfg/labwc" >"$T/labwc.log" 2>&1 &
COMP=$!
i=0
while [ ! -S "$T/run/wayland-0" ]; do
    i=$((i + 1))
    [ "$i" -lt 100 ] || { echo "SKIP: headless labwc did not start"; exit 77; }
    sleep 0.1
done
WAYLAND_DISPLAY=wayland-0 "$BIN" --verbose >"$T/daemon.log" 2>&1 &
DAEMON=$!
fail=0
expect() { # name, pattern, file
    i=0
    while ! grep -q -- "$2" "$3" 2>/dev/null; do
        i=$((i + 1))
        if [ "$i" -ge 80 ]; then echo "FAIL $1"; fail=1; return; fi
        sleep 0.1
    done
    echo "PASS $1"
}
state="$T/run/ncz-screensaver/idled.json"
expect "lock off: own saver, no lock timer" '"saver":2,"lock":null' "$state"
expect "lock off: saver started when idle" '^ncz-screensaver start --idle' "$T/calls"
if grep -q '^lock' "$T/calls"; then echo "FAIL lock off: something locked"; fail=1; else echo "PASS lock off: nothing locked"; fi
: > "$T/calls"
gsettings set dev.sinty.lockscreen lock-enabled true
expect "lock turned on at runtime: saver timer dropped" '"saver":null,"lock":null' "$state"
expect "lock turned on at runtime: running saver stopped" '^ncz-screensaver stop' "$T/calls"
: > "$T/calls"
gsettings set dev.sinty.lockscreen lock-enabled false
expect "lock turned off again: own saver back" '"saver":2,"lock":null' "$state"
expect "lock turned off again: saver started" '^ncz-screensaver start --idle' "$T/calls"
[ "$fail" = 0 ] || { cat "$T/daemon.log" "$T/calls"; }
exit $fail
