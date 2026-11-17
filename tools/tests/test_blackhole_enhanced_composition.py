# SPDX-License-Identifier: Apache-2.0
"""Enhanced director composition from the C camera state uploaded to the shader."""

import math
import pathlib
import re
import subprocess
import tempfile


ROOT = pathlib.Path(__file__).resolve().parents[2]
SOURCE = (ROOT / "src/gles3_blackhole.c").read_text()


def test_enhanced_director_composition():
    """At 4 and 30 seconds, projected disk size and eye elevation must differ."""
    assert "bhd_enhanced_init(&s->dir" in SOURCE
    assert "bhd_enhanced_camera(&s->dir,t,cp,s->frame)" in SOURCE
    assert re.search(
        r"bh_frame_uniforms\(s,bt,treal\);.*?if\(enh_director\)\{.*?"
        r"bh_view_geom\(s,bt,&s->di,&s->dpang\);",
        SOURCE,
        re.DOTALL,
    )
    assert re.search(r"s->di=g_b\.disk_incl;s->dpang=g_b\.disk_pa;", SOURCE)
    assert "el=asinf(fminf(fmaxf(ce,-1.f),1.f));" in SOURCE
    assert "s->v[1]=BH_ENH_LENS" in SOURCE

    harness = r'''
#include <math.h>
#include <stdio.h>
#include "blackhole_director.h"
int main(void) {
    BhDirector d;
    float eye[3], frame[2];
    bhd_enhanced_init(&d, 0x5bd1e995u);
    const int times[] = {4, 18, 30};
    for (int i = 0; i < 3; i++) {
        int t = times[i];
        bhd_enhanced_camera(&d, t, eye, frame);
        double r = sqrt(eye[0]*eye[0]+eye[1]*eye[1]+eye[2]*eye[2]);
        double e = asin(eye[2]/r);
        /* The shader's p=(...)/resolution.y/u_radius: a projected disk
           radius R covers roughly lens*R*sin(e)/r of frame height. */
        printf("%.9f %.9f %.9f\n", r, e, BH_ENH_LENS*12.0*sin(e)/r);
    }
}
'''
    with tempfile.TemporaryDirectory(prefix="bh-composition-", dir=ROOT) as tmp:
        binary = pathlib.Path(tmp) / "camera"
        subprocess.run(
            ["cc", "-std=gnu11", "-Isrc", "-x", "c", "-", "-lm", "-o", str(binary)],
            input=harness,
            text=True,
            cwd=ROOT,
            check=True,
            capture_output=True,
        )
        frames = [tuple(map(float, line.split())) for line in subprocess.check_output(
            [str(binary)], text=True
        ).splitlines()]

    (r4, e4, size4), (r18, e18, _), (r30, e30, size30) = frames
    assert 0.35 <= size4 <= 0.85, frames
    assert r18 < r4 * 0.8, frames
    assert r30 < r4 * 0.8, frames
    assert math.degrees(e4 - e30) > 12, frames
    assert math.degrees(e30 - e18) > 3, frames
    assert size30 > 0.15, frames
