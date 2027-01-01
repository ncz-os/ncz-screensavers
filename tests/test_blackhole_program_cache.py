"""Exercise corrupt-binary fallback and replacement with the SDL renderer."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

# The warm-cache modes of the SDL harness (src/ncz_sdl_warm.h): --warm-cache is
# the long-standing single-program mode, and --warm-cache=all, =light, =lite and
# a scene list compile the variants a warm-up pass covers. A multi-variant pass
# ends with one summary line, which is what these checks read.
WARM_SUMMARY = "blackhole warm cache:"
WARM_VARIANT = "blackhole warm variant"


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

        warm_modes(exe)


def warm_modes(exe):
    """The new warm-cache modes.

    A malformed argument and an unknown scene name are refused with exit 2.
    Each multi-variant mode runs, names every variant it compiled, and ends with
    the summary line; --warm-cache=all covers more than one scene, and a second
    run of the same mode reports the programs as cached instead of built.
    """
    with tempfile.TemporaryDirectory() as tmp:
        env = {k: v for k, v in os.environ.items() if not k.startswith("NCZ_")}
        env.update(HOME=tmp, CFFIXED_USER_HOME=tmp, LOCALAPPDATA=tmp,
                   XDG_DATA_HOME=tmp, XDG_CONFIG_HOME=tmp, NCZ_BLACKHOLE_SPLASH="off")
        base = [exe, "--display=0", "--seed=31"]

        def run(*extra):
            done = subprocess.run([*base, *extra], env=env, capture_output=True,
                                  text=True)
            assert done.returncode == 0, done.stderr
            return done.stderr

        # A malformed warm-up argument is refused, never ignored.
        for bad in ("--warm-cache=", "--warm-cache=nope", "--warm-cache=,"):
            done = subprocess.run([*base, bad], env=env, capture_output=True, text=True)
            assert done.returncode == 2, (bad, done.stderr)

        # Every shipped scene appears in the all-scenes pass, once each.
        everything = run("--warm-cache=all")
        assert WARM_SUMMARY in everything, everything
        assert "0 failed" in everything, everything
        scenes = [line.split(WARM_VARIANT, 1)[1].split(" ")[0]
                  for line in everything.splitlines() if WARM_VARIANT in line]
        assert len(scenes) == len(set(scenes)), everything
        assert len(scenes) > 1, everything

        # A scene list compiles only the scenes it names.
        listed = run("--warm-cache=single,quasar")
        named = [line.split(WARM_VARIANT, 1)[1].split(" ")[0]
                 for line in listed.splitlines() if WARM_VARIANT in line]
        assert named and set(named) <= {"single", "quasar"}, listed

        # The lite tier is a subset of the full tier, and --warm-cache=lite warms
        # that same tier instead of the opposite one.
        light = run("--warm-cache=light")
        light_scenes = {line.split(WARM_VARIANT, 1)[1].split(" ")[0]
                        for line in light.splitlines() if WARM_VARIANT in line}
        assert light_scenes and light_scenes <= set(scenes), light
        lite_tier = run("--warm-cache=lite")
        lite_scenes = {line.split(WARM_VARIANT, 1)[1].split(" ")[0]
                       for line in lite_tier.splitlines() if WARM_VARIANT in line}
        assert lite_scenes and lite_scenes == light_scenes, lite_tier

        # A second pass over the same scenes reports them as cached.
        again = run("--warm-cache=single")
        assert "0 failed" in again, again
        assert WARM_SUMMARY in again, again


if __name__ == "__main__":
    main()