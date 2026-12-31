#!/usr/bin/env python3
"""Check the voxel headers and the shader-to-C generator."""

from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[2]
GENERATOR = ROOT / "tools/bh_voxel_density.py"
SHADER = (ROOT / "vendor/blackhole/blackhole.frag").read_text(encoding="utf-8")


class DensityGeneratorTest(unittest.TestCase):
    def generate(self, text):
        with TemporaryDirectory() as temp:
            shader = Path(temp) / "field.frag"
            shader.write_text(text, encoding="utf-8")
            header = Path(temp) / "density.h"
            result = subprocess.run(
                [sys.executable, GENERATOR, shader, header],
                capture_output=True, text=True, check=False,
            )
            return result, header.read_text(encoding="utf-8") if header.exists() else None

    def test_shader_and_radius_floor_spacing(self):
        for shader in (SHADER, SHADER.replace("max(r,.5)", "max( r, 0.5 )")):
            with self.subTest():
                result, header = self.generate(shader)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn("static float diskStructClumps(", header)
                self.assertIn("static float diskStructStreams(", header)
                self.assertIn("float orbit_rate,float flowTime)", header)
                self.assertIn("fmaxf(r,.5f)", header)

    def test_changed_shader_reports_failed_contract(self):
        cases = (
            ("float diskStructClumps(", "float renamed(", "start marker"),
            ("// End shared voxel disk density.", "// Removed marker.", "end marker"),
            ("float diskStructStreams(", "// End shared voxel disk density.\nfloat diskStructStreams(",
             "diskStructStreams definition"),
            ("float orbit_rate,float flowTime){", "float orbit_speed,float flowTime){", "orbit_rate and float flowTime parameters"),
            ("max(r,.5)", "max(r,1.)", "radius floor"),
        )
        for old, new, message in cases:
            with self.subTest(message=message):
                result, header = self.generate(SHADER.replace(old, new, 1))
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(message, result.stderr)
                self.assertNotIn("Traceback", result.stderr)
                self.assertIsNone(header)


class VoxelHeaderTest(unittest.TestCase):
    def test_headers_end_with_newline(self):
        for name in ("bh_atlas.h", "bh_vox.h"):
            with self.subTest(header=name):
                self.assertTrue((ROOT / "src" / name).read_bytes().endswith(b"\n"))


if __name__ == "__main__":
    unittest.main()
