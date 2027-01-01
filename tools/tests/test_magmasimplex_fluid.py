# SPDX-License-Identifier: Apache-2.0
"""The fluid engine's C side and its simulation shaders agree.

An unset uniform reads as zero, which draws a flat white frame with no GL
error, so these checks need no GPU.
"""

import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[2]
SHADERS = ROOT / "vendor/magmasimplex"
SOURCE = (ROOT / "src/gles3_magmasimplex.c").read_text()
SIM = sorted(SHADERS.glob("sim_*.frag")) + sorted(SHADERS.glob("sim3d_*.frag"))


def _names():
    table = re.search(r"SIM_NAMES\[SIM_UNIFORM_COUNT\] = \{(.*?)\};", SOURCE, re.S)
    return set(re.findall(r'"(u_\w+)"', table.group(1)))


def test_every_simulation_uniform_is_set():
    declared = {}
    for path in SIM:
        for name in re.findall(r"^uniform\s+\w+\s+(u_\w+)", path.read_text(), re.M):
            declared.setdefault(name, path.name)
    missing = {n: f for n, f in declared.items() if n not in _names()}
    assert not missing
    body = SOURCE[SOURCE.index("static void sim_set_common") :]
    body = body[: body.index("\n}\n")]
    index = re.search(r"enum \{ U_SRC,(.*?)\};", SOURCE, re.S).group(0)
    for enum in re.findall(r"\bU_[A-Z0-9_]+\b", index):
        assert enum in body, enum


def test_locations_are_per_program():
    assert "glGetUniformLocation(p, SIM_NAMES[u])" in SOURCE
    assert "u_sim_" not in SOURCE


def test_3d_slice_coordinate_is_normalized():
    want = "zi / (u_atlas_slices * u_atlas_slices - 1.0)"
    for path in sorted(SHADERS.glob("sim3d_*.frag")):
        text = path.read_text()
        if "fragToLocalXYZ" in text:
            assert want in text, path.name


def test_phase_update_descends_the_potential():
    """Allen-Cahn is phi - dt*mu; the plus sign drives every blob to nothing."""
    for name in ("sim_phase.frag", "sim3d_phase.frag"):
        text = (ROOT / "vendor/magmasimplex" / name).read_text()
        assert "pC - u_dt * 8.0 * mu" in text, name


def test_buoyancy_is_per_second():
    for name in ("sim_buoyancy.frag", "sim3d_buoyancy.frag"):
        text = (ROOT / "vendor/magmasimplex" / name).read_text()
        assert "u_buoy_alpha * u_dt" in text, name


def test_render_returns_to_the_callers_framebuffer():
    """With a scaled render size the target is not framebuffer 0."""
    text = (ROOT / "src/gles3_magmasimplex.c").read_text()
    assert "glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target)" in text
    assert "glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)target)" in text
