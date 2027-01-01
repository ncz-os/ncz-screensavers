"""The voxel and ray-marched views of a scene must state the same figures."""

import os
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]  # the shaders are found from here
BINARY = os.environ.get("NCZ_BH_TEST_BINARY")
MODEL = ("mass", "rs_km", "tg", "obj_name", "mass_basis", "spin", "spin_basis",
         "has_spin", "isco_rs", "sim_s", "time_rate")
CAMERA = ("has_camera", "camera_rs", "has_inclination", "inclination_deg", "redshift",
          "lapse", "shadow_deg", "flyby", "encounter", "phase", "has_periapsis")
# Scenes both engines draw. Left out: the galaxy (two cameras of its own), the
# X-ray binary (the ray view shows the hole alone) and the scenes only the
# cells draw.
SCENES = ("single", "binary", "merger", "tidal-disruption", "three-body", "quasar",
          "birth-collapse", "birth-neutron")


def readouts(tmp_path, scene, engine):
    dump = tmp_path / f"{scene}-{engine}.txt"
    env = dict(os.environ, NCZ_BH_READOUT_DUMP=str(dump), NCZ_HARNESS_HEADLESS="320x180",
               EGL_PLATFORM="surfaceless", HOME=str(tmp_path))
    # Nothing from the caller's shell may choose or change the renderer.
    for name in ("NCZ_BH_VOXEL_CUBES", "NCZ_BH_VOXEL_NO_CELLS", "LIBGL_ALWAYS_SOFTWARE"):
        env.pop(name, None)
    env["NCZ_BLACKHOLE_BACKGROUND"] = "off"  # ray march in this process
    subprocess.run([BINARY, f"--scene={scene}", f"--render={engine}", "--seed=12345", "--autotour=on",
                    f"--capture={tmp_path / 'f.png'}", "--capture-size=320x180",
                    "--capture-at=14", "--capture-frames=1", "--capture-fps=1"],
                   cwd=ROOT, env=env, check=True, capture_output=True, timeout=500)
    return dict(line.split("=", 1) for line in dump.read_text().splitlines())


@pytest.mark.skipif(not BINARY, reason="NCZ_BH_TEST_BINARY not set")
@pytest.mark.parametrize("scene", SCENES)
def test_readouts_match(tmp_path, scene):
    voxel = readouts(tmp_path, scene, "voxel")
    ray = readouts(tmp_path, scene, "raymarch")
    for key in MODEL + CAMERA:
        if key in ("camera_rs", "inclination_deg", "redshift", "lapse", "shadow_deg"):
            assert float(voxel[key]) == pytest.approx(float(ray[key]), rel=1e-3, abs=0.01), key
        else:
            assert voxel[key] == ray[key], key
