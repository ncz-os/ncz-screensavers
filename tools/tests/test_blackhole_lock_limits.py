# SPDX-License-Identifier: Apache-2.0
"""The lock frame source keeps Black Hole's thermal limits under a feed policy.

A mock lock takes frames from the real binary and counts them. The policy is the
kind a lock-renderer file sets: its own warm rate of 30 fps and a high hot trip.
"""

import os
import socket
import struct
import subprocess
import tempfile
import time
from pathlib import Path

import pytest

BINARY = os.environ.get("NCZ_BH_TEST_BINARY")
ROOT = Path(__file__).resolve().parents[2]

MAGIC = 0x4C465331
FRAME, WELCOME, READY, STOP = 2, 0x80, 0x81, 0x82


def message(kind, payload=b""):
    return struct.pack("=IHHI", MAGIC, kind, 0, len(payload)) + payload


def run_lock(tmp_path, celsius):
    """Return (frames per second, stderr) for one short lock session."""
    sensor = tmp_path / "hwmon" / "hwmon0"
    sensor.mkdir(parents=True)
    (sensor / "name").write_text("coretemp\n")
    (sensor / "temp1_max").write_text("80000\n")
    (sensor / "temp1_crit").write_text("100000\n")
    (sensor / "temp1_input").write_text(f"{celsius * 1000}\n")
    empty = tmp_path / "empty"
    empty.mkdir()

    # A socket path is limited to about 100 bytes; pytest's own are longer.
    short = tempfile.TemporaryDirectory(prefix="bhl-")
    path = str(Path(short.name) / "s")
    server = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    server.bind(path)
    server.listen(1)
    server.settimeout(60)
    env = os.environ.copy()
    for key in ("DISPLAY", "WAYLAND_DISPLAY", "LD_LIBRARY_PATH"):
        env.pop(key, None)
    env.update(
        LIBGL_ALWAYS_SOFTWARE="1",
        NCZ_ALLOW_SOFTWARE="1",
        HOME=str(tmp_path),
        XDG_RUNTIME_DIR=str(tmp_path),
        MESA_SHADER_CACHE_DIR=str(tmp_path),
        NCZ_BLACKHOLE_CONFIG=str(tmp_path / "absent.conf"),
        NCZ_BLACKHOLE_RENDER="voxel",
        NCZ_BH_HWMON_ROOT=str(tmp_path / "hwmon"),
        NCZ_BH_THERMAL_ROOT=str(empty),
        NCZ_BH_DMI_ROOT=str(empty),
        NCZ_FEED_SOCKET=path,
        NCZ_FEED_GUARD_ROOT=str(empty),
        NCZ_FEED_FPS="30",
        NCZ_FEED_FPS_WARM="30",
        NCZ_FEED_TEMP_HOT_MC="98000",
        NCZ_FEED_TEMP_MC=str(celsius * 1000),
    )
    log = tmp_path / "stderr.log"
    frames = []
    with log.open("wb") as stream:
        process = subprocess.Popen(
            [BINARY, "--scene=single", "--seed=12345"],
            cwd=ROOT,
            env=env,
            stdout=stream,
            stderr=stream,
        )
        try:
            lock, _ = server.accept()
            lock.settimeout(60)
            lock.recv(4096)  # HELLO
            welcome = struct.pack("=III", 1, 1, 1) + struct.pack(
                "=IIII", 7, 320, 240, 120
            )
            lock.send(message(WELCOME, welcome))
            start = None
            while start is None or time.monotonic() - start < 6:
                data, fds, _, _ = socket.recv_fds(lock, 4096, 1)
                for fd in fds:
                    os.close(fd)
                if not data:
                    break
                if struct.unpack_from("=IH", data)[1] != FRAME:
                    continue
                if start is None:
                    start = time.monotonic()
                frames.append(time.monotonic())
                lock.send(message(READY, struct.pack("=I", 0)))
            lock.send(message(STOP))
            process.wait(timeout=30)
        finally:
            process.kill()
            process.wait()
            server.close()
            short.cleanup()
    text = log.read_text(errors="replace")
    assert len(frames) > 2, text
    return (len(frames) - 1) / (frames[-1] - frames[0]), text


@pytest.fixture(autouse=True)
def need_binary():
    if not BINARY:
        pytest.skip("set NCZ_BH_TEST_BINARY")


def test_a_hot_machine_is_slowed_despite_the_feed_policy(tmp_path):
    cool_dir, hot_dir = tmp_path / "cool", tmp_path / "hot"
    cool_dir.mkdir()
    hot_dir.mkdir()
    cool, cool_text = run_lock(cool_dir, 40)
    hot, hot_text = run_lock(hot_dir, 90)
    assert "fps_cap=15" in hot_text, hot_text
    assert "fps_cap=15" not in cool_text, cool_text
    assert hot <= 16.5, (hot, hot_text)
    if cool < 20:
        pytest.skip(f"this host only draws {cool:.0f} fps in software")
