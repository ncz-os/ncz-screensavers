# SPDX-License-Identifier: Apache-2.0
"""Four picture fixes that a re-vendor from upstream would undo."""

import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]


def code(path):
    """The source with its comments removed."""
    text = (ROOT / path).read_text(errors="replace")
    return re.sub(r"/\*.*?\*/|//[^\n]*", "", text, flags=re.DOTALL)


def test_lissajous_measures_to_segments_not_sample_points():
    text = code("vendor/hyprsaver/shaders/lissajous.frag")
    assert re.search(r"p\s*-\s*\(\s*prev\s*\+\s*ab\s*\*\s*h\s*\)", text)
    assert re.search(r"prev\s*=\s*q\s*;", text)


def test_goldenapollian_global_initializer_does_not_index_an_array():
    text = code("vendor/xshadertoy/glsl/goldenapollian.glsl")
    init = re.search(r"^effect current_effect\s*=\s*([^;]+);", text, re.MULTILINE)
    assert init and "[" not in init.group(1)


def test_noxfire_tunnel_radius_stays_open():
    text = code("vendor/xshadertoy/glsl/noxfire.glsl")
    radii = re.findall(r"s\s*=\s*([\d.]+)\s*\+\s*sin\(t\*\.7\)\*([\d.]+)", text)
    assert radii and all(float(base) > float(swing) for base, swing in radii)


def test_shader_classics_do_not_enable_texture_2d():
    for path in ("src/klein.c", "src/projectiveplane.c"):
        assert not re.search(r"gl(Enable|Disable)\s*\(\s*GL_TEXTURE_2D", code(path))
