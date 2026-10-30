# SPDX-License-Identifier: Apache-2.0
"""The test-host helper scripts take their hosts from the environment.

No lab address, login or password may live in the tree: host-test.sh reads
NCZ_TEST_HOSTS_FILE, the single-host capture scripts read NCZ_TEST_HOST (or
NCZ_REMOTE_USER and NCZ_REMOTE_HOST), and all of them stop with a message that
names the missing variable when it is unset.
"""

from __future__ import annotations

import os
import re
import subprocess
from pathlib import Path

import pytest

TOOLS = Path(__file__).resolve().parent.parent
CONFIG_VARS = (
    "NCZ_TEST_HOSTS_FILE",
    "NCZ_TEST_HOST",
    "NCZ_REMOTE_USER",
    "NCZ_REMOTE_HOST",
    "HOST_TEST_SSH",
)

# RFC 1918 ranges (the same three the public-readiness scan flags).
PRIVATE_ADDR = re.compile(
    r"\b(?:192\.168\.\d{1,3}\.\d{1,3}|10\.\d{1,3}\.\d{1,3}\.\d{1,3}"
    r"|172\.(?:1[6-9]|2\d|3[01])\.\d{1,3}\.\d{1,3})\b"
)


def _run(args, env_extra=None, cwd=None):
    env = {k: v for k, v in os.environ.items() if k not in CONFIG_VARS}
    env.update(env_extra or {})
    return subprocess.run(
        ["bash", *map(str, args)],
        env=env,
        cwd=cwd,
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )


@pytest.fixture
def hosts_file(tmp_path):
    f = tmp_path / "hosts"
    f.write_text(
        "# alias user address arch\n"
        "host-a tester 192.0.2.10 amd64\n"
        "\n"
        "host-b tester 192.0.2.11 arm64  # arm board\n"
    )
    return f


def test_host_test_needs_hosts_file():
    r = _run([TOOLS / "host-test.sh", "--dry-run"])
    assert r.returncode == 2
    assert "NCZ_TEST_HOSTS_FILE is not set" in r.stderr


def test_host_test_help_works_without_configuration():
    r = _run([TOOLS / "host-test.sh", "--help"])
    assert r.returncode == 0
    assert "usage: host-test.sh" in r.stdout


def test_host_test_lists_hosts_from_file(hosts_file, tmp_path):
    r = _run(
        [TOOLS / "host-test.sh", "--dry-run", "--results", tmp_path / "out"],
        {"NCZ_TEST_HOSTS_FILE": str(hosts_file)},
    )
    assert r.returncode == 0, r.stderr
    assert "[host-a] arch=amd64" in r.stdout
    assert "[host-b] arch=arm64" in r.stdout


def test_host_test_selects_one_host_and_rejects_unknown(hosts_file, tmp_path):
    env = {"NCZ_TEST_HOSTS_FILE": str(hosts_file)}
    ok = _run(
        [
            TOOLS / "host-test.sh",
            "--dry-run",
            "--host",
            "host-b",
            "--results",
            tmp_path / "o",
        ],
        env,
    )
    assert ok.returncode == 0, ok.stderr
    assert "[host-a]" not in ok.stdout
    bad = _run(
        [
            TOOLS / "host-test.sh",
            "--dry-run",
            "--host",
            "nope",
            "--results",
            tmp_path / "o",
        ],
        env,
    )
    assert bad.returncode != 0
    assert "unknown host nope" in bad.stderr


def test_host_file_with_bad_arch_is_rejected(tmp_path):
    f = tmp_path / "hosts"
    f.write_text("host-a tester 192.0.2.10 mips\n")
    r = _run([TOOLS / "host-test.sh", "--dry-run"], {"NCZ_TEST_HOSTS_FILE": str(f)})
    assert r.returncode == 2
    assert "ARCH must be amd64 or arm64" in r.stderr


@pytest.mark.parametrize(
    "script,args",
    [
        ("classics-fidelity/capture-classics.sh", ["voronoi", "classic", "1"]),
        ("classics-fidelity/capture-upstream.sh", ["klein", "classic"]),
        ("classics-fidelity/make-contact-sheet.sh", []),
        ("classics-fidelity/make-upstream-sheets.sh", []),
        ("blackhole-eval/bhrender.sh", ["."]),
    ],
)
def test_single_host_scripts_need_a_host(script, args, tmp_path):
    r = _run([TOOLS / script, *args], {"HOME": str(tmp_path)}, cwd=tmp_path)
    assert r.returncode == 2
    assert "NCZ_TEST_HOST" in r.stderr
    assert "NCZ_REMOTE_HOST" in r.stderr


def test_single_host_alias_must_exist_in_hosts_file(hosts_file, tmp_path):
    r = _run(
        [TOOLS / "classics-fidelity/capture-classics.sh", "voronoi", "classic", "1"],
        {
            "HOME": str(tmp_path),
            "NCZ_TEST_HOSTS_FILE": str(hosts_file),
            "NCZ_TEST_HOST": "missing",
        },
        cwd=tmp_path,
    )
    assert r.returncode == 2
    assert "NCZ_TEST_HOST=missing is not listed" in r.stderr


def test_gen_host_results_order_follows_hosts_file(hosts_file):
    import importlib.util

    spec = importlib.util.spec_from_file_location(
        "gen_host_results", TOOLS / "gen-host-results-md.py"
    )
    mod = importlib.util.module_from_spec(spec)
    old = os.environ.get("NCZ_TEST_HOSTS_FILE")
    os.environ["NCZ_TEST_HOSTS_FILE"] = str(hosts_file)
    try:
        spec.loader.exec_module(mod)
    finally:
        if old is None:
            del os.environ["NCZ_TEST_HOSTS_FILE"]
        else:
            os.environ["NCZ_TEST_HOSTS_FILE"] = old
    assert mod.HOST_ORDER == ["host-a", "host-b"]


def _helper_files():
    for path in sorted(TOOLS.rglob("*")):
        if (
            path.is_file()
            and "__pycache__" not in path.parts
            and path.suffix in {".sh", ".py", ""}
            and "fonts" not in path.parts
        ):
            yield path


def test_tools_carry_no_private_addresses_or_password_transport():
    offenders = []
    for path in _helper_files():
        try:
            text = path.read_text()
        except UnicodeDecodeError:
            continue
        rel = path.relative_to(TOOLS)
        for n, line in enumerate(text.splitlines(), 1):
            if path.name == Path(__file__).name:
                continue
            if (
                PRIVATE_ADDR.search(line)
                or "sshpass" in line
                or "PubkeyAuthentication=no" in line
            ):
                offenders.append(f"{rel}:{n}: {line.strip()[:80]}")
    assert not offenders, "\n".join(offenders)
