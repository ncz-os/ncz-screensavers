#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Test the Hive SHM producer. --benchmark measures both 60-second cases."""
import argparse
import array
import contextlib
import json
import mmap
import os
import re
import select
import signal
import socket
import struct
import subprocess
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

MAGIC = 0x4C465331
HEADER = struct.Struct("<IHHI")
FRAME = struct.Struct("<9I")
WIDTH, HEIGHT = 1920, 1080
HASH = 7


def packet(kind, *words):
    return HEADER.pack(MAGIC, kind, 0, 4 * len(words)) + struct.pack(f"<{len(words)}I", *words)


def check_dependencies(binary):
    deps = subprocess.check_output(["ldd", binary], text=True)
    assert "libwayland-client" in deps, deps
    assert not re.search(r"\blib(?:EGL|GL|OpenGL|gbm|wayland-egl)[^\s/]*\.so", deps, re.I), deps
    # The launcher probes this entry before presenting its options. It must
    # finish without opening a Wayland connection or starting the bus reader.
    schema = subprocess.run([binary, "--dump-schema"], env={}, timeout=1,
                            capture_output=True, check=True)
    assert not (schema.stdout or schema.stderr)


class Bus(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path.startswith("/v1/jobs?"):
            # The fixture jobs are all "running"; the other filters are empty.
            data = {"jobs": [
                {"id": f"{i:08d}", "status": "running", "host": "test",
                 "repo": "ncz", "branch": "main", "model": "worker",
                 "elapsed_s": self.server.job_requests if self.server.changing else 1}
                for i in range(self.server.jobs)
            ] if "status=running" in self.path else []}
        elif self.path == "/v1/jobs":
            self.server.job_requests += 1
            elapsed = self.server.job_requests if self.server.changing else 1
            data = {"jobs": [
                {"id": f"{i:08d}", "repo": "ncz", "branch": "main", "model": "worker",
                 "status": "running", "host": "test", "elapsed_s": elapsed}
                for i in range(self.server.jobs)
            ] + [
                {"id": f"0bad{i:04d}", "repo": "ncz", "head_branch": "hv/x", "status": "failed",
                 "ended_at": 1700000000} for i in range(self.server.failed)
            ]}
        else:
            data = {"agents": [{"name": "test", "status": "active"}]}
        payload = json.dumps(data).encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def log_message(self, *_args):
        pass


@contextlib.contextmanager
def bus(jobs, changing):
    with HTTPServer(("127.0.0.1", 0), Bus) as server:
        server.jobs, server.changing, server.job_requests, server.failed = jobs, changing, 0, 0
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            yield server
        finally:
            server.shutdown()
            thread.join()


@contextlib.contextmanager
def producer(binary, server=None, status_only=False):
    # Use a short relative path, even when TMPDIR has a long absolute path.
    with tempfile.TemporaryDirectory() as root, socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as listener:
        cwd = os.getcwd()
        try:
            os.chdir(root)
            listener.bind("feed")
        finally:
            os.chdir(cwd)
        listener.listen(1)
        listener.settimeout(5)
        env = {k: v for k, v in os.environ.items() if not k.startswith("NCZ_HIVE_")}
        env.update(NCZ_FEED_SOCKET="feed", NCZ_HIVE_HOST="test")
        if status_only:
            env["NCZ_HIVE_STATUS_ONLY"] = "1"
        if server is not None:
            env["NCZ_HIVE_URL"] = f"http://127.0.0.1:{server.server_port}"
        proc = subprocess.Popen([str(Path(binary).resolve())], env=env, cwd=root)
        try:
            conn, _ = listener.accept()
            with conn:
                conn.settimeout(5)
                assert conn.recv(64) == packet(1, 1, 1, 0)
                conn.sendall(packet(0x80, 1, 1, 1, HASH, WIDTH, HEIGHT, 120))
                yield proc, conn
        finally:
            if proc.returncode is None:
                proc.kill()
                proc.wait()


def frame(conn, inspect=False):
    msg, anc, _, _ = conn.recvmsg(128, socket.CMSG_SPACE(4))
    assert HEADER.unpack_from(msg) == (MAGIC, 2, 0, FRAME.size)
    seq, name, w, h, stride, offset, fmt, lo, hi = FRAME.unpack_from(msg, HEADER.size)
    assert (name, w, h, stride, offset, fmt, lo, hi) == (HASH, WIDTH, HEIGHT, WIDTH * 4, 0, 1, 0, 0)
    assert len(anc) == 1 and anc[0][:2] == (socket.SOL_SOCKET, socket.SCM_RIGHTS)
    fd, = array.array("i", anc[0][2])
    try:
        inode = os.fstat(fd).st_ino
        if inspect:
            with mmap.mmap(fd, stride * h, access=mmap.ACCESS_READ) as image:
                bg = image[:4]
                varied = image[:] != bg * (w * h) and image[:]
        else:
            varied = None
    finally:
        os.close(fd)
    conn.sendall(packet(0x81, seq))
    return inode, varied


def rows_with_text(image):
    stride = WIDTH * 4
    blank = image[:4] * WIDTH
    return [y for y in range(HEIGHT) if image[y * stride:(y + 1) * stride] != blank]


def check_dashboard(binary):
    """The dashboard rests, then moves once as a single block."""
    start = time.monotonic()
    with bus(0, changing=False) as server, producer(binary, server) as (proc, conn):
        # One page of outcomes at this size, so only the jump moves a row.
        server.failed = 3
        moves, tops, shapes = [], [], [set(), set()]
        while time.monotonic() - start < (moves[0] + 3 if moves else 20):
            rows = rows_with_text(frame(conn, inspect=True)[1])
            if tops and rows[0] != tops[-1]:
                moves.append(time.monotonic() - start)
                assert len(moves) == 1, f"dashboard moved at {moves} s"
            tops.append(rows[0])
            # The cursor and the first live snapshot also change the rows.
            shapes[len(moves)].add(tuple(y - rows[0] for y in rows))
        assert moves and 14 < moves[0] < 18, f"dashboard moved at {moves} s"
        assert shapes[0] & shapes[1], "the sections did not move together"
        assert server.job_requests, "no live snapshot arrived"
        conn.sendall(packet(0x82, 0))
        assert proc.wait(timeout=5) == 0


def check_transport(binary):
    with producer(binary, status_only=True) as (proc, conn):
        assert frame(conn, inspect=True)[1], "worker status text is empty"
        # The clock and cursor keep the status changing, at the low rate.
        start = time.monotonic()
        first = frame(conn, inspect=True)[1]
        for _ in range(3):
            last = frame(conn, inspect=True)[1]
        assert last != first, "status text does not change"
        assert time.monotonic() - start > 1, "status redrawn faster than needed"
        conn.sendall(packet(0x82, 0))
        assert proc.wait(timeout=5) == 0
    check_dashboard(binary)
    with producer(binary) as (proc, conn):
        assert frame(conn, inspect=True)[1], "Hive text view is empty"
        conn.sendall(packet(0x82, 0))
        assert proc.wait(timeout=5) == 0


@contextlib.contextmanager
def layer(binary, compositor, overrides):
    client, server = socket.socketpair()
    fixture = subprocess.Popen([compositor, str(server.fileno())],
                               pass_fds=(server.fileno(),), stdout=subprocess.PIPE)
    server.close()
    env = {k: v for k, v in os.environ.items()
           if not k.startswith("NCZ_HIVE_") and k != "NCZ_FEED_SOCKET"}
    env.update(WAYLAND_SOCKET=str(client.fileno()), NCZ_HIVE_HOST="test", **overrides)
    proc = subprocess.Popen([binary], env=env, pass_fds=(client.fileno(),))
    client.close()
    try:
        yield proc, fixture.stdout
    finally:
        if proc.returncode is None:
            proc.kill()
            proc.wait()
        fixture.terminate()
        fixture.wait()
        fixture.stdout.close()


def read_layer(stream, timeout):
    if not select.select([stream], [], [], timeout)[0]:
        return None
    line = stream.readline()
    assert line, "mock compositor exited"
    return tuple(map(int, line.split()))


def check_layer(binary, compositor):
    for status_only in (False, True):
        with layer(binary, compositor, {"NCZ_HIVE_STATUS_ONLY": "1"} if status_only else {}) as (proc, stream):
            _, damage, text = read_layer(stream, 5)
            assert damage == WIDTH * HEIGHT and text == 1
            again = read_layer(stream, 5)
            assert again and again[1] and again[2], "the text does not keep changing"
            proc.send_signal(signal.SIGTERM)
            assert proc.wait(timeout=5) == 0


def measure(binary, jobs):
    with bus(jobs, changing=True) as server, producer(binary, server) as (proc, conn):
        start = time.monotonic()
        frames, inodes = [], set()
        while (remaining := start + 60 - time.monotonic()) > 0:
            conn.settimeout(remaining)
            try:
                inode, _ = frame(conn)
            except TimeoutError:
                break
            frames.append(time.monotonic())
            inodes.add(inode)
        conn.sendall(packet(0x82, 0))
        _, status, usage = os.wait4(proc.pid, 0)
        proc.returncode = os.waitstatus_to_exitcode(status)
        assert proc.returncode == 0
        span = time.monotonic() - start
        assert len(inodes) <= 3
        # The clock and cursor change about three times a second between jumps.
        assert 120 <= len(frames) <= 620, len(frames)  # at most 10 a second
        cpu = usage.ru_utime + usage.ru_stime
        print(f"{jobs:2} jobs  {span:.2f} s  {len(frames):2} frames  {len(inodes)} buffers"
              f"  user {usage.ru_utime:.4f} s  sys {usage.ru_stime:.4f} s"
              f"  total {cpu:.4f} s  {100 * cpu / span:.3f}% of one core", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("binary")
    parser.add_argument("--ldd", action="store_true")
    parser.add_argument("--benchmark", action="store_true")
    parser.add_argument("--compositor")
    args = parser.parse_args()
    if args.ldd:
        check_dependencies(args.binary)
    elif args.benchmark:
        for count in (0, 64):
            measure(args.binary, count)
    elif args.compositor:
        check_layer(args.binary, args.compositor)
    else:
        try:
            check_transport(args.binary)
        except PermissionError as exc:
            if exc.filename is not None:
                raise
            print(f"AF_UNIX bind unavailable: {exc}")
            raise SystemExit(77)
