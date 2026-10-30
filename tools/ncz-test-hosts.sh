#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# ncz-test-hosts.sh - test-host configuration shared by the helper scripts
# (host-test.sh, classics-fidelity/*, blackhole-eval/bhrender.sh).  Source it; do not run it.
#
# Nothing about a lab is stored in this repository.  Hosts come from the environment:
#
#   NCZ_TEST_HOSTS_FILE   path of a hosts file, one host per line:
#                             ALIAS USER ADDRESS ARCH
#                         ARCH is amd64 or arm64.  Blank lines and text after '#' are ignored.
#                         Example (RFC 5737 documentation addresses):
#                             host-a  tester  192.0.2.10  amd64
#                             host-b  tester  192.0.2.11  arm64
#   NCZ_TEST_HOST         alias of the single host a script that needs one should use.
#   NCZ_REMOTE_USER, NCZ_REMOTE_HOST
#                         alternative to NCZ_TEST_HOST for single-host scripts: login name and
#                         address given directly, no hosts file needed.
#   NCZ_SSH_OPTS          ssh/scp options; the default is key-based, non-interactive login
#                         (BatchMode, host keys recorded on first use).  No password is ever
#                         read, stored or passed on a command line: use an ssh key or agent.
#   NCZ_TEST_WORKDIR      local scratch root for the capture scripts (default $HOME/build-tmp).
#
# Every helper exits with status 2 and a message naming the missing variable when its
# configuration is absent.

: "${NCZ_SSH_OPTS:=-o BatchMode=yes -o StrictHostKeyChecking=accept-new -o ConnectTimeout=10}"

ncz_die() {
    echo "${NCZ_TOOL:-ncz-test}: $*" >&2
    exit 2
}

# ncz_hosts_load: fill NCZ_HOST_ORDER (aliases in file order) and the NCZ_HOST_USER,
# NCZ_HOST_ADDR and NCZ_HOST_ARCH maps from $NCZ_TEST_HOSTS_FILE.
ncz_hosts_load() {
    local f="${NCZ_TEST_HOSTS_FILE:-}" line alias user addr arch rest n=0
    [ -n "$f" ] || ncz_die "NCZ_TEST_HOSTS_FILE is not set (one 'ALIAS USER ADDRESS ARCH' line per test host; see TOOLS.md)"
    [ -r "$f" ] || ncz_die "NCZ_TEST_HOSTS_FILE=$f is not a readable file"
    declare -gA NCZ_HOST_USER=() NCZ_HOST_ADDR=() NCZ_HOST_ARCH=()
    NCZ_HOST_ORDER=()
    while IFS= read -r line || [ -n "$line" ]; do
        n=$((n + 1))
        line="${line%%#*}"
        read -r alias user addr arch rest <<< "$line"
        [ -n "$alias" ] || continue
        if [ -z "$user" ] || [ -z "$addr" ] || [ -z "$arch" ] || [ -n "$rest" ]; then
            ncz_die "$f:$n: expected 'ALIAS USER ADDRESS ARCH'"
        fi
        case "$arch" in
            amd64|arm64) ;;
            *) ncz_die "$f:$n: ARCH must be amd64 or arm64, got '$arch'" ;;
        esac
        if [ -n "${NCZ_HOST_ADDR[$alias]:-}" ]; then
            ncz_die "$f:$n: duplicate alias '$alias'"
        fi
        NCZ_HOST_USER[$alias]="$user"
        NCZ_HOST_ADDR[$alias]="$addr"
        NCZ_HOST_ARCH[$alias]="$arch"
        NCZ_HOST_ORDER+=("$alias")
    done < "$f"
    [ "${#NCZ_HOST_ORDER[@]}" -gt 0 ] || ncz_die "$f lists no hosts"
}

# ncz_remote_select: set NCZ_REMOTE_USER and NCZ_REMOTE_HOST for a single-host script.
ncz_remote_select() {
    if [ -n "${NCZ_TEST_HOST:-}" ]; then
        ncz_hosts_load
        [ -n "${NCZ_HOST_ADDR[$NCZ_TEST_HOST]:-}" ] ||
            ncz_die "NCZ_TEST_HOST=$NCZ_TEST_HOST is not listed in $NCZ_TEST_HOSTS_FILE"
        NCZ_REMOTE_USER="${NCZ_HOST_USER[$NCZ_TEST_HOST]}"
        NCZ_REMOTE_HOST="${NCZ_HOST_ADDR[$NCZ_TEST_HOST]}"
    elif [ -z "${NCZ_REMOTE_USER:-}" ] || [ -z "${NCZ_REMOTE_HOST:-}" ]; then
        ncz_die "no test host configured: set NCZ_TEST_HOST (alias from NCZ_TEST_HOSTS_FILE) or both NCZ_REMOTE_USER and NCZ_REMOTE_HOST"
    fi
}
