#!/bin/bash
# sweep-classics.sh : run all 12 classics through a fixed set of variants on
# the lab host, write captures and metrics.
#
# Usage: sweep-classics.sh [variant-list]
#   variant-list defaults to "classic enhanced ablate-bloom0 ablate-aa0
#   ablate-bloom-aa0".  Use "all" for that list plus classic-half and
#   classic-quarter (which test render-scale).
#
# Each variant is captured for every hack at seed=1, with a 5-second timed
# dump.  The PNGs are normalised locally; metrics are computed on the lab host.
#
# Required environment (the sweep fails at once, exit 2, when either is unset or empty):
#   REMOTE_USER, REMOTE_HOST   the lab host login and address.
# Optional:
#   SSH_PREFIX                 an auth wrapper for password hosts, for example
#                              a command that reads the password from the
#                              environment (see TOOLS.md; never a literal
#                              password). Unset: normal ssh configuration
#                              (keys, agent) is used.
# Exit status: 0 only when every capture saved frames; 1 when any capture failed
# (the failed hack/variant pairs are listed at the end).
set -u
set -o pipefail

for required in REMOTE_USER REMOTE_HOST; do
    if [ -z "${!required:-}" ]; then
        echo "sweep-classics: $required is not set (lab host login/address); see the header of this script" >&2
        exit 2
    fi
done

ROOT="$HOME/build-tmp/classics-fidelity"
HACKS=(voronoi gravitywell hexstrut cubestorm crackberg cityflow noof geodesic gibson hypertorus klein projectiveplane)
# For the upstream (non-ported) hacks, only classic (default) makes sense; the
# "enhanced" / ablate variants target the shader-engine ports.

VARIANTS_DEFAULT=(classic enhanced ablate-bloom0 ablate-aa0 ablate-bloom-aa0)
VARIANTS_ALL=("${VARIANTS_DEFAULT[@]}" classic-half classic-quarter)
VARIANTS="${1:-${VARIANTS_DEFAULT[*]}}"
read -r -a VARIANT_ARR <<< "$VARIANTS"
echo "variants: ${VARIANT_ARR[*]}"

CAPTURE="$(cd "$(dirname "$0")" && pwd)/capture-classics.sh"
mkdir -p "${ROOT}/captures" "${ROOT}/metrics" "${ROOT}/logs"

start=$(date +%s)
n=0
failed=()
total=$(( ${#HACKS[@]} * ${#VARIANT_ARR[@]} ))
for hack in "${HACKS[@]}"; do
    for variant in "${VARIANT_ARR[@]}"; do
        # Skip non-applicable variants for the upstream (non-ported) hacks.
        case "$hack" in
            hypertorus|klein|projectiveplane)
                if [ "$variant" != "classic" ]; then continue; fi ;;
        esac
        n=$((n+1))
        printf "[sweep %d/%d] %s / %s / seed=1 ...\n" "$n" "$total" "$hack" "$variant"
        # Tee the output to logs so we have a record even if the script dies
        if ! "$CAPTURE" "$hack" "$variant" 1 2>&1 | tee -a "${ROOT}/logs/sweep.log"; then
            failed+=("$hack/$variant")
            echo "[sweep] FAILED: $hack / $variant" >&2
        fi
        # short pause between captures (let the compositor breathe)
        sleep 0.5
    done
done
end=$(date +%s)
echo "sweep finished in $((end-start))s: $n captures, ${#failed[@]} failed"
if [ "${#failed[@]}" -gt 0 ]; then
    echo "failed: ${failed[*]}" >&2
    exit 1
fi
