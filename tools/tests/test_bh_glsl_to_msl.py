#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Contract for tools/bh_glsl_to_msl.py.

Unit tests run the text transform on small shaders and check the pieces the
task asks for: one std140 uniform block with a JSON offset/type/array-size
map, explicit sampler bindings, layout(location) on inputs/outputs, and
stripped precision qualifiers. The integration test converts the real
assembled Black Hole shaders for the single, binary, TDE, zoom and Kerr-enabled
variants all the way to SPIR-V with glslangValidator, and to MSL with
spirv-cross when it is installed. `xcrun metal` is only run when a Metal
toolchain exists; on Linux it is skipped.

Run:  python3 -m pytest tools/tests/test_bh_glsl_to_msl.py -q
"""

from __future__ import annotations

import importlib.util
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import bh_glsl_to_msl as conv  # noqa: E402
from bh_zoom_variants import ZOOM_VARIANTS  # noqa: E402

FRAG = ROOT / "vendor" / "blackhole" / "blackhole.frag"
GLSLANG = shutil.which("glslangValidator")
SPIRV_CROSS = shutil.which("spirv-cross")
XCRUN = shutil.which("xcrun")


def load_module():
    spec = importlib.util.spec_from_file_location(
        "bh_glsl_to_msl", ROOT / "tools" / "bh_glsl_to_msl.py"
    )
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


# --- unit tests on small shaders ------------------------------------------


SMALL = """#version 300 es
precision highp float;
uniform float u_a;
uniform vec4 u_b[3];
uniform highp sampler2D u_tex;
out vec4 fragColor;
void main(){
  fragColor = vec4(u_a + u_b[0].x, 0., 0., 1.) * texture(u_tex, vec2(0.)).a;
}
"""


def test_uniforms_pack_into_one_std140_block():
    glsl, uniforms, _ = conv.transform(SMALL, {})
    assert "uniform BHUniforms" in glsl
    assert "uniform float u_a;" not in glsl
    assert "uniform vec4 u_b[3];" not in glsl
    members = uniforms["members"]
    assert members["u_a"]["type"] == "float"
    assert members["u_a"]["array_size"] == 1
    assert members["u_b"]["type"] == "vec4"
    assert members["u_b"]["array_size"] == 3
    # std140: u_a at 0, u_b[3] vec4 array at 16, stride 16.
    assert members["u_a"]["offset"] == 0
    assert members["u_b"]["offset"] == 16
    # References are rewritten to block members.
    assert "u_bh.u_a" in glsl
    assert "u_bh.u_b[0].x" in glsl


def test_samplers_get_explicit_bindings():
    glsl, _, samplers = conv.transform(SMALL, {})
    assert samplers["bindings"] == {"u_tex": 0}
    assert "layout(set = 0, binding = 0) uniform sampler2D u_tex;" in glsl


def test_io_gets_explicit_locations():
    glsl, _, _ = conv.transform(SMALL, {})
    assert "layout(location = 0) out vec4 fragColor;" in glsl


def test_precision_qualifiers_stripped():
    glsl, _, _ = conv.transform(SMALL, {})
    assert "precision highp float;" not in glsl
    # No precision statement survives anywhere (statement or qualifier).
    for line in glsl.splitlines():
        assert not line.strip().startswith("precision ")
    assert "precision" not in glsl


def test_version_bumped_to_450():
    glsl, _, _ = conv.transform(SMALL, {})
    assert glsl.splitlines()[0] == "#version 450"


def test_leading_line_comment_before_version_preserved():
    src = "// SPDX-License-Identifier: Apache-2.0\n" + SMALL
    glsl, _, _ = conv.transform(src, {})
    lines = glsl.splitlines()
    assert lines[0] == "// SPDX-License-Identifier: Apache-2.0"
    assert lines[1] == "#version 450"


def test_leading_block_comment_before_version_accepted():
    src = "\n/* hello\nworld */\n" + SMALL
    glsl, _, _ = conv.transform(src, {})
    assert "/* hello" in glsl
    assert "#version 450" in glsl.splitlines()


def test_version_inside_block_comment_does_not_count():
    src = "/* #version 100 */\n" + SMALL
    glsl, _, _ = conv.transform(src, {})
    assert glsl.splitlines()[1] == "#version 450"


def test_no_version_cli_exit2_one_stderr_line():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        src = root / "bad.frag"
        src.write_text("/* #version 100 */\nvoid main(){}\n")
        proc = subprocess.run(
            [
                sys.executable,
                str(ROOT / "tools" / "bh_glsl_to_msl.py"),
                "--frag",
                str(src),
                "--out-dir",
                str(root / "out"),
            ],
            capture_output=True,
            text=True,
            timeout=120,
        )
        assert proc.returncode == 2
        assert "Traceback" not in proc.stderr
        assert len(proc.stderr.strip().splitlines()) == 1
        assert "no #version line" in proc.stderr


def test_defines_select_branches():
    src = (
        "#version 300 es\n"
        "#ifdef BH_KERR\n"
        "uniform float u_kerr;\n"
        "float f(){return u_kerr;}\n"
        "#endif\n"
        "void main(){}\n"
    )
    glsl, without, _ = conv.transform(src, {})
    assert "u_kerr" not in glsl
    assert "u_kerr" not in without["members"]
    glsl2, with_map, _ = conv.transform(src, {"BH_KERR": "1"})
    assert "u_bh.u_kerr" in glsl2
    assert "u_kerr" in with_map["members"]


def test_chained_define_mn_reverse_order():
    # Failing order on base: N expanded before M leaves M half-expanded.
    assert conv.eval_condition("M == 2", {"N": "2", "M": "N"}) is True
    src = "#version 300 es\n#if M == 2\nyes\n#else\nno\n#endif\nvoid main(){}\n"
    glsl, _, _ = conv.transform(src, {"N": "2", "M": "N"})
    assert "yes" in glsl and "no" not in glsl


def test_chained_define_three_link_reverse_order():
    assert conv.eval_condition("A == 3", {"C": "3", "B": "C", "A": "B"}) is True


def test_chained_define_three_link_mixed_order():
    assert conv.eval_condition("A == 3", {"B": "C", "A": "B", "C": "3"}) is True


def test_cyclic_define_terminates_as_zero():
    assert conv.eval_condition("A == 1", {"A": "B", "B": "A"}) is False
    assert conv.eval_condition("A == 0", {"A": "B", "B": "A"}) is True
    assert conv.eval_condition("A == 0", {"A": "A"}) is True


def test_undefined_name_evaluates_as_zero():
    assert conv.eval_condition("UNDEFINED_X == 0", {}) is True
    assert conv.eval_condition("UNDEFINED_X == 1", {}) is False


def test_self_referential_repeated_define_terminates():
    assert conv.eval_condition("A == 1", {"A": "A+A+A+A"}) is False
    assert conv.eval_condition("A == 0", {"A": "A+A+A+A"}) is True
    assert conv.eval_condition("A == 1", {"A": "B + B", "B": "A + A"}) is False


def test_if_chain_with_not():
    src = (
        "#version 300 es\n"
        "#if BH_SCENE==3 && !BH_LITE\n"
        "uniform float u_tde;\n"
        "#endif\n"
        "void main(){}\n"
    )
    glsl, _, _ = conv.transform(src, {"BH_SCENE": "0", "BH_LITE": "0"})
    assert "u_tde" not in glsl
    glsl2, m2, _ = conv.transform(src, {"BH_SCENE": "3", "BH_LITE": "0"})
    assert "u_tde" in m2["members"]


def test_not_equal_operator_evaluates():
    # `!=` must survive the preprocessor expression rewrite: the old
    # replace("!", " not ") ran after the standalone-= rewrite and turned
    # `!=` into ` not =`, a SyntaxError that silently evaluated True.
    assert conv.eval_condition("1 != 2", {}) is True
    assert conv.eval_condition("2 != 2", {}) is False
    assert conv.eval_condition("1 == 2", {}) is False
    assert conv.eval_condition("BH_A != BH_B", {"BH_A": "1", "BH_B": "0"}) is True
    src = (
        "#version 300 es\n"
        "#if BH_SCENE != 3\n"
        "uniform float u_not_tde;\n"
        "#endif\n"
        "void main(){}\n"
    )
    glsl, m, _ = conv.transform(src, {"BH_SCENE": "0"})
    assert "u_not_tde" in m["members"]
    glsl2, m2, _ = conv.transform(src, {"BH_SCENE": "3"})
    assert "u_not_tde" not in glsl2


def test_std140_vec3_size_is_twelve():
    # std140: a non-array vec3 has base alignment 16 but SIZE 12, so a
    # following 4-byte scalar packs at offset N+12, not N+16.
    assert conv.std140_size("vec3") == 12
    assert conv.std140_size("ivec3") == 12
    assert conv.std140_size("uvec3") == 12
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "uniform vec3 u_v3;\n"
        "uniform float u_f;\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(u_v3, u_f); }\n"
    )
    _, uniforms, _ = conv.transform(src, {})
    members = uniforms["members"]
    assert members["u_v3"]["offset"] == 0
    assert members["u_f"]["offset"] == 12
    assert uniforms["size_bytes"] == 16


def test_uniforms_without_u_prefix_are_qualified():
    # Every packed uniform is rewritten to u_bh.<name>, whatever its
    # prefix: the old regex only matched names starting with `u_`.
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "uniform float alpha;\n"
        "uniform vec2 u_res;\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(alpha, u_res, 0.); }\n"
    )
    glsl, uniforms, _ = conv.transform(src, {})
    assert "alpha" in uniforms["members"]
    assert "uniform float alpha;" not in glsl
    assert "u_bh.alpha" in glsl
    assert "u_bh.u_res" in glsl


def test_member_access_is_not_rewritten():
    # A struct field named like a uniform must not be corrupted: the
    # rewrite skips anything preceded by a dot.
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "struct S { float u_foo; };\n"
        "uniform float u_foo;\n"
        "out vec4 fragColor;\n"
        "void main(){ S s; s.u_foo = u_foo; fragColor = vec4(s.u_foo); }\n"
    )
    glsl, _, _ = conv.transform(src, {})
    assert "u_bh.u_foo" in glsl
    assert ".u_bh.u_foo" not in glsl


def test_derived_defines_in_taken_branches_are_tracked():
    # #ifndef defaults and #defines written inside a taken branch must be
    # visible to later #ifdef/#if checks; the directive lines also stay in
    # the output so the real compiler still sees them.
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "#ifndef BH_MODE\n"
        "#define BH_MODE 1\n"
        "#endif\n"
        "#if BH_MODE\n"
        "#define BH_DERIVED 1\n"
        "#endif\n"
        "#ifdef BH_DERIVED\n"
        "uniform float u_derived;\n"
        "#endif\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(u_derived); }\n"
    )
    glsl, uniforms, _ = conv.transform(src, {})
    assert "u_derived" in uniforms["members"]
    assert "u_bh.u_derived" in glsl
    # The shader's own #define lines survive into the 450 source.
    assert "#define BH_MODE 1" in glsl
    assert "#define BH_DERIVED 1" in glsl


def test_elif_chain_has_no_orphaned_markers():
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "#if A\n"
        "uniform float u_a;\n"
        "#elif B\n"
        "uniform float u_b;\n"
        "#else\n"
        "uniform float u_c;\n"
        "#endif\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(u_b); }\n"
    )
    glsl, uniforms, _ = conv.transform(src, {"B": "1"})
    assert "u_b" in uniforms["members"]
    assert "u_a" not in uniforms["members"]
    assert "u_c" not in uniforms["members"]
    for marker in ("#if", "#elif", "#else", "#endif"):
        assert marker not in glsl


def test_comments_never_feed_the_transform():
    # A `uniform` or `void main` inside a comment must not be consumed,
    # and a trailing comment on a directive line must not break its
    # evaluation.
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "/* uniform float u_in_comment; */\n"
        "// uniform float u_line_comment;\n"
        "#if BH_X // trailing comment\n"
        "uniform float u_x;\n"
        "#endif\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(u_x); }\n"
    )
    glsl, uniforms, _ = conv.transform(src, {"BH_X": "1"})
    assert "u_x" in uniforms["members"]
    assert "u_in_comment" not in uniforms["members"]
    assert "u_line_comment" not in uniforms["members"]


def test_block_inserted_before_non_void_functions():
    # The packed block must precede every function that could reference a
    # uniform, whatever the return type (bool, struct, ...) and whatever
    # the function name (a name containing "main" is not special).
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "uniform float u_k;\n"
        "struct V { vec3 r; };\n"
        "bool hit(float x){ return x > u_k; }\n"
        "V mkV(){ V v; v.r = vec3(u_k); return v; }\n"
        "float domainWarp(vec2 p){ return p.x * u_k; }\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(mkV().r + vec3(hit(1.)) + domainWarp(vec2(u_k)), 1.); }\n"
    )
    glsl, _, _ = conv.transform(src, {})
    lines = glsl.splitlines()
    blk = next(i for i, line in enumerate(lines) if "uniform BHUniforms" in line)
    for sig in ("bool hit(", "V mkV(", "float domainWarp("):
        fn = next(i for i, line in enumerate(lines) if line.startswith(sig))
        assert blk < fn, f"block must precede {sig}"


def test_matrix_uniform_arrays_use_the_element_size_as_stride():
    # std140 spaces array elements by the element's SIZE rounded up to a
    # multiple of its base alignment. Rounding the ALIGNMENT up to 16 instead
    # (the old rule) gave mat2/mat3/mat4 arrays a 16-byte stride, so the
    # block came out 32, 48 and 64 bytes short per element and every member
    # after the array sat at the wrong offset.
    assert conv._element_stride("mat2") == 32
    assert conv._element_stride("mat3") == 48
    assert conv._element_stride("mat4") == 64
    # Vectors and scalars are unaffected: their size is already a multiple of
    # their alignment.
    assert conv._element_stride("vec3") == 16
    assert conv._element_stride("vec4") == 16
    assert conv._element_stride("float") == 4
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "uniform mat3 u_m[2];\n"
        "uniform float u_after;\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(u_after) + u_m[0][0]; }\n"
    )
    _, uniforms, _ = conv.transform(src, {})
    members = uniforms["members"]
    # mat3[2]: offset 0, two elements of 48 bytes; the following scalar
    # packs at 96, not at 32.
    assert members["u_m"]["offset"] == 0
    assert members["u_after"]["offset"] == 96
    assert uniforms["size_bytes"] == 100


def test_false_branch_with_a_trailing_comment_is_dropped():
    # Comments are stripped BEFORE the preprocessor runs. A trailing comment
    # on an #if/#elif line used to reach the expression evaluator, whose
    # identifier-to-0 rewrite turned `// note` into `// 0`; the keep-the-
    # branch fallback then silently kept a branch the driver drops.
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "#if BH_X // disabled note\n"
        "uniform float u_x;\n"
        "#endif\n"
        "#if 0 // off\n"
        "uniform float u_off;\n"
        "#endif\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(u_x); }\n"
    )
    glsl, uniforms, _ = conv.transform(src, {"BH_X": "0"})
    assert "u_x" not in uniforms["members"]
    assert "u_off" not in uniforms["members"]
    # A truthy branch with a trailing comment is still taken.
    glsl2, members2, _ = conv.transform(src, {"BH_X": "1"})
    assert "u_x" in members2["members"]
    assert "u_off" not in members2["members"]


def test_directives_inside_a_block_comment_are_not_live():
    # An #if/#endif written inside a /* ... */ block must not be read as a
    # live directive, or an unbalanced pair inside a comment would eat real
    # code.
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "/* #if BH_Y\n"
        "uniform float u_y; */\n"
        "#if 1\n"
        "uniform float u_z;\n"
        "#endif\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(u_z); }\n"
    )
    glsl, uniforms, _ = conv.transform(src, {"BH_Y": "1"})
    assert "u_y" not in uniforms["members"]
    assert "u_z" in uniforms["members"]


def test_define_body_is_not_polluted_by_a_trailing_comment():
    # A trailing comment on a #define line must not become part of the
    # macro body the evaluator expands.
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "#define BH_VAL 3 // note\n"
        "#if BH_VAL==3\n"
        "uniform float u_v;\n"
        "#endif\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(u_v); }\n"
    )
    _, uniforms, _ = conv.transform(src, {})
    assert "u_v" in uniforms["members"]


def test_top_level_define_is_visible_to_a_later_if():
    # A #define outside any conditional must join the define table in source
    # order, so a later #if sees it. The old code only collected defines
    # from inside taken branches, so a top-level define was treated as
    # undefined (0) by every later check.
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "#define BH_TOP 1\n"
        "#if BH_TOP\n"
        "uniform float u_top;\n"
        "#endif\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(u_top); }\n"
    )
    _, uniforms, _ = conv.transform(src, {})
    assert "u_top" in uniforms["members"]


def test_undef_at_top_level_hides_a_later_if():
    # The mirror of the above: an #undef must take effect for the checks
    # that follow it.
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "#define BH_TOP 1\n"
        "#undef BH_TOP\n"
        "#if BH_TOP\n"
        "uniform float u_top;\n"
        "#endif\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(u_top); }\n"
    )
    _, uniforms, _ = conv.transform(src, {})
    assert "u_top" not in uniforms["members"]


def test_define_in_a_branch_is_visible_to_a_later_if_in_the_same_branch():
    # A #define written inside a taken branch must be visible to a nested
    # #if that follows it in the SAME branch, in source order. Collecting
    # the branch's defines up front would make the nested check see the
    # define before the line that writes it - and, worse, would let an
    # inner `#ifndef X / #define X` drop its own default.
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "#if BH_OUTER\n"
        "#define BH_MODE 2\n"
        "#if BH_MODE==2\n"
        "uniform float u_m2;\n"
        "#endif\n"
        "#endif\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(u_m2); }\n"
    )
    _, uniforms, _ = conv.transform(src, {"BH_OUTER": "1"})
    assert "u_m2" in uniforms["members"]
    # The same source with the outer branch false must not define anything.
    _, off, _ = conv.transform(src, {"BH_OUTER": "0"})
    assert "u_m2" not in off["members"]


def test_precision_qualifiers_are_stripped_everywhere():
    # PRECISION_RE must be applied to every position, not only to the
    # `precision ...;` statements and the uniform/in/out declarations: a
    # local, a function parameter, a return type or a struct member would
    # otherwise reach glslang as a qualifier desktop 450 rejects.
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "uniform float u_k;\n"
        "struct S { mediump highp float f; };\n"
        "highp float add(highp float a, mediump lowp vec3 b){ highp float c = a * u_k; return c; }\n"
        "out vec4 fragColor;\n"
        "void main(){ S s; highp lowp float q = add(1.0, vec3(u_k)); fragColor = vec4(q); }\n"
    )
    glsl, _, _ = conv.transform(src, {})
    for word in ("highp", "mediump", "lowp"):
        assert word not in glsl, f"{word} survived the transform"
    assert "precision" not in glsl


def test_vertex_shader_converts():
    # The vertex path: outputs get locations from their own counter, the
    # block is inserted, and the version is bumped.
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "uniform float u_k;\n"
        "in vec3 a_pos;\n"
        "in vec2 a_uv;\n"
        "out vec2 v_uv;\n"
        "void main(){ v_uv = a_uv * u_k; gl_Position = vec4(a_pos, 1.0); }\n"
    )
    glsl, uniforms, _ = conv.transform(src, {})
    assert glsl.splitlines()[0] == "#version 450"
    assert "layout(location = 0) out vec2 v_uv;" in glsl
    assert "u_bh.u_k" in glsl
    assert "u_k" in uniforms["members"]


def test_cli_infers_the_stage_from_the_source():
    # `--vert foo.vert` must work without also passing `--stage vert`; the
    # stage follows the source that was given.
    vert = (
        "#version 300 es\n"
        "precision highp float;\n"
        "uniform float u_k;\n"
        "in vec3 a_pos;\n"
        "out vec2 v_uv;\n"
        "void main(){ v_uv = a_pos.xy * u_k; gl_Position = vec4(a_pos, 1.0); }\n"
    )
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        src = root / "v.vert"
        src.write_text(vert)
        out = root / "out"
        proc = subprocess.run(
            [
                sys.executable,
                str(ROOT / "tools" / "bh_glsl_to_msl.py"),
                "--vert",
                str(src),
                "--out-dir",
                str(out),
            ],
            capture_output=True,
            text=True,
            timeout=120,
        )
        assert proc.returncode == 0, proc.stdout + proc.stderr
        assert (out / "v.450.vert.glsl").exists()
        uniforms = json.loads((out / "v.uniforms.json").read_text())
        assert "u_k" in uniforms["members"]


def test_in_out_locations_are_per_direction():
    # Fragment inputs and vertex outputs must not share one location
    # counter, or the vertex outputs land on the fragment inputs' slots.
    src = (
        "#version 300 es\n"
        "precision highp float;\n"
        "uniform float u_k;\n"
        "in vec2 v_inA;\n"
        "in float v_inB;\n"
        "out vec3 v_outA;\n"
        "out vec4 fragColor;\n"
        "void main(){ fragColor = vec4(v_inA, u_k) + vec4(v_outA, 0.); }\n"
    )
    glsl, _, _ = conv.transform(src, {})
    assert "layout(location = 0) in vec2 v_inA;" in glsl
    assert "layout(location = 1) in float v_inB;" in glsl
    assert "layout(location = 0) out vec3 v_outA;" in glsl
    assert "layout(location = 1) out vec4 fragColor;" in glsl


# --- integration: the real assembled shaders ------------------------------


SCENES = {
    # The engine never defines BH_KERR for the plain single scene; the
    # Kerr-enabled variant turns it on. Keeping them distinct means the
    # non-Kerr single path is actually tested.
    "single": {"BH_SCENE": "0", "BH_LIGHT": "0"},
    "binary": {"BH_SCENE": "1", "BH_LIGHT": "0"},
    "tde": {"BH_SCENE": "3", "BH_LIGHT": "0"},
    "kerr": {"BH_SCENE": "0", "BH_LIGHT": "0", "BH_KERR": "1"},
    **{name: {"BH_SCENE": "4", "BH_LIGHT": "0", "BH_THERMAL": "1",
              "BH_INFALL_CAMERA": "0", "BH_HOST_GALAXY": "0", **dict.fromkeys(flags, "1")}
       for name, flags in ZOOM_VARIANTS.items()},
}


def _body_refs_uniforms(glsl: str, members: dict) -> None:
    """Every bare member reference in the body must have been rewritten to
    u_bh.<member>. The block declaration itself is excluded so the check
    cannot be satisfied by the declaration alone (the old
    `or member in glsl` was always true because the member name is in the
    block). Members the source never references (declared but unused in
    this scene) simply do not appear; the check is that no bare reference
    survives unqualified."""
    guard = re.compile(r"uniform BHUniforms\s*\{.*?\}\s*u_bh;", re.S)
    body = guard.sub("", glsl)
    bare = 0
    for member in members:
        # A bare reference is the member name NOT preceded by `u_bh.` and
        # not part of a longer identifier or a member access.
        pattern = rf"(?<!u_bh\.)(?<![.\w]){re.escape(member)}(?![\w])"
        hits = re.findall(pattern, body)
        if hits:
            bare += len(hits)
            pytest.fail(
                f"{member} appears {len(hits)}x unqualified in the body"
            )
    # Sanity: the transform must have rewritten a substantial number of
    # references (the real shader has hundreds).
    qualified = body.count("u_bh.")
    assert qualified > 50, f"only {qualified} qualified references found"


@pytest.mark.skipif(not FRAG.exists(), reason="blackhole.frag not present")
@pytest.mark.parametrize("name", sorted(SCENES))
def test_real_shader_converts_to_spirv(name, tmp_path):
    defines = SCENES[name]
    glsl, uniforms, samplers = conv.transform(FRAG.read_text(), defines)
    if name in ZOOM_VARIANTS:
        assert ("u_noise_on" in uniforms["members"]) == ("BH_ZOOM_BAKED_NOISE" not in defines)
        assert ("radioOutflow(cam,ray,jetAxis)" in glsl) == ("BH_ZOOM_NO_JET" not in defines)
    # The transform must be self-consistent: every member referenced in the
    # body exists in the block, and the block size matches the layout.
    assert uniforms["size_bytes"] > 0
    assert len(uniforms["members"]) > 50
    assert len(samplers["bindings"]) >= 8
    assert glsl.splitlines()[0] == "#version 450"
    _body_refs_uniforms(glsl, uniforms["members"])
    if GLSLANG is None:
        pytest.skip("glslangValidator not installed")
    src = tmp_path / f"{name}.glsl"
    src.write_text(glsl)
    spv = tmp_path / f"{name}.spv"
    proc = subprocess.run(
        [GLSLANG, "--target-env", "vulkan1.2", "-S", "frag", "-o", str(spv), str(src)],
        capture_output=True,
        text=True,
        timeout=600,
    )
    assert proc.returncode == 0, proc.stdout + proc.stderr
    assert spv.stat().st_size > 1000
    if SPIRV_CROSS is not None:
        msl = subprocess.run(
            [SPIRV_CROSS, "--msl", str(spv)],
            capture_output=True,
            text=True,
            timeout=300,
        )
        assert msl.returncode == 0, msl.stderr
        assert "metal" in msl.stdout


@pytest.mark.skipif(not FRAG.exists(), reason="blackhole.frag not present")
def test_metal_check_skipped_without_xcrun(tmp_path):
    if XCRUN is not None:
        pytest.skip("xcrun present; cannot test the skip path")
    glsl, _, _ = conv.transform(FRAG.read_text(), SCENES["single"])
    assert conv.metal_check(glsl) is None


@pytest.mark.skipif(not FRAG.exists(), reason="blackhole.frag not present")
def test_tool_cli(tmp_path):
    if GLSLANG is None or SPIRV_CROSS is None:
        pytest.skip("glslangValidator or spirv-cross not installed")
    out = tmp_path / "out"
    proc = subprocess.run(
        [
            sys.executable,
            str(ROOT / "tools" / "bh_glsl_to_msl.py"),
            "--frag",
            str(FRAG),
            "--defines",
            "BH_SCENE=0",
            "BH_LIGHT=0",
            "--stage",
            "frag",
            "--to-msl",
            "--out-dir",
            str(out),
        ],
        capture_output=True,
        text=True,
        timeout=900,
    )
    assert proc.returncode == 0, proc.stdout + proc.stderr
    uniforms = json.loads((out / "blackhole.uniforms.json").read_text())
    samplers = json.loads((out / "blackhole.samplers.json").read_text())
    assert uniforms["members"]
    assert samplers["bindings"]
    assert (out / "blackhole.450.frag.glsl").exists()
    assert (out / "blackhole.450.frag.metal").exists()
    assert (out / "blackhole.frag.spv").stat().st_size > 1000
