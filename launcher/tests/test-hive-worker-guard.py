#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise real launcher entry points with disposable renderer processes."""
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

LAUNCHER = Path(sys.argv[1]).resolve()
GL = "blackhole_gles3"
SOFTWARE = "hive_shm"


def executable(path, program):
    path.write_text(program)
    path.chmod(0o755)


def eventually(predicate):
    until = time.monotonic() + 5
    while time.monotonic() < until:
        result = predicate()
        if result:
            return result
        time.sleep(0.025)
    raise AssertionError("expected renderer transition did not happen")


def check():
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        calls = root / "calls"
        marker = root / "hive-claimed-job"
        state = root / "service"
        env = {k: v for k, v in os.environ.items()
               if not k.startswith(("NCZ_SCREENSAVER", "NCZ_HIVE"))}
        env.update(PATH=f"{root}:{env['PATH']}", XDG_RUNTIME_DIR=td, XDG_STATE_HOME=td,
                   XDG_CACHE_HOME=td, NCZ_HIVE_RUNTIME_DIR=td, NCZ_SCREENSAVER_DIRS=td,
                   NCZ_SCREENSAVER_ALLOW_UNLISTED="1", NCZ_HIVE_SAVER_POLICY="off",
                   HIVE_TEST_STATE=str(state), HIVE_TEST_CALLS=str(calls))

        executable(root / "systemctl", """#!/bin/sh
[ "$1" = show ] || exit 3
cat "$HIVE_TEST_STATE"
""")
        # Log before waiting, and ignore SIGTERM so the live transition has to
        # stop the existing GL process completely.
        child = f"""#!{sys.executable}
import os, signal
from pathlib import Path
if os.getenv("NCZ_LIST_OUTPUTS"):
    raise SystemExit(0)
signal.signal(signal.SIGTERM, signal.SIG_IGN if Path(__file__).name == {GL!r} else lambda *_: exit(0))
with open(os.environ["HIVE_TEST_CALLS"], "a") as log:
    log.write(f"{{Path(__file__).name}} {{os.getpid()}} {{os.getenv('NCZ_HIVE_STATUS_ONLY', '0')}}\\n")
while True:
    signal.pause()
"""
        for name in (GL, SOFTWARE, "hive_gles3"):
            executable(root / name, child)

        def invoke(*args, **kwargs):
            return subprocess.run([str(LAUNCHER), *args], env=env, timeout=8, **kwargs)

        def entries():
            return [line.split() for line in calls.read_text().splitlines()] if calls.exists() else []

        def started(name):
            return next((int(pid) for binary, pid, _ in entries() if binary == name), None)

        state.write_text("LoadState=not-found\nActiveState=inactive\n")
        marker.touch()
        for args in (("start", "--foreground", "--hack", GL, "--seconds", "1"),
                     ("preview", GL, "--seconds", "1"),
                     ("start", "--foreground", "--hack", "hive_gles3", "--seconds", "1")):
            calls.unlink(missing_ok=True)
            invoke(*args, check=True)
            eventually(lambda: started(SOFTWARE) or started(GL) or started("hive_gles3"))
            invoke("stop")
            rows = entries()
            assert rows and all(row[0] == SOFTWARE for row in rows), rows
            if "hive_gles3" not in args:
                assert rows[0][2] == "1", rows

        # No status result must never authorize GL, even with no marker.
        marker.unlink()
        state.unlink()
        calls.unlink()
        invoke("start", "--foreground", "--hack", GL, "--seconds", "1", check=True)
        assert started(SOFTWARE) and not started(GL), entries()

        calls.unlink()
        state.write_text("LoadState=not-found\nActiveState=inactive\n")
        checking = root / "checking"
        env.update(NCZ_SCREENSAVER_VERIFY_DELAY="0", HIVE_TEST_CHECKING=str(checking))
        executable(root / "grim", '#!/bin/sh\ntouch "$HIVE_TEST_CHECKING"\nexec sleep 30\n')
        with subprocess.Popen([str(LAUNCHER), "start", "--foreground", "--hack", GL,
                               "--seconds", "8"], env=env) as launcher:
            try:
                gl = eventually(lambda: started(GL))
                eventually(checking.exists)
                marker.touch()
                eventually(lambda: started(SOFTWARE))
                try:
                    os.kill(gl, 0)
                except ProcessLookupError:
                    pass
                else:
                    raise AssertionError("GL process survived the Hive override")
                assert [row[0] for row in entries()] == [GL, SOFTWARE], entries()
            finally:
                launcher.terminate()
                launcher.wait(timeout=5)


if __name__ == "__main__":
    check()
