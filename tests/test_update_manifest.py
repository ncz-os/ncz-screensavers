# SPDX-License-Identifier: Apache-2.0
"""The signed update manifest: what the app offers and what it refuses.

    python3 test_update_manifest.py /path/to/test_update_manifest

Signs with a key made here, so no real key is needed. Needs OpenSSL 3.
"""

import base64
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import bh_win_manifest as m  # noqa: E402

FEED = "https://example.org/t/update.txt"
URL = "https://example.org/t/Setup-0.1.35.exe"


def key(tmp, name):
    pem = str(Path(tmp) / name)
    subprocess.run(["openssl", "genpkey", "-algorithm", "ed25519", "-out", pem], check=True)
    der = subprocess.run(
        ["openssl", "pkey", "-in", pem, "-pubout", "-outform", "DER"],
        check=True,
        capture_output=True,
    ).stdout
    return pem, base64.b64encode(der[-32:]).decode()


def main(program):
    with tempfile.TemporaryDirectory() as tmp:
        pem, public = key(tmp, "a.pem")
        other, _ = key(tmp, "b.pem")

        def signed(channel="testing", version="0.1.35", url=URL, by=pem):
            return m.sign(m.body(channel, version, url, b"x" * 10), by, "openssl")

        def read(data, have="0.1.34"):
            path = Path(tmp) / "m"
            path.write_bytes(data)
            return subprocess.run(
                [program, str(path), public, "testing", FEED, have],
                capture_output=True,
                text=True,
            ).stdout.split()

        good = signed()
        assert read(good)[:2] == ["offered", "0.1.35"], read(good)
        assert read(good, "0.1.35")[0] == "current"
        assert read(good, "0.2.0")[0] == "current"  # never a downgrade
        assert read(good + b"version=9.9.9\n")[0] == "bad"
        for bad in (
            good.replace(b"0.1.35\n", b"9.9.9\n", 1),
            good.replace(b"size=10", b"size=11"),
            good[: good.index(b"sig=")],
            signed(by=other),
            signed(channel="release"),
            signed(url="https://elsewhere.org/t/Setup.exe"),
            signed(url="https://example.org/t/sub/Setup.exe"),
            signed(url="https://example.org/Setup.exe"),
            signed(version="1.0-rc"),
            b"<html>not found</html>",
            b"",
        ):
            assert read(bad)[:1] == ["bad"], bad
    print("update manifest: ok")


if __name__ == "__main__":
    main(sys.argv[1])
