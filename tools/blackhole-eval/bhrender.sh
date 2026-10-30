#!/bin/bash
# usage: bhrender.sh <local-repo-with-build-amd64> ; renders the colour modes on a test host.
# The host comes from NCZ_TEST_HOST (alias in NCZ_TEST_HOSTS_FILE) or from NCZ_REMOTE_USER and
# NCZ_REMOTE_HOST; login is by ssh key (see tools/ncz-test-hosts.sh and TOOLS.md).
set -u
NCZ_TOOL=bhrender
# shellcheck source=tools/ncz-test-hosts.sh
. "$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/ncz-test-hosts.sh"
ncz_remote_select
P="ssh ${NCZ_SSH_OPTS} ${NCZ_REMOTE_USER}@${NCZ_REMOTE_HOST}"
SRC=${1:?local repo dir}
rm -rf bhstage && mkdir -p bhstage/vendor/blackhole
cp $SRC/build-amd64/blackhole_gles3 bhstage/
cp $SRC/vendor/blackhole/blackhole.frag bhstage/vendor/blackhole/
$P 'rm -rf ~/bhtest && mkdir -p ~/bhtest'
scp ${NCZ_SSH_OPTS} -q -r bhstage/* ${NCZ_REMOTE_USER}@${NCZ_REMOTE_HOST}:bhtest/
for mode in ${MODES:-stylized kipthorne faithful}; do
 for seed in ${SEEDS:-7}; do
  $P "cd ~/bhtest && export XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=wayland-0 && rm -rf out_${mode}_$seed && NCZ_BLACKHOLE_COLORS=$mode NCZ_BLACKHOLE_SEED=$seed NCZ_FRAME_DUMP=out_${mode}_$seed timeout --kill-after=2 12 ./blackhole_gles3 > out_${mode}_$seed.log 2>&1; echo rc=\$?; ls out_${mode}_$seed | head -20; grep -ci 'error' out_${mode}_$seed.log"
 done
done
mkdir -p shots
scp ${NCZ_SSH_OPTS} -q -r ${NCZ_REMOTE_USER}@${NCZ_REMOTE_HOST}:bhtest/out_* shots/ 
ls shots
