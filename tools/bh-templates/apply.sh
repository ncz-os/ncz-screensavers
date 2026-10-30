#!/bin/bash
# apply.sh <templates.json> <id>  -- make a template the live screensaver look
set -eu
J=${1:?}; ID=${2:?}
export XDG_RUNTIME_DIR=/run/user/$(id -u)
export GSETTINGS_SCHEMA_DIR=/opt/singularity/share/glib-2.0/schemas
OPTS=$(python3 - "$J" "$ID" <<'PY'
import json, sys
d=json.load(open(sys.argv[1]))
t=next(x for x in d["templates"] if x["id"]==sys.argv[2])
pairs=", ".join(f"'{k}': '{v}'" for k,v in t["options"].items())
print("{'blackhole_gles3': {" + pairs + "}}")
PY
)
gsettings set dev.ncz.screensaver hack-options "$OPTS"
systemctl --user restart ncz-screensaver-idled.service 2>/dev/null || true
sleep 2; pkill -f "ncz-screensavers/[b]lackhole_gles3" 2>/dev/null || true
printf 'applied %s: %s\n' "$ID" "$(gsettings get dev.ncz.screensaver hack-options 2>/dev/null | grep -v 'GLib-GIO\|dconf' | head -1)"
