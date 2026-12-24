# SPDX-License-Identifier: Apache-2.0
"""ncz-console-saver package: control metadata, layout, unit and maintscripts.

The daemon ships as its own Debian binary package so apt replaces the
hand-copied /usr/local/bin/ncz-console-saver on the fleet (that old build
loops ~350 times/s with an unplugged input device). These tests pin:

* debian/control declares ncz-console-saver and ncz-bh-console for amd64+arm64
  and the source build depends on cargo;
* the built .deb (built out of tree with tools/build-console-saver-deb.sh,
  skipped when cargo/dpkg-deb is unavailable) carries the binary in
  /usr/bin, the unit (ExecStart -> /usr/bin), the conffile
  /etc/ncz/console-saver.conf, and the preinst/postinst/prerm maintscripts;
* the unit has the Nice=10 / CPUQuota=20% spin backstop;
* the maintscripts only remove a stray /usr/local/bin binary when the old
  unit pointed at it and no package owns it, logging what they removed, and
  postinst enables/restarts the unit while prerm stops it.
"""

import json
import os
import pathlib
import platform
import shutil
import subprocess

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def _control_stanzas():
    """debian/control parsed into {package: {Field: value}} (continuations folded)."""
    text = (ROOT / "debian/control").read_text()
    stanzas, cur, last = [], {}, None
    for line in text.splitlines():
        if not line.strip():
            if cur:
                stanzas.append(cur)
                cur, last = {}, None
            continue
        if line[0] in " \t" and last is not None:
            cur[last] += "\n" + line.strip()
        else:
            key, _, val = line.partition(":")
            cur[key.strip()] = val.strip()
            last = key.strip()
    if cur:
        stanzas.append(cur)
    return stanzas


def _stanza(name):
    for s in _control_stanzas():
        if s.get("Package") == name:
            return s
    return None


def test_control_declares_console_saver_and_bh_console():
    saver = _stanza("ncz-console-saver")
    bh = _stanza("ncz-bh-console")
    assert saver is not None, "debian/control has no ncz-console-saver package"
    assert bh is not None, "debian/control has no ncz-bh-console package"
    for s in (saver, bh):
        assert s["Architecture"].split() == ["amd64", "arm64"]
    assert "ncz-bh-console" in saver["Depends"], "saver must depend on ncz-bh-console"


def test_source_depends_on_debian_rust_packages_and_rules_uses_system_registry():
    src = _control_stanzas()[0]
    deps = src["Build-Depends"]
    assert "cargo" in deps
    assert "librust-libc-dev" in deps, "libc must come from the Debian system registry"
    rules = (ROOT / "debian/rules").read_text()
    assert "tools/bh-console/saver" in rules, "rules does not build the saver crate"
    assert "--locked" in rules
    assert "--offline" not in rules, "cargo must use the system registry, not a local cache"
    assert "CARGO_NET_OFFLINE" not in rules
    assert '[source.crates-io]' in rules and 'replace-with = "debian"' in rules
    assert 'directory = "/usr/share/cargo/registry"' in rules


def test_unit_has_execstart_usr_bin_and_spin_backstop():
    unit = (ROOT / "tools/bh-console/saver/packaging/ncz-console-saver.service").read_text()
    lines = [l.strip() for l in unit.splitlines()]
    assert "ExecStart=/usr/bin/ncz-console-saver" in lines
    assert "Nice=10" in lines
    assert "CPUQuota=20%" in lines


def test_maintscripts_guard_the_stray_removal():
    pre = (ROOT / "debian/ncz-console-saver.preinst").read_text()
    post = (ROOT / "debian/ncz-console-saver.postinst").read_text()
    prerm = (ROOT / "debian/ncz-console-saver.prerm").read_text()
    for script in (pre, post):
        assert "/usr/local/bin/ncz-console-saver" in script
        assert "dpkg -S" in script, "must never delete a package-owned file"
        assert "ExecStart" in script, "must only remove it when the unit pointed there"
        assert "rm -f" in script and "removing stray" in script, "must log what it removed"
    assert "systemctl enable" in post and "deb-systemd-invoke restart" in post
    assert "systemctl stop" in prerm


def _native_arch():
    return subprocess.run(
        ["dpkg", "--print-architecture"], capture_output=True, text=True, check=True
    ).stdout.strip()


