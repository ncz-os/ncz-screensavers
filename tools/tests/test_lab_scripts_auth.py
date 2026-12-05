# SPDX-License-Identifier: Apache-2.0
"""tools/classics-fidelity/sweep-classics.sh and tools/blackhole-eval/bhrender.sh:
required configuration fails loudly, a failed capture fails the sweep, and the
ssh authentication policy follows ssh's own configuration unless an auth
wrapper (SSH_PREFIX) is given."""

import os
import pathlib
import subprocess

TOOLS = pathlib.Path(__file__).resolve().parents[1]
SWEEP = TOOLS / "classics-fidelity" / "sweep-classics.sh"
BHRENDER = TOOLS / "blackhole-eval" / "bhrender.sh"


def run(cmd, env, cwd, **kw):
    full = {"PATH": os.environ["PATH"], "HOME": str(cwd)}
    full.update(env)
    return subprocess.run(
        ["bash", str(cmd), *kw.pop("args", [])],
        env=full,
        cwd=cwd,
        capture_output=True,
        text=True,
        timeout=120,
        check=False,
        **kw,
    )


def test_sweep_without_remote_config_fails_before_any_capture(tmp_path):
    done = run(SWEEP, {}, tmp_path, args=["classic"])
    assert done.returncode == 2, done.stdout + done.stderr
    assert "REMOTE_USER is not set" in done.stderr
    assert "sweep done" not in done.stdout
    assert not (tmp_path / "build-tmp").exists()


def test_sweep_with_only_one_variable_names_the_missing_one(tmp_path):
    done = run(SWEEP, {"REMOTE_USER": "u"}, tmp_path, args=["classic"])
    assert done.returncode == 2
    assert "REMOTE_HOST is not set" in done.stderr


def test_sweep_exits_nonzero_when_every_capture_fails(tmp_path):
    # SSH_PREFIX=false makes every ssh call fail: no frames are saved.
    done = run(
        SWEEP,
        {"REMOTE_USER": "u", "REMOTE_HOST": "h", "SSH_PREFIX": "false"},
        tmp_path,
        args=["classic"],
    )
    assert done.returncode == 1, done.stdout + done.stderr
    assert "sweep finished" in done.stdout
    assert "12 failed" in done.stdout
    assert "failed: voronoi/classic" in done.stderr


def stub_bin(tmp_path):
    bindir = tmp_path / "stubs"
    bindir.mkdir()
    log = tmp_path / "calls.log"
    for tool in ("ssh", "scp"):
        stub = bindir / tool
        stub.write_text(f'#!/bin/bash\necho "{tool} $*" >> {log}\nexit 0\n')
        stub.chmod(0o755)
    src = tmp_path / "repo"
    (src / "build-amd64").mkdir(parents=True)
    (src / "build-amd64" / "blackhole_gles3").write_text("x")
    (src / "vendor" / "blackhole").mkdir(parents=True)
    (src / "vendor" / "blackhole" / "blackhole.frag").write_text("x")
    return bindir, log, src


def bhrender(tmp_path, extra):
    bindir, log, src = stub_bin(tmp_path)
    work = tmp_path / "work"
    work.mkdir()
    env = {
        "PATH": f"{bindir}:{os.environ['PATH']}",
        "BH_REMOTE": "u@h",
        "MODES": "stylized",
        "SEEDS": "1",
    }
    env.update(extra)
    done = run(BHRENDER, env, work, args=[str(src)])
    assert done.returncode == 0, done.stdout + done.stderr
    return [line for line in log.read_text().splitlines() if line.strip()]


def test_bhrender_uses_normal_ssh_config_without_a_prefix(tmp_path):
    calls = bhrender(tmp_path, {})
    assert {c.split()[0] for c in calls} == {"ssh", "scp"}
    assert not any("PubkeyAuthentication=no" in c for c in calls), calls


def test_bhrender_with_a_wrapper_disables_keys_for_ssh_and_scp(tmp_path):
    # `env` stands in for a password wrapper: it runs the stubbed ssh/scp that follow.
    calls = bhrender(tmp_path, {"SSH_PREFIX": "env"})
    assert {c.split()[0] for c in calls} == {"ssh", "scp"}
    assert all("PubkeyAuthentication=no" in c for c in calls), calls
    assert all("PreferredAuthentications=password" in c for c in calls), calls


def test_bhrender_fails_when_ssh_fails(tmp_path):
    bindir, _log, src = stub_bin(tmp_path)
    work = tmp_path / "work"
    work.mkdir()
    env = {
        "PATH": f"{bindir}:{os.environ['PATH']}",
        "BH_REMOTE": "u@h",
        "SSH_PREFIX": "false",
    }
    done = run(BHRENDER, env, work, args=[str(src)])
    assert done.returncode != 0, done.stdout + done.stderr


def test_bhrender_accepts_remote_user_and_host(tmp_path):
    bindir, log, src = stub_bin(tmp_path)
    work = tmp_path / "work"
    work.mkdir()
    env = {
        "PATH": f"{bindir}:{os.environ['PATH']}",
        "REMOTE_USER": "lab",
        "REMOTE_HOST": "box",
        "MODES": "stylized",
        "SEEDS": "1",
    }
    done = run(BHRENDER, env, work, args=[str(src)])
    assert done.returncode == 0, done.stdout + done.stderr
    assert "lab@box" in log.read_text()


def test_capture_classics_clears_stale_frames(tmp_path):
    out = tmp_path / "out"
    out.mkdir()
    (out / "frame_0001.png").write_bytes(b"\x89PNGstale")
    bindir = tmp_path / "stubs"
    bindir.mkdir()
    stub = bindir / "ssh"
    stub.write_text("#!/bin/bash\nexit 255\n")
    stub.chmod(0o755)
    capture = TOOLS / "classics-fidelity" / "capture-classics.sh"
    done = run(
        capture,
        {
            "PATH": f"{bindir}:{os.environ['PATH']}",
            "REMOTE_USER": "u",
            "REMOTE_HOST": "h",
            "OUT": str(out),
            "WORK": str(tmp_path / "w"),
        },
        tmp_path,
        args=["voronoi", "classic", "1"],
    )
    assert done.returncode == 3, done.stdout + done.stderr
    assert not list(out.glob("frame_*"))
