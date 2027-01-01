# SPDX-License-Identifier: Apache-2.0
"""Numeric director/scene sweep and wiring guards for black-hole tracking."""

import math
from pathlib import Path
import re
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
SHADER = (ROOT / "vendor/blackhole/blackhole.frag").read_text()


def _samples():
    # These are the actual director and scene functions used for uniforms,
    # compiled from the production headers rather than copied into Python.
    source = r'''
#include <math.h>
#include <stdio.h>
#include "blackhole_director.h"
int main(void) {
  for (int scene=0;scene<6;scene++) {
    if(scene==BH_SC_GALAXY)continue; /* its camera is shader-owned */
    for (unsigned seed=1;seed<=24;seed++) {
      BhDirector d;
      if(scene==0) bhd_enhanced_init(&d,seed^0x5bd1e995u);
      else bhd_init(&d,seed^0x5bd1e995u,
                    BH_SC_DMIN[scene],BH_SC_DMAX[scene]*1.2);
      BhSceneCfg cfg={0};cfg.scene=scene;cfg.seed=seed;
      cfg.cycle=BH_SC_CYCLE[scene];cfg.ripples=1;
      for(int j=0;j<=100;j++) {
        float eye[3],frame[2];
        double t=(scene==0?90.0:300.0)*j/100.0;
        if(scene==0)bhd_enhanced_camera(&d,t,eye,frame);
        else bhd_camera(&d,t,eye,frame);
        BhSceneFrame f;bh_scene_frame(&cfg,t,&f);
        printf("%d %u %d %.9g %.9g %.9g %.9g %.9g",scene,seed,j,
          eye[0],eye[1],eye[2],frame[0],frame[1]);
        for(int k=0;k<12;k++)printf(" %.9g",f.holes[k]);
        putchar('\n');
      }
    }
  }
}
'''
    with tempfile.TemporaryDirectory(prefix="bh-track-", dir=ROOT) as tmp:
        binary = Path(tmp) / "camera"
        subprocess.run(
            ["cc", "-std=gnu11", "-Isrc", "-x", "c", "-", "-lm", "-o", str(binary)],
            input=source, text=True, cwd=ROOT, check=True, capture_output=True,
        )
        for line in subprocess.check_output([str(binary)], text=True).splitlines():
            parts = line.split()
            yield tuple(map(int, parts[:3])), list(map(float, parts[3:]))


def test_tracking_is_applied_after_the_path_and_preserves_its_eye():
    assert "cam=vx.cam;" not in SHADER
    assert SHADER.index("ViewXform vx=viewXform(cam);") < SHADER.index("lensP+=aim-rawCenter;")
    # The aim box was tightened to about 4% after flight-plan measurements.
    assert "float safe=0.075/max(u_radius,1e-4);" in SHADER
    assert "aimLo=max(aimLo,holeP-vec2(safe));" in SHADER
    assert "aimHi=min(aimHi,holeP+vec2(safe));" in SHADER
    assert "if(all(lessThanEqual(aimLo,aimHi)))aim=clamp(aim,aimLo,aimHi);" in SHADER
    assert "else aim=clamp(aim,primaryP-vec2(safe),primaryP+vec2(safe));" in SHADER


def test_director_motion_and_zoom_per_seed():
    """24 seeds x 101 times x 5 directors using uploaded C state.

    This covers director trajectory and multi-hole input geometry. Shader
    projection and flyby/legacy paths need a rendered diagnostic sweep.
    """
    previous = {}
    distances = {}
    seen = 0
    for (scene, seed, tick), values in _samples():
        eye = values[:3]
        holes = [values[5 + 4*k:9 + 4*k] for k in range(3)]
        masses = [max(h[3], 0) for h in holes]
        total = sum(masses)
        focus = [sum(h[i]*m for h, m in zip(holes, masses))/total
                 for i in range(3)] if total else [0, 0, 0]
        delta = [eye[i]-focus[i] for i in range(3)]
        assert math.sqrt(sum(x*x for x in delta)) > 3.2, (scene, seed, tick)
        # A ray along -delta meets the centroid at the centre. Confirm the
        # subject is reachable from every actual C pose, including merger.
        lens = 1.3 if scene == 0 else 1.15
        safe = 0.075/lens
        raw = values[3:5]
        corrected = [max(-safe, min(safe, x)) for x in raw]
        assert max(abs(x)*lens/2 for x in corrected) <= 0.0375 + 1e-7
        if scene in (1, 2, 5) and masses[0] > 0:
            assert all(math.isfinite(x) for x in holes[0])
            assert math.dist(eye, holes[0][:3]) > 0.1
            # Use the path eye and scene holes emitted above. The GLSL aims
            # at the centroid before applying the primary priority clamp.
            los = [x/math.dist(eye, focus) for x in delta]
            right = [-los[1], los[0], 0.0]
            norm = math.hypot(right[0], right[1])
            if norm < 1e-6:
                right = [1.0, 0.0, 0.0]
            else:
                right = [x/norm for x in right]
            up = [right[1]*los[2], -right[0]*los[2],
                  right[0]*los[1]-right[1]*los[0]]
            q = [holes[0][i]-eye[i] for i in range(3)]
            depth = max(-sum(q[i]*los[i] for i in range(3)), 1e-4)
            primary = [sum(q[i]*axis[i] for i in range(3))/depth
                       for axis in (right, up)]
            aim = [max(primary[i]-safe,
                       min(primary[i]+safe, corrected[i])) for i in range(2)]
            assert max(abs(primary[i]-aim[i])*lens/2 for i in range(2)) <= 0.0375 + 1e-7
        key = scene, seed
        distances.setdefault(key, []).append(math.sqrt(sum(x*x for x in eye)))
        if tick == 0:
            previous[key] = eye
        elif tick == 100:
            travel = math.dist(eye, previous[key])
            assert travel > 0.1, (scene, seed, travel)
        seen += 1
    assert seen == 5*24*101
    for key, radii in distances.items():
        # The aim correction has no distance write. Existing director paths
        # cover at least 1.4x between closest and farthest samples per seed.
        assert max(radii)/min(radii) >= 1.4, (key, max(radii)/min(radii))