def _have_build_tools():
    cargo = shutil.which("cargo") or shutil.which("cargo", path=str(pathlib.Path.home() / ".cargo/bin"))
    return bool(cargo and shutil.which("dpkg-deb") and shutil.which("dpkg"))


@pytest.mark.skipif(not _have_build_tools(), reason="needs cargo, dpkg-deb and dpkg")
def test_built_deb_layout_and_metadata(tmp_path):
    out = tmp_path / "deb"
    proc = subprocess.run(
        ["sh", str(ROOT / "tools/build-console-saver-deb.sh"), str(out), _native_arch()],
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc.returncode == 0, proc.stderr[-4000:]
    debs = list(out.glob("ncz-console-saver_*.deb"))
    assert len(debs) == 1, f"expected one saver .deb, got {debs}"
    deb = debs[0]
    assert list(out.glob("ncz-bh-console_*.deb")), "bh-console dependency must be built too"

    listing = subprocess.run(
        ["dpkg-deb", "-c", str(deb)], capture_output=True, text=True, check=True
    ).stdout
    for path in (
        "./usr/bin/ncz-console-saver",
        "./usr/bin/ncz-hive-console",
        "./usr/lib/systemd/system/ncz-console-saver.service",
        "./etc/ncz/console-saver.conf",
    ):
        assert path in listing, f"{path} missing from the .deb"

    pkg = subprocess.run(
        ["dpkg-deb", "-f", str(deb), "Package"], capture_output=True, text=True, check=True
    ).stdout.strip()
    assert pkg == "ncz-console-saver"
    arch = subprocess.run(
        ["dpkg-deb", "-f", str(deb), "Architecture"], capture_output=True, text=True, check=True
    ).stdout.strip()
    assert arch == _native_arch()

    control_dir = subprocess.run(
        ["dpkg-deb", "--ctrl-tarfile", str(deb)],
        capture_output=True,
        check=True,
    ).stdout
    ctrl_names = subprocess.run(
        ["tar", "-tf", "-"], input=control_dir, capture_output=True, check=True
    ).stdout.decode()
    for name in ("preinst", "postinst", "prerm", "conffiles", "control"):
        assert f"./{name}" in ctrl_names, f"control member {name} missing from the .deb"

    # conffiles lists the config so upgrades keep a locally edited file.
    extracted = tmp_path / "x"
    subprocess.run(["dpkg-deb", "-x", str(deb), str(extracted)], check=True)
    ctrl = tmp_path / "ctrl"
    subprocess.run(["dpkg-deb", "-e", str(deb), str(ctrl)], check=True)
    assert (ctrl / "conffiles").read_text().strip() == "/etc/ncz/console-saver.conf"
    assert (extracted / "usr/bin/ncz-console-saver").exists()
    unit = (extracted / "usr/lib/systemd/system/ncz-console-saver.service").read_text()
    assert "ExecStart=/usr/bin/ncz-console-saver" in unit
    assert "Nice=10" in unit and "CPUQuota=20%" in unit


def test_built_deb_maintscripts_are_executable(tmp_path):
    # The stray-unit cleanup only runs if the maintainer scripts are shipped
    # with the executable bit; a 0644 preinst/postinst is silently skipped by
    # dpkg and the old /etc unit keeps overriding the packaged one.
    out = tmp_path / "deb"
    subprocess.run(
        ["sh", str(ROOT / "tools/build-console-saver-deb.sh"), str(out), _native_arch()],
        capture_output=True, text=True, check=True,
    )
    deb = next(out.glob("ncz-console-saver_*.deb"))
    ctrl = subprocess.run(
        ["dpkg-deb", "--ctrl-tarfile", str(deb)], capture_output=True, check=True
    ).stdout
    listing = subprocess.run(
        ["tar", "-tvf", "-"], input=ctrl, capture_output=True, check=True
    ).stdout.decode()
    for name in ("preinst", "postinst", "prerm"):
        line = next(l for l in listing.splitlines() if l.endswith(f" ./{name}"))
        assert line.startswith("-rwxr-xr-x"), f"{name} not executable: {line}"


def test_source_maintscripts_are_executable():
    for name in ("preinst", "postinst", "prerm"):
        path = ROOT / "debian" / f"ncz-console-saver.{name}"
        assert os.access(path, os.X_OK), f"{path} must be executable in the source tree"


# ---------------------------------------------------------------------------
# Maintainer scripts against a fake root.
#
# The scripts honor NCZ_SAVER_ROOT (default "/") as a root prefix so the
# cleanup rules can be run against a throwaway directory: a fake `dpkg` on
# PATH reports ownership only for the paths listed in $FAKE_OWNED, and a fake
# `systemctl` appends every call to $SYSTEMCTL_LOG.

ETC_UNIT = "etc/systemd/system/ncz-console-saver.service"
ETC_ASIDE = "etc/systemd/system/ncz-console-saver.service.dpkg-stray"
STRAY_BIN = "usr/local/bin/ncz-console-saver"
STRAY_EXEC = "/usr/local/bin/ncz-console-saver"


def _fake_tools(tmp_path):
    """Fake dpkg and systemctl placed on PATH for the maintscript runs."""
    bindir = tmp_path / "bin"
    bindir.mkdir(exist_ok=True)
    systemctl_log = tmp_path / "systemctl.log"
    dpkg = bindir / "dpkg"
    dpkg.write_text(
        "#!/bin/sh\n"
        "# dpkg -S: report owned only for paths listed in $FAKE_OWNED.\n"
        "for p in $FAKE_OWNED; do\n"
        "  if [ \"$1\" = -S ] && [ \"$2\" = \"$p\" ]; then echo \"$p: somepkg\"; exit 0; fi\n"
        "done\n"
        "exit 1\n"
    )
    dpkg.chmod(0o755)
    systemctl = bindir / "systemctl"
    systemctl.write_text(
        "#!/bin/sh\n"
        "echo \"$*\" >> \"$SYSTEMCTL_LOG\"\n"
        "exit 0\n"
    )
    systemctl.chmod(0o755)
    (bindir / "deb-systemd-invoke").symlink_to(systemctl)
    return bindir, systemctl_log


def _run_maintscript(script, action, root, bindir, systemctl_log, owned=()):
    import os

    env = dict(os.environ)
    env["PATH"] = f"{bindir}:{env.get('PATH', '')}"
    env["NCZ_SAVER_ROOT"] = str(root)
    env["SYSTEMCTL_LOG"] = str(systemctl_log)
    env["FAKE_OWNED"] = " ".join(str(o) for o in owned)
    proc = subprocess.run(
        ["sh", str(ROOT / "debian" / script), action],
        capture_output=True,
        text=True,
        env=env,
        check=False,
    )
    assert proc.returncode == 0, proc.stderr
    return proc


def _write_unit(path, execstart):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(f"[Service]\nExecStart={execstart}\n")


def _write_binary(path):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("#!/bin/sh\nexit 0\n")
    path.chmod(0o755)


def _fake_root(tmp_path):
    root = tmp_path / "root"
    (root / "run/systemd/system").mkdir(parents=True)
    bindir, slog = _fake_tools(tmp_path)
    return root, bindir, slog


def test_etc_stray_unit_and_binary_are_moved_aside_and_removed(tmp_path):
    root, bindir, slog = _fake_root(tmp_path)
    etc_unit = root / ETC_UNIT
    stray = root / STRAY_BIN
    _write_unit(etc_unit, STRAY_EXEC)
    _write_binary(stray)

    pre = _run_maintscript("ncz-console-saver.preinst", "install", root, bindir, slog)
    aside = root / ETC_ASIDE
    assert aside.exists(), "stray /etc unit must be moved aside"
    assert not etc_unit.exists(), "stray /etc unit must no longer be in place"
    assert not stray.exists(), "unowned stray binary must be removed"
    assert STRAY_EXEC in pre.stderr and "moved stray unit" in pre.stderr
    assert "removing stray" in pre.stderr, "must log the binary it removed"

    post = _run_maintscript("ncz-console-saver.postinst", "configure", root, bindir, slog)
    assert post.returncode == 0
    log = slog.read_text()
    assert "enable ncz-console-saver.service" in log
    assert "daemon-reload" in log
    assert "restart ncz-console-saver.service" in log


def test_postinst_alone_also_sets_aside_the_etc_stray(tmp_path):
    # A re-configure whose preinst did not run (or ran before the unit was
    # hand-installed) still moves the /etc override aside and removes the
    # stray binary.
    root, bindir, slog = _fake_root(tmp_path)
    etc_unit = root / ETC_UNIT
    stray = root / STRAY_BIN
    _write_unit(etc_unit, STRAY_EXEC)
    _write_binary(stray)

    _run_maintscript("ncz-console-saver.postinst", "configure", root, bindir, slog)
    assert (root / ETC_ASIDE).exists()
    assert not etc_unit.exists()
    assert not stray.exists()
    assert "daemon-reload" in slog.read_text()


def test_etc_unit_with_other_execstart_is_untouched(tmp_path):
    root, bindir, slog = _fake_root(tmp_path)
    etc_unit = root / ETC_UNIT
    stray = root / STRAY_BIN
    _write_unit(etc_unit, "/opt/custom/saver")
    _write_binary(stray)

    _run_maintscript("ncz-console-saver.preinst", "install", root, bindir, slog)
    warning = _run_maintscript("ncz-console-saver.postinst", "configure", root, bindir, slog)
    assert "can override" in warning.stderr
    assert "can shadow" in warning.stderr
    assert etc_unit.exists(), "a /etc unit with another ExecStart must be left alone"
    assert not (root / ETC_ASIDE).exists()
    assert stray.exists(), "binary untouched when no unit pointed at it"


def test_etc_unit_with_other_execstart_and_no_binary_is_untouched(tmp_path):
    root, bindir, slog = _fake_root(tmp_path)
    etc_unit = root / ETC_UNIT
    _write_unit(etc_unit, "/usr/bin/other-saver")

    _run_maintscript("ncz-console-saver.preinst", "install", root, bindir, slog)
    _run_maintscript("ncz-console-saver.postinst", "configure", root, bindir, slog)
    assert etc_unit.read_text() == "[Service]\nExecStart=/usr/bin/other-saver\n"
    assert not (root / ETC_ASIDE).exists()


def test_etc_stray_unit_with_arguments_is_moved_aside(tmp_path):
    # The hand-installed unit may carry options after the ExecStart path.
    root, bindir, slog = _fake_root(tmp_path)
    etc_unit = root / ETC_UNIT
    stray = root / STRAY_BIN
    _write_unit(etc_unit, STRAY_EXEC + " --verbose")
    _write_binary(stray)

    _run_maintscript("ncz-console-saver.preinst", "install", root, bindir, slog)
    assert (root / ETC_ASIDE).exists()
    assert not etc_unit.exists()
    assert not stray.exists()


def test_etc_stray_unit_owned_by_a_package_is_untouched(tmp_path):
    # A package-owned /etc unit that happens to point at the old path is not
    # the hand install's: it stays in place and its binary is not removed.
    root, bindir, slog = _fake_root(tmp_path)
    etc_unit = root / ETC_UNIT
    stray = root / STRAY_BIN
    _write_unit(etc_unit, STRAY_EXEC)
    _write_binary(stray)

    _run_maintscript(
        "ncz-console-saver.preinst", "install", root, bindir, slog, owned=(etc_unit,)
    )
    assert etc_unit.exists(), "a package-owned /etc unit must never be moved"
    assert not (root / ETC_ASIDE).exists()
    assert stray.exists(), "binary left alone while its unit is package-owned"


def test_etc_stray_unit_moves_aside_on_upgrade_and_postinst_succeeds(tmp_path):
    root, bindir, slog = _fake_root(tmp_path)
    etc_unit = root / ETC_UNIT
    stray = root / STRAY_BIN
    _write_unit(etc_unit, STRAY_EXEC)
    _write_binary(stray)

    _run_maintscript("ncz-console-saver.preinst", "upgrade", root, bindir, slog)
    post = _run_maintscript("ncz-console-saver.postinst", "configure", root, bindir, slog)
    assert post.returncode == 0
    assert not etc_unit.exists()
    assert (root / ETC_ASIDE).exists()
    assert not stray.exists()
    log = slog.read_text()
    assert "daemon-reload" in log
    assert "restart ncz-console-saver.service" in log


def test_package_owned_files_are_untouched(tmp_path):
    root, bindir, slog = _fake_root(tmp_path)
    etc_unit = root / ETC_UNIT
    stray = root / STRAY_BIN
    _write_unit(etc_unit, STRAY_EXEC)
    _write_binary(stray)

    _run_maintscript(
        "ncz-console-saver.preinst", "install", root, bindir, slog, owned=(etc_unit, stray)
    )
    _run_maintscript(
        "ncz-console-saver.postinst", "configure", root, bindir, slog, owned=(etc_unit, stray)
    )
    assert etc_unit.exists(), "package-owned /etc unit must not be moved"
    assert not (root / ETC_ASIDE).exists()
    assert stray.exists(), "package-owned binary must not be removed"


def test_owned_etc_unit_but_unowned_binary_is_left_alone(tmp_path):
    # The /etc unit is package-owned, so it stays in place and keeps pointing
    # at the binary: that binary is left alone too, even though no package
    # owns it (the unit was not ours to move aside).
    root, bindir, slog = _fake_root(tmp_path)
    etc_unit = root / ETC_UNIT
    stray = root / STRAY_BIN
    _write_unit(etc_unit, STRAY_EXEC)
    _write_binary(stray)

    _run_maintscript(
        "ncz-console-saver.preinst", "install", root, bindir, slog, owned=(etc_unit,)
    )
    assert etc_unit.exists()
    assert stray.exists()


def test_owned_stray_binary_is_untouched_even_when_unit_points_at_it(tmp_path):
    root, bindir, slog = _fake_root(tmp_path)
    etc_unit = root / ETC_UNIT
    stray = root / STRAY_BIN
    _write_unit(etc_unit, STRAY_EXEC)
    _write_binary(stray)

    _run_maintscript(
        "ncz-console-saver.preinst", "install", root, bindir, slog, owned=(stray,)
    )
    assert not etc_unit.exists(), "the unowned unit is still moved aside"
    assert (root / ETC_ASIDE).exists()
    assert stray.exists(), "a package-owned binary is never removed"


def test_lib_unit_execstart_stray_removes_binary(tmp_path):
    # A host whose hand-installed unit lived in /lib instead of /etc: the
    # binary is still removed when that unit's ExecStart pointed at it.
    root, bindir, slog = _fake_root(tmp_path)
    lib_unit = root / "lib/systemd/system/ncz-console-saver.service"
    stray = root / STRAY_BIN
    _write_unit(lib_unit, STRAY_EXEC)
    _write_binary(stray)

    _run_maintscript("ncz-console-saver.preinst", "install", root, bindir, slog)
    assert not stray.exists()


def test_no_unit_no_binary_removal(tmp_path):
    # The binary alone, with no unit anywhere pointing at it: untouched.
    root, bindir, slog = _fake_root(tmp_path)
    stray = root / STRAY_BIN
    _write_binary(stray)

    _run_maintscript("ncz-console-saver.preinst", "install", root, bindir, slog)
    assert stray.exists()


def test_upgrade_action_sets_aside_and_removes(tmp_path):
    root, bindir, slog = _fake_root(tmp_path)
    etc_unit = root / ETC_UNIT
    stray = root / STRAY_BIN
    _write_unit(etc_unit, STRAY_EXEC)
    _write_binary(stray)

    _run_maintscript("ncz-console-saver.preinst", "upgrade", root, bindir, slog)
    assert (root / ETC_ASIDE).exists()
    assert not etc_unit.exists()
    assert not stray.exists()


def test_prerm_upgrade_stashes_enabled_state_and_stops(tmp_path):
    root, bindir, slog = _fake_root(tmp_path)
    _run_maintscript("ncz-console-saver.prerm", "upgrade", root, bindir, slog)
    assert (root / "var/lib/ncz-console-saver/was-enabled").exists()
    assert "stop ncz-console-saver.service" in slog.read_text()


def test_postinst_honors_disabled_upgrade_seed(tmp_path):
    root, bindir, slog = _fake_root(tmp_path)
    seed = root / "var/lib/ncz-console-saver/was-enabled"
    seed.parent.mkdir(parents=True)
    seed.write_text("0\n")
    _run_maintscript("ncz-console-saver.postinst", "configure", root, bindir, slog)
    assert slog.read_text().splitlines() == [
        "daemon-reload", "disable ncz-console-saver.service"
    ]
    assert not seed.exists()


@pytest.mark.parametrize("script, action", [("preinst", "upgrade"), ("postinst", "configure")])
def test_symlinked_stray_unit_is_set_aside(tmp_path, script, action):
    root, bindir, slog = _fake_root(tmp_path)
    target = root / "opt/hand-installed.service"
    _write_unit(target, STRAY_EXEC)
    unit = root / ETC_UNIT
    unit.parent.mkdir(parents=True)
    unit.symlink_to(target)
    _write_binary(root / STRAY_BIN)
    _run_maintscript(f"ncz-console-saver.{script}", action, root, bindir, slog)
    assert not unit.is_symlink()
    assert (root / ETC_ASIDE).readlink() == target
    assert target.is_file()
    assert not (root / STRAY_BIN).exists()


def test_systemd_mask_and_local_binary_are_respected(tmp_path):
    root, bindir, slog = _fake_root(tmp_path)
    unit = root / ETC_UNIT
    unit.parent.mkdir(parents=True)
    unit.symlink_to("/dev/null")
    _write_unit(root / "lib/systemd/system/ncz-console-saver.service", STRAY_EXEC)
    _write_binary(root / STRAY_BIN)
    result = _run_maintscript("ncz-console-saver.postinst", "configure", root, bindir, slog)
    assert unit.readlink() == pathlib.Path("/dev/null")
    assert (root / STRAY_BIN).is_file()
    assert f"local unit or drop-in {unit} remains" in result.stderr


def test_prerm_remove_disables_only_when_systemd_is_running(tmp_path):
    root, bindir, slog = _fake_root(tmp_path)
    _run_maintscript("ncz-console-saver.prerm", "remove", root, bindir, slog)
    assert "disable ncz-console-saver.service" in slog.read_text()


def test_existing_aside_file_is_not_overwritten(tmp_path):
    # A stale .dpkg-stray file from an earlier run is kept; the newly moved
    # unit goes to the next free name instead.
    root, bindir, slog = _fake_root(tmp_path)
    etc_unit = root / ETC_UNIT
    stray = root / STRAY_BIN
    _write_unit(etc_unit, STRAY_EXEC)
    _write_binary(stray)
    aside = root / ETC_ASIDE
    aside.parent.mkdir(parents=True, exist_ok=True)
    aside.write_text("[Service]\nExecStart=/usr/bin/other-saver\n")

    _run_maintscript("ncz-console-saver.preinst", "install", root, bindir, slog)
    assert aside.read_text() == "[Service]\nExecStart=/usr/bin/other-saver\n"
    assert (root / (ETC_ASIDE + ".1")).exists(), "moved unit takes the next free name"
    assert not stray.exists()


def test_aside_unit_from_earlier_run_still_removes_the_stray(tmp_path):
    # The /etc unit was moved aside on a previous run; the binary is still
    # present. remove_stray finds the aside unit without needing /etc back.
    root, bindir, slog = _fake_root(tmp_path)
    aside = root / ETC_ASIDE
    _write_unit(aside, STRAY_EXEC)
    _write_binary(root / STRAY_BIN)

    _run_maintscript("ncz-console-saver.postinst", "configure", root, bindir, slog)
    assert not (root / STRAY_BIN).exists()


def _lock_libc(path):
    """Return (version, checksum) for the libc stanza of a Cargo.lock."""
    text = path.read_text()
    version = checksum = None
    in_libc = False
    for line in text.splitlines():
        s = line.strip()
        if s == "[[package]]":
            in_libc = False
        elif s == 'name = "libc"':
            in_libc = True
        elif in_libc and s.startswith("version = "):
            version = s.split('"')[1]
        elif in_libc and s.startswith("checksum = "):
            checksum = s.split('"')[1]
            break
    return version, checksum


def test_cargo_lock_pins_the_debian_registry_libc_and_its_checksum():
    """The lock must match what the Debian system registry actually ships.

    The Debian directory source reports the ``package`` field of the crate's
    .cargo-checksum.json as the crate checksum. On Debian's librust-libc-dev
    that field is the literal "Could not get crate checksum", so the lock must
    carry the same string for a --locked build to accept the directory source;
    a crates.io SHA-256 there would be rejected.
    """
    registry = pathlib.Path("/usr/share/cargo/registry")
    for lock in (
        ROOT / "tools/bh-console/rust/Cargo.lock",
        ROOT / "tools/bh-console/saver/Cargo.lock",
    ):
        version, checksum = _lock_libc(lock)
        assert version, f"{lock} has no libc version"
        assert checksum, f"{lock} has no libc checksum"
        crate = registry / f"libc-{version}"
        if not crate.is_dir():
            pytest.skip(f"libc-{version} is not installed in {registry}")
        shipped = json.loads((crate / ".cargo-checksum.json").read_text())["package"]
        assert checksum == shipped, (
            f"{lock} checksum {checksum!r} does not match the registry's {shipped!r}"
        )
