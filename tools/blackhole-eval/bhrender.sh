#!/bin/bash
# usage: BH_REMOTE=user@host [SSH_PREFIX=<auth wrapper>] bhrender.sh <local-repo-with-build-amd64> ; renders modes on the remote lab host
#
# Authentication: normal ssh configuration (keys, agent, ~/.ssh/config) unless
# SSH_PREFIX is set. Callers that used to rely on the old password-only default
# now pass a password wrapper in SSH_PREFIX that reads the password from the
# environment (never a literal; migration note in TOOLS.md); with a prefix,
# public-key auth is switched off so the wrapper's password is the one used.
# ssh and scp get the same options.
set -u
: "${BH_REMOTE:=${REMOTE_USER:+${REMOTE_USER}@${REMOTE_HOST:?set REMOTE_HOST with REMOTE_USER}}}"
: "${BH_REMOTE:?set BH_REMOTE=user@host (or REMOTE_USER and REMOTE_HOST)}"
FAILED=0
AUTH_OPTS=()
if [ -n "${SSH_PREFIX:-}" ]; then
    AUTH_OPTS=(-o PubkeyAuthentication=no -o IdentityAgent=none -o IdentitiesOnly=yes -o PreferredAuthentications=password -o NumberOfPasswordPrompts=1)
fi
# shellcheck disable=SC2206  # SSH_PREFIX is a command prefix, split on purpose
P=(${SSH_PREFIX:-} ssh -o StrictHostKeyChecking=no ${AUTH_OPTS[@]+"${AUTH_OPTS[@]}"} "$BH_REMOTE")
SRC=${1:?local repo dir}
rm -rf bhstage && mkdir -p bhstage/vendor/blackhole
cp $SRC/build-amd64/blackhole_gles3 bhstage/
cp $SRC/vendor/blackhole/blackhole.frag bhstage/vendor/blackhole/
"${P[@]}" 'rm -rf ~/bhtest && mkdir -p ~/bhtest' || { echo "bhrender: cannot reach $BH_REMOTE" >&2; exit 1; }
${SSH_PREFIX:-} scp -o StrictHostKeyChecking=no ${AUTH_OPTS[@]+"${AUTH_OPTS[@]}"} -q -r bhstage/* $BH_REMOTE:bhtest/ || { echo "bhrender: upload failed" >&2; exit 1; }
for mode in ${MODES:-stylized kipthorne faithful}; do
 for seed in ${SEEDS:-7}; do
  "${P[@]}" "cd ~/bhtest && export XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=wayland-0 && rm -rf out_${mode}_$seed && NCZ_BLACKHOLE_COLORS=$mode NCZ_BLACKHOLE_SEED=$seed NCZ_FRAME_DUMP=out_${mode}_$seed timeout --kill-after=2 12 ./blackhole_gles3 > out_${mode}_$seed.log 2>&1; echo rc=\$?; ls out_${mode}_$seed | head -20; grep -ci 'error' out_${mode}_$seed.log || true" || FAILED=1
 done
done
mkdir -p shots
${SSH_PREFIX:-} scp -o StrictHostKeyChecking=no ${AUTH_OPTS[@]+"${AUTH_OPTS[@]}"} -q -r $BH_REMOTE:bhtest/out_* shots/ || FAILED=1
ls shots
exit $FAILED