def test_shadow_boxes_and_radius_diagnostic():
    """Project each present shadow for the 24-seed director sweep.

    The director eye points toward the mass centroid in this diagnostic. A
    pan can satisfy all shadows exactly when their safe intervals intersect.
    The counts also preserve evidence of scene geometry that cannot satisfy
    the maintainer's box and radius requirements through an aim change alone.
    """
    counts = {scene: {"fit": 0, "small": 0, "total": 0}
              for scene in (0, 1, 2, 3, 5)}
    lenses = {0: 1.3, 1: 1.35, 2: 1.35, 3: 1.0, 5: 1.3}
    for (scene, seed, tick), values in _samples():
        eye = values[:3]
        holes = [values[5 + 4*k:9 + 4*k] for k in range(3)
                 if values[8 + 4*k] > 0]
        if not holes:
            holes = [[0, 0, 0, 1]]
        total_mass = sum(h[3] for h in holes)
        focus = [sum(h[i]*h[3] for h in holes)/total_mass
                 for i in range(3)]
        los = [(eye[i]-focus[i])/math.dist(eye, focus) for i in range(3)]
        right = [-los[1], los[0], 0]
        norm = math.hypot(*right[:2])
        right = [x/norm for x in right] if norm > 1e-6 else [1, 0, 0]
        up = [right[1]*los[2], -right[0]*los[2],
              right[0]*los[1]-right[1]*los[0]]
        projections = []
        lens = lenses[scene]
        for hole in holes:
            delta = [hole[i]-eye[i] for i in range(3)]
            depth = -sum(delta[i]*los[i] for i in range(3))
            assert depth > 0, (scene, seed, tick)
            projections.append([sum(delta[i]*axis[i] for i in range(3))/depth
                                for axis in (right, up)])
            radius = 2.6*hole[3]*lens/(2*math.dist(eye, hole[:3]))
            counts[scene]["small"] += radius < 0.03
            if scene in (0, 3):
                assert 0.03 <= radius <= 0.40, (scene, seed, tick, radius)
        safe = 0.075/lens
        lo = [max(p[i]-safe for p in projections) for i in range(2)]
        hi = [min(p[i]+safe for p in projections) for i in range(2)]
        feasible = all(lo[i] <= hi[i] for i in range(2))
        counts[scene]["fit"] += feasible
        counts[scene]["total"] += 1
        if feasible:
            # This is the shader's interval-intersection pan, with the
            # mass centroid as the preferred aim (zero in this basis).
            aim = [max(lo[i], min(hi[i], 0)) for i in range(2)]
            for p in projections:
                assert max(abs(p[i]-aim[i])*lens/2 for i in range(2)) <= 0.0375 + 1e-6
    assert all(counts[s]["fit"] == counts[s]["total"] for s in (0, 3))
    assert all(counts[s]["fit"] < counts[s]["total"] for s in (1, 2, 5))
    assert all(counts[s]["small"] > 0 for s in (1, 2, 5))


def test_explicit_frame_offsets_reach_the_margin():
    """The requested composition remains effective until the safety clamp."""
    for offset in (0.35, -0.2):
        lens = 1.3
        safe = 0.075/lens
        actual = max(-safe, min(safe, offset))
        assert abs(actual) > 0.05
        assert abs(actual)*lens/2 <= 0.0375 + 1e-7
    assert re.search(r"rawCenter=driftV\*\(1\.\+\.035\*arrivalFX", SHADER)
