#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Contract for the Black Hole shader's baked-noise path.

The Black Hole fragment shader used to evaluate a four-octave value-noise
fbm PER PIXEL from hash21. The four octaves are now baked once on the CPU
(src/bh_noise_bake.c) into a tileable RGBA8 texture that the shader samples
instead. The contract this test pins:

  1. The shader samples the baked texture and keeps a compile-time-safe
     procedural fallback for when the host could not bake it.
  2. The DIRECTION-SPACE noise (skyNoise) is NOT baked. That function's own
     comment warns that a 2D texture would reintroduce a longitude seam and
     a pole singularity into the sky, so it stays procedural.
  3. All twelve shader specialisations (6 scenes x 2 light modes) still
     compile with glslangValidator, baked path included.
  4. The baked-noise option exists in BOTH schema sources with the same
     type, default and range.
"""

import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
FRAG = ROOT / "vendor" / "blackhole" / "blackhole.frag"
OPTS_H = ROOT / "src" / "blackhole_opts.h"
OPTS_TSV = (
    ROOT / "assets" / "screensaver-chooser" / "options" / "blackhole.tsv"
)
GLSLANG = shutil.which("glslangValidator")

SCENES = range(6)
LIGHT_MODES = (0, 1)


def specialise(scene: int, light: int) -> str:
    """The shader source as the driver builds it (defines after #version)."""
    lines = FRAG.read_text().split("\n")
    assert lines[0].startswith("#version"), "shader must start with #version"
    defs = f"#define BH_SCENE {scene}\n#define BH_LIGHT {light}\n"
    return lines[0] + "\n" + defs + "\n".join(lines[1:])


def parse_opts_h():
    """The C option table: name -> {type, default, min, max, choices}."""
    text = OPTS_H.read_text()
    rows = {}
    for m in re.finditer(
        r'\{"([a-z0-9-]+)",\s*NCZ_OPT_(\w+),\s*"([^"]*)",\s*([^,]+),\s*([^,]+),'
        r'\s*"([^"]*)"',
        text,
    ):
        name, typ, dflt, lo, hi, choices = m.groups()
        rows[name] = {
            "type": typ.lower(),
            "default": dflt,
            "min": lo.strip(),
            "max": hi.strip(),
            "choices": choices,
        }
    return rows


def parse_opts_tsv():
    """The TSV mirror: name -> {type, default, min, max, choices}."""
    rows = {}
    for line in OPTS_TSV.read_text().splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        c = line.split("\t")
        if len(c) != 10:
            continue
        rows[c[0]] = {
            "type": c[1],
            "default": c[2],
            "min": c[3],
            "max": c[4],
            "choices": c[5],
        }
    return rows


class BakedNoiseShaderContract(unittest.TestCase):
    def test_shader_samples_the_baked_texture(self):
        src = FRAG.read_text()
        self.assertIn("uniform sampler2D u_noise_tex;", src)
        self.assertIn("uniform float u_noise_on", src)
        # The baked path is a texture fetch of the fbm sum.
        self.assertRegex(src, r"texture\s*\(\s*u_noise_tex\s*,")

    def test_procedural_fallback_is_kept(self):
        """The per-pixel path must still exist and be reachable."""
        src = FRAG.read_text()
        # hash21, noise and fbm all survive.
        self.assertIn("float hash21(vec2 p)", src)
        self.assertRegex(src, r"float noise\(vec2 p\)")
        self.assertRegex(src, r"float fbm\(vec2 p\)")
        # The fallback is taken when the host could not bake the texture.
        self.assertRegex(src, r"if\s*\(\s*u_noise_on\s*>\s*0?\.5\s*\)\s*return")

    def test_direction_space_noise_stays_procedural(self):
        """skyNoise must NOT read the baked texture.

        The 2D baked texture would put a longitude seam and a pole
        singularity back into the sky, which is exactly what the
        direction-space noise was written to avoid.
        """
        src = FRAG.read_text()
        m = re.search(
            r"float\s+skyNoise\s*\(\s*vec3\s+\w+\s*\)\s*\{(.*?)\n\}", src, re.DOTALL
        )
        assert m, "skyNoise not found"
        body = m.group(1)
        self.assertNotIn("u_noise_tex", body)
        self.assertNotIn("texture(", body)
        # And it is hashed from a 3D lattice, as the comment says.
        self.assertIn("skyHash", body)

    def test_baked_noise_option_in_both_schemas(self):
        c_rows, t_rows = parse_opts_h(), parse_opts_tsv()
        self.assertIn("baked-noise", c_rows)
        self.assertIn("baked-noise", t_rows)
        c, t = c_rows["baked-noise"], t_rows["baked-noise"]
        self.assertEqual(c["type"], t["type"])
        self.assertEqual(c["default"], t["default"])
        self.assertEqual(c["choices"], t["choices"])
        # An enum: the TSV leaves the numeric bounds blank.
        self.assertEqual(c["type"], "enum")
        self.assertEqual(c["default"], "on")
        self.assertEqual(c["choices"], "on,off")

    def test_host_uploads_the_texture_with_repeat_and_mipmaps(self):
        """The upload path must set GL_REPEAT and generate mipmaps."""
        src = (ROOT / "src" / "gles3_blackhole.c").read_text()
        self.assertIn("glGenerateMipmap(GL_TEXTURE_2D)", src)
        self.assertIn("GL_TEXTURE_WRAP_S,GL_REPEAT", src)
        self.assertIn("GL_TEXTURE_WRAP_T,GL_REPEAT", src)
        self.assertIn("GL_LINEAR_MIPMAP_LINEAR", src)
        # The bake itself is deterministic and seeded from a fixed value.
        bake_h = (ROOT / "src" / "bh_noise_bake.h").read_text()
        self.assertIn("BH_NOISE_SEED", bake_h)

    @unittest.skipUnless(GLSLANG, "glslangValidator not installed")
    def test_all_twelve_specialisations_compile(self):
        """6 scenes x 2 light modes, with the baked path in the shader."""
        with tempfile.TemporaryDirectory() as td:
            for scene in SCENES:
                for light in LIGHT_MODES:
                    path = pathlib.Path(td) / f"s{scene}l{light}.frag"
                    path.write_text(specialise(scene, light))
                    proc = subprocess.run(
                        [GLSLANG, "-S", "frag", str(path)],
                        capture_output=True,
                        text=True,
                        check=False,
                    )
                    self.assertEqual(
                        proc.returncode,
                        0,
                        f"scene={scene} light={light} failed:\n"
                        f"{proc.stdout}\n{proc.stderr}",
                    )


if __name__ == "__main__":
    unittest.main()
