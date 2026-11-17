# SPDX-License-Identifier: Apache-2.0
"""Compile the production shader specializations with the installed GLES driver."""
import importlib.util
from pathlib import Path
import pytest

ROOT = Path(__file__).resolve().parents[2]


@pytest.fixture(scope="module")
def egl():
    """Load the EGL helper at fixture time.

    An import-time exec_module makes collection fail on hosts without a
    working GLES driver, even when these tests are deselected.
    """
    spec = importlib.util.spec_from_file_location(
        "jet_egl", ROOT / "tools/jet-validation/jet_outward_proof.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


@pytest.fixture(scope="module")
def context(egl):
    try:
        gl = egl.Gl()
    except egl.GlError as error:
        pytest.skip(str(error))
    yield gl
    gl.close()


@pytest.mark.parametrize("scene", range(7))
@pytest.mark.parametrize("light", (0, 1))
def test_shader_driver_compile(context, egl, scene, light):
    text = (ROOT / "vendor/blackhole/blackhole.frag").read_text()
    first, rest = text.split("\n", 1)
    text = f"{first}\n#define BH_SCENE {scene}\n#define BH_LIGHT {light}\n{rest}"
    context.compile(text, egl.GL_FRAGMENT_SHADER, f"scene={scene},light={light}")
