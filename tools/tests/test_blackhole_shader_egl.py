# SPDX-License-Identifier: Apache-2.0
"""Compile the production shader specializations with the installed GLES driver."""
import importlib.util
from itertools import product
from pathlib import Path
import re
import sys
import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from bh_zoom_variants import ZOOM_VARIANTS  # noqa: E402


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


def wormhole_source():
    """The scene shader load() puts in before main() (src/bh_wormhole_glsl.h)."""
    header = (ROOT / "src/bh_wormhole_glsl.h").read_text()
    body = header.split("bh_wormhole_glsl[] =", 1)[1].split(";\n#endif", 1)[0]
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    return "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', body)).replace("\\n", "\n")


def shader_variants():
    scenes = re.search(r'#define BH_SCENES "([^"]+)"',
                       (ROOT / "src/blackhole_scenes.h").read_text())[1].split(",")
    # Mirror load() and bh_infall_setup() in gles3_blackhole.c. Palette
    # transport constants and streak amplitudes do not change the shader paths.
    sprite_paths = {
        "single": [("INFALL_CAMERA",), ("INFALL_CAMERA", "TIDAL"),
                   ("INFALL_CAMERA", "AMBIENT_VOLUMES"),
                   ("INFALL_CAMERA", "AMBIENT_VOLUMES", "TIDAL")],
        "tidal-disruption": [("INFALL_CAMERA",)],
        "galaxy-zoom": [("INFALL_CAMERA", "AMBIENT_VOLUMES")],
        "quasar": [("INFALL_CAMERA", "AMBIENT_VOLUMES")],
    }
    for scene, name in enumerate(scenes):
        if name in {"random", "pulsar", "magnetar", "supernova-remnant", "type-ia", "core-collapse", "grb"}:  # all but the first are cells only
            continue
        light_modes = (0, 1) if name in {"binary", "merger", "three-body"} else (0,)
        hosts = (0, 1) if name in {"single", "quasar"} else (0,)
        for lite, thermal, streaks, light in product((0, 1), (0, 1), (0, 1), light_modes):
            paths = [()]
            if name == "single":
                paths += [("INFALL_CAMERA",), ("KERR",), ("TIDAL",)]
            if name == "galaxy-zoom":
                paths += [("INFALL_CAMERA",)]  # baked dust, separate cluster pass
            if name in {"single", "galaxy-zoom", "quasar"}:
                paths += [("INFALL_CAMERA", "AMBIENT_VOLUMES"), ("AMBIENT_VOLUMES",)]
            if name == "galaxy-zoom":
                paths = [path + tuple(flag[3:] for flag in flags)
                         for path in paths for flags in ZOOM_VARIANTS.values()]
            if name == "tidal-disruption":
                paths += [("TIDAL",), ("TIDAL", "INFALL_CAMERA")]
                if not lite:
                    paths += [("TDE_SOLID",)] + [(*p, "TDE_SOLID") for p in paths[1:]]
            for path, host in product(paths, hosts):
                yield scene, name, lite, thermal, streaks, light, path, host
            for path in sprite_paths.get(name, []):
                yield scene, name, lite, thermal, streaks, light, (*path, "INFALL_SPRITE"), 0


@pytest.mark.parametrize("scene,name,lite,thermal,streaks,light,path,host", tuple(shader_variants()))
def test_shader_driver_compile(context, egl, scene, name, lite, thermal, streaks, light, path, host):
    text = (ROOT / "vendor/blackhole/blackhole.frag").read_text()
    first, rest = text.split("\n", 1)
    defines = dict(SCENE=scene, LIGHT=light, LITE=lite, THERMAL=thermal, HOST_GALAXY=host)
    defines.update(dict.fromkeys(path, 1))
    if streaks:
        defines.update(DISK_STREAKS=1, STREAK_RADIAL=1.732050808, STREAK_AZIMUTH=.577350269)
    preamble = "".join(f"#define BH_{key} {value}\n" for key, value in defines.items())
    if name == "wormhole":
        before, main = rest.split("\nvoid main(){", 1)
        rest = f"{before}\n{wormhole_source()}void main(){{{main}"
    stage = egl.GL_VERTEX_SHADER if "INFALL_SPRITE" in path else egl.GL_FRAGMENT_SHADER
    shader = context.compile(f"{first}\n{preamble}{rest}", stage, f"{name}: {defines}")
    context.delete_shader(shader)
