# TOOLS.md - test-host helpers

Notes for contributors who run the hardware test and capture tools in `tools/`
against their own machines. Nothing about a particular lab is stored in this
repository: hosts, logins and paths come from the environment, and logins are
by ssh key only. No script reads, stores or passes a password on a command line.

## Configuring test hosts

| Variable | Used by | Meaning |
|---|---|---|
| `NCZ_TEST_HOSTS_FILE` | `tools/host-test.sh`, single-host scripts via `NCZ_TEST_HOST`, `tools/gen-host-results-md.py` (section order only) | Path of a hosts file, one host per line. |
| `NCZ_TEST_HOST` | `classics-fidelity/*`, `blackhole-eval/bhrender.sh` | Alias of the host (a line of the hosts file) a single-host script uses. |
| `NCZ_REMOTE_USER`, `NCZ_REMOTE_HOST` | the same single-host scripts | Login and address given directly, instead of `NCZ_TEST_HOST`. |
| `NCZ_SSH_OPTS` | all scripts that call `ssh` or `scp` | Options for `ssh`/`scp`. Default: `-o BatchMode=yes -o StrictHostKeyChecking=accept-new -o ConnectTimeout=10`. |
| `NCZ_TEST_WORKDIR` | `classics-fidelity/*` | Local scratch root (default `$HOME/build-tmp`). |
| `NCZ_BLACKHOLE_BIN` | `bh-sweep.sh` | The `blackhole_gles3` binary to run (default `~/ncz-screensavers/build/blackhole_gles3`). |
| `HOST_TEST_SSH` | `host-test.sh` | Command prefix that replaces the whole ssh transport: `$HOST_TEST_SSH <alias> <remote command...>`. |
| `HT_SUDO_PW`, `HT_SUDO_PROMPT=1` | `host-test.sh` | The agent's sudo secret: taken from the environment, or typed at a hidden prompt. Forwarded on stdin only. |

A script that needs a host and finds none stops with exit status 2 and a message
that names the missing variable.

The hosts file has one `ALIAS USER ADDRESS ARCH` line per host. `ARCH` is
`amd64` or `arm64`; blank lines and text after `#` are ignored. Example, with
addresses from the RFC 5737 documentation range:

```
# alias   user    address      arch
host-a    tester  192.0.2.10   amd64
host-b    tester  192.0.2.11   arm64
```

```sh
export NCZ_TEST_HOSTS_FILE=$HOME/.config/ncz-test-hosts
tools/host-test.sh --host host-a --deb-amd64 ncz-screensavers_amd64.deb
NCZ_TEST_HOST=host-a tools/classics-fidelity/capture-classics.sh voronoi classic 1
```

The shared parsing lives in `tools/ncz-test-hosts.sh`; the helper scripts source it.
Each host must accept your ssh key (or agent) for the configured user.

## The tools

- `tools/host-test.sh` runs `tools/host-test-agent.py` on each configured host inside
  the user's real Wayland session and pulls `results.json`, screenshots and logs back.
  `tools/gen-host-results-md.py` turns a set of result directories into a Markdown
  report. See `docs/LAUNCHER-DESIGN.md`.
- `tools/host-lock.sh` is an exclusive lock for a shared host. Take it before any
  timed run on a machine that other people or jobs use; concurrent renderers split
  the GPU and make any frame-rate judgement meaningless.
- `tools/classics-fidelity/` captures and compares the ported classics on one test host.
- `tools/blackhole-eval/` renders and measures Black Hole modes; `tools/bh-sweep.sh`
  captures seeded launches on the host it runs on.

## Working on a remote test host

Wrap every call in a hard timeout; if one times out, note it and move on instead of
retrying blindly:

```sh
remote() {
  timeout "${NCZ_REMOTE_TIMEOUT:-60}" ssh ${NCZ_SSH_OPTS:--o BatchMode=yes -o ConnectTimeout=10} \
    "$NCZ_REMOTE_USER@$NCZ_REMOTE_HOST" "$@"
}
```

### Cleanup gate before you report

After any renderer work on any host, check that nothing you started is still running:

```sh
pgrep -a -f "_gles3"                          # local
remote 'pgrep -a -f "_gles3"; echo END_REMOTE'
```

If a renderer you started is still alive, kill it by full PID, not by `pkill -f`: the
pattern also matches the shell whose command line contains it.

### Known hazards

1. **`mapscroller_gles3` can wedge and never exit.** Exclude it from sweeps, or enforce
   a hard per-target `timeout`.
2. **`/tmp` is often a tmpfs and fills.** Once full, `fwrite` reports success while
   files land 0 bytes long, which reads as "black frames". Capture into a work
   directory on disk (for example `~/build-tmp/`) and check headroom before a large
   sweep: `remote 'df -h ~/build-tmp /tmp'`.
3. **Use the compositor that is already running.** For headless capture use its
   existing `wayland-0` socket under `/run/user/$(id -u)`; do not start a second
   compositor.
4. **A clone on the test host can be stale.** Sync it to the branch under test and
   rebuild (`ninja -C build blackhole_gles3`) before any build or capture work.

### Capturing one seeded Black Hole launch

```sh
RUN_DIR=~/build-tmp/bh-launch-<label>
mkdir -p "$RUN_DIR"
remote "NCZ_BLACKHOLE_SEED=<seed> NCZ_FRAME_DUMP=$RUN_DIR \
        timeout <N>s ~/ncz-screensavers/build/blackhole_gles3 \
        >$RUN_DIR/launch.stderr 2>&1"
# Frames 4 + every 60th land as <RUN_DIR>/frame_<8hex>.png
# The [diag] blackhole line lands in launch.stderr
```

Copy both back for inspection, then run the cleanup gate.
