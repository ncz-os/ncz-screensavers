"""Exercise corrupt-binary fallback and replacement with the SDL renderer."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory() as tmp:
        env = {k: v for k, v in os.environ.items() if not k.startswith("NCZ_")}
        env.update(HOME=tmp, CFFIXED_USER_HOME=tmp, LOCALAPPDATA=tmp,
                   XDG_DATA_HOME=tmp, XDG_CONFIG_HOME=tmp, NCZ_BLACKHOLE_SPLASH="off")
        args = [exe, "--display=0", "--scene=single", "--seed=31", "--palette=thermal"]

        def warm():
            return subprocess.run(args, env={**env, "NCZ_BLACKHOLE_WARM": "1"},
                                  check=True, capture_output=True, text=True).stderr

        warm()
        files = list(Path(tmp).rglob("prog-*.bin"))
        if not files:  # Program binaries are optional in GLES 3.
            if "program cache hit" in warm():
                raise AssertionError("cache was not isolated")
            sys.exit(77)
        path, = files
        binary = path.read_bytes()
        assert len(binary) > 8
        path.write_bytes(b"\xff" * 4 + binary[4:])
        out = Path(tmp) / "capture.png"
        subprocess.run([*args, f"--capture={out}", "--capture-size=64x64",
                        "--capture-supersample=1"], env=env, check=True)
        assert out.read_bytes().startswith(b"\x89PNG\r\n\x1a\n")
        assert "program cache hit" in warm()


if __name__ == "__main__":
    main()
