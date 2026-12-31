"""Exercise the real console executable in a PTY, without a VT or a session."""
import errno
import http.server
import json
import os
import pty
import select
import subprocess
import sys
import threading
import time


def read_until(master, proc, expected):
    output = bytearray()
    deadline = time.monotonic() + 6
    while time.monotonic() < deadline:
        if select.select([master], [], [], 0.1)[0]:
            try:
                output.extend(os.read(master, 8192))
            except OSError as exc:
                if exc.errno == errno.EIO and proc.poll() is not None:
                    break
                raise
        if expected in output:
            break
    assert expected in output, bytes(output)
    return output


def run(binary, url, expected):
    env = dict(os.environ, NCZ_HIVE_PALETTE="amber", NCZ_HIVE_HOST="test-worker")
    env.pop("WAYLAND_DISPLAY", None)
    env.pop("DISPLAY", None)
    env.pop("NCZ_HIVE_URL", None)
    if url is not None:
        env["NCZ_HIVE_URL"] = url
    master, slave = pty.openpty()
    try:
        with subprocess.Popen([binary, "--size", "80x24", "--idle", "10"],
                              env=env, stdin=slave, stdout=slave) as proc:
            try:
                return read_until(master, proc, expected)
            finally:
                proc.terminate()
                read_until(master, proc, b"\x1b[?25h")
                assert proc.wait(timeout=5) == 0
    finally:
        os.close(master)
        os.close(slave)


assert b"HIVE FLEET" in run(sys.argv[1], None, b"no bus configured")
run(sys.argv[1], "http://127.0.0.1:1", b"jobs unreachable")


class FailedJobs(http.server.BaseHTTPRequestHandler):
    """A bus that always reports the same failed jobs."""

    def do_GET(self):
        data = {"jobs": [], "agents": []}
        if self.path == "/v1/jobs":
            data["jobs"] = [{"id": f"0bad{i:04d}", "status": "failed", "repo": "ncz",
                             "description": "SECRET", "head_branch": "hv/x", "ended_at": 1700000000} for i in range(4)]
        body = json.dumps(data).encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_args):
        pass


with http.server.ThreadingHTTPServer(("127.0.0.1", 0), FailedJobs) as server:
    threading.Thread(target=server.serve_forever, daemon=True).start()
    output = run(sys.argv[1], f"http://127.0.0.1:{server.server_port}", b"hv/x")
    assert b"RECENTLY FINISHED" in output and b"! FAILED" in output
    assert b"0bad0000" in output and b"SECRET" not in output
    server.shutdown()
