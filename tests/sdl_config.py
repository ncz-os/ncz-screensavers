"""Check the SDL shader, startup options and packaged presets."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    exe = Path(sys.argv[1]).resolve()
    source = Path(__file__).resolve().parents[1] / "vendor/blackhole/blackhole.frag"
    staged = exe.parent / "shaders/blackhole.frag"
    assert staged.read_bytes() == source.read_bytes(), f"stale SDL shader at {staged}"
    with tempfile.TemporaryDirectory(dir=Path.cwd()) as scratch:
        env = {k: v for k, v in os.environ.items() if not k.startswith("NCZ_")}
        env.update(HOME=scratch, XDG_CONFIG_HOME=scratch, XDG_DATA_HOME=scratch)

        def run(*args, **overrides):
            return subprocess.check_output(
                [exe, *args], cwd=scratch, env={**env, **overrides}, text=True
            )

        defaults = run("--fullscreen", "--print-config").splitlines()
        assert "telemetry=true" in defaults and "audio-reactive=off" in defaults
        assert "--fullscreen" in run("--help")
        presets = {line.split("\t")[0] for line in run("--list-presets").splitlines()}
        assert "kerr" in presets
        preset = ("--preset=kerr", "--print-config")
        assert "spin=0.998" in run(*preset).splitlines()
        assert "spin=0.5" in run(*preset, NCZ_BLACKHOLE_SPIN="0.5").splitlines()
        cli = run("--spin=0.7", "--telemetry", *preset, NCZ_BLACKHOLE_SPIN="0.5")
        assert "spin=0.7" in cli.splitlines() and "telemetry=true" in cli.splitlines()


if __name__ == "__main__":
    main()
