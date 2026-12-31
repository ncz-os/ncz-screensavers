# SPDX-License-Identifier: Apache-2.0
"""Render the production orbital-plane shader without sky, camera, or lens motion."""

import runpy
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parents[2]

# Unroll the disk into a strip. Columns cover a full turn and rows run
# from the cavity to 1.5 times the annulus width, including the debris.
PROBE = """
#undef main
uniform vec4 patchDisk;  // center, inner and outer radius
uniform float insideCameraFade;
uniform float primaryDisk;
void main(){
 vec2 uv=gl_FragCoord.xy/256.;
 float a=6.2831853*uv.x, r=mix(patchDisk.z,patchDisk.w,1.5*uv.y);
 vec2 xy=patchDisk.xy+r*vec2(cos(a),sin(a));
 g_cam=insideCameraFade>.5 ? vec3(xy,.01) : vec3(0.,0.,60.);
 g_photon=vec3(0.,0.,1.);
 fragColor=vec4(shadePlane(vec3(xy,0.),0.,primaryDisk>.5?0:2),1.);
}
"""


@pytest.fixture(scope="module")
def gpu():
    harness = runpy.run_path(str(ROOT / "tools/bh-parity/gpu_eval.py"))
    try:
        gl = harness["GPU"]()
    except harness["egl"].GlError as error:
        pytest.skip(str(error))
    yield gl
    gl.ctx.close()


@pytest.mark.parametrize("scene", [1, 2, 5], ids=["binary", "inspiral", "three-body"])
@pytest.mark.parametrize("lite", [0, 1], ids=["full", "lite"])
def test_advected_fold(gpu, scene, lite):
    shader = (ROOT / "vendor/blackhole/blackhole.frag").read_text()
    version, body = shader.split("\n", 1)
    program = gpu.program(f"""{version}
#define BH_SCENE {scene}
#define BH_LITE {lite}
#define BH_LIGHT {lite}
#define main sceneMain
{body}
{PROBE}""")

    def uniform(name, *args):
        setter = gpu.g.glUniform1f if len(args) == 1 else gpu.g.glUniform4f
        setter(gpu.loc(program, name), *args)

    uniform("u_isco", 1.5 if scene == 5 else 3)
    uniform("u_disk_model[2]", 1.5 if scene == 5 else 3, 0, 1, 1)
    uniform("u_disk_exposure", 0, 0, 0, 1)
    uniform("u_seed", 12345)
    uniform("u_rotation", 2)
    uniform("u_pal_a", 3)
    uniform("u_disk_emission", 1)
    # Leave the smooth sheet's u_density at zero to isolate the fold.
    if scene == 5:
        uniform("u_scn", 5.2, 0, 0, 0)
        uniform("u_fx", 0, 0, 1, 0)
        uniform("u_holes[2]", 8, 0, 0, .8)
        uniform("u_tide[6]", 0, 0, 1, 2)
        uniform("u_tide[7]", 0, 0, 1, 0)
        uniform("patchDisk", 8, 0, .8 * 1.5, .8 * 5.2)
    else:
        inner, outer = (24, 33) if scene == 1 else (9, 17)
        # The shared disk is now in total Schwarzschild radii.
        uniform("u_holes[0]", 0, 0, 0, 1)
        uniform("u_fx", 0, 0, 0, 1)
        if scene == 2:
            uniform("u_gw2", 16, 52.5, 9, 0)
        uniform("u_scn", 6, inner, outer, .45)
        uniform("patchDisk", 0, 0, inner, outer)

    def render(phase, strength=1):
        uniform("u_fold", strength, 4.2, phase, 621)
        return gpu.draw()[:, :, 0]

    try:
        frame = render(56)
        later = render(57)
        # Check independent bands inside the disk. A change confined to the
        # rim or a uniform glow cannot supply fine structure across all three.
        for band in (slice(25, 75), slice(75, 125), slice(125, 165)):
            values = frame[band]
            assert np.mean(np.abs(np.diff(values, axis=1))) > .005
            assert np.mean(np.abs(values - later[band])) > .005

        # Bright isolated grains should survive past the nominal outer edge.
        debris = frame[180:205]
        neighbors = np.maximum(np.roll(debris, 1, axis=1), np.roll(debris, -1, axis=1))
        assert np.count_nonzero(debris - neighbors > .01) > 10
        if scene == 5:
            # Beyond the former hard cutoff at 5.2 + 1 hole radii.
            assert frame[222:236].max() > .001
        else:
            # The camera fade must erase the entire ring, including grains
            # outside its nominal radius. Disable folds to check the cavity
            # for sheet or debris light without the intentional gas streams.
            uniform("insideCameraFade", 1)
            assert not render(56).any()
            uniform("insideCameraFade", 0)
            uniform("u_density", 1)
            uniform("u_temperature", 1)
            uniform("patchDisk", 0, 0, 0, outer)
            disk = render(56, strength=0)
            assert not disk[:int(.45 * inner / (1.5 * outer) * 256)].any()
            assert disk.max() > .001
            uniform("u_density", 0)
        # Probe a local disk separately from the shared ring.
        uniform("primaryDisk", 1)
        uniform("u_disk_model[0]", 1.5, 0, 1, 1)
        uniform("u_scn", 5.2, 0, 0, 0)
        uniform("u_fx", 0, 0, 1, 1)
        uniform("u_holes[0]", 8, 0, 0, 0.8)
        uniform("u_tide[0]", 0, 0, 1, 2)
        uniform("u_tide[1]", 0, 0, 1, 0)
        uniform("patchDisk", 8, 0, 0.8 * 1.5, 0.8 * 5.2)
        # Unresolved orbits erase the fast core pattern. The slower
        # tidal fringe should still have isolated knots beyond the rim.
        uniform("u_disk_exposure", 500, 0, 0, 1)
        averaged = render(56)
        core = averaged[50:80]
        assert core.mean() > 0.1
        assert np.abs(np.diff(core, axis=1)).mean() < 0.003
        edge = averaged[180:205]
        adjacent = np.maximum(np.roll(edge, 1, axis=1), np.roll(edge, -1, axis=1))
        assert np.count_nonzero(edge - adjacent > 0.01) > 10
        uniform("u_disk_exposure", 0, 0, 0, 1)
        assert not render(56, strength=0).any()
        uniform("u_disk_emission", 0)
        assert not render(56).any()
    finally:
        gpu.g.glDeleteProgram(program)


@pytest.mark.parametrize("lite", [0, 1], ids=["rich", "light"])
@pytest.mark.parametrize("scene", [1, 2, 5], ids=["binary", "inspiral", "three-body"])
def test_multihole_shadow_and_handoff(gpu, scene, lite):
    """Include foreground crossings, then measure capture at the atlas handoff."""
    version, body = (
        (ROOT / "vendor/blackhole/blackhole.frag").read_text().split("\n", 1)
    )
    program = gpu.program(f"""{version}
#define BH_SCENE {scene}
#define BH_LIGHT {lite}
#define BH_LITE {lite}
#define main sceneMain
{body}
#undef main
void main(){{
 vec2 b=(gl_FragCoord.xy-128.)/26.;
 vec3 eye=vec3(0.,-28.,10.);
 vec3 ray=normalize(-eye+vec3(b.x,b.y*.33634,b.y*.94174));
 if(u_fx.z==0.){{
  eye=vec3(0.,0.,15.);
  vec2 tang=b*sqrt(1.-1./15.)/15.;
  ray=vec3(tang,-sqrt(1.-dot(tang,tang)));
 }}
 vec3 color=vec3(0.),d,o;float trans=1.;bool cap;
 g_cam=eye;
 traceMulti(eye,ray,0.,color,trans,cap,d,o);
 fragColor=vec4(radioColor(color),float(cap));
}}""")

    def uniform(name, *args):
        setter = gpu.g.glUniform1f if len(args) == 1 else gpu.g.glUniform4f
        setter(gpu.loc(program, name), *args)

    try:
        uniform("u_seed", 7)
        uniform("u_time", 16)
        uniform("u_max_steps", 200)
        uniform("u_pal_a", 1)
        uniform("u_lensing", 1)
        uniform("u_density", 1)
        uniform("u_rotation", 1)
        uniform("u_beaming", 1)
        uniform("u_temperature", 0.9)
        uniform("u_disk_emission", 1)
        uniform("u_fold", 1, 4, 56, 7)
        uniform("u_scn", 6, 26, 38, 0.4)
        uniform("u_fx", 0, 0, 1, 1.24)
        uniform("u_gw2", 16, 52.5, 9, 0)
        uniform("u_holes[0]", 0, 0, 0, 1)
        uniform("u_holes[1]", 14, 0, 0, 8 / 30)
        uniform("u_disk_exposure", 23.7, 88.86, 18.7, 1)
        uniform("u_disk_model[0]", 2, 0.55, 2, 1)
        uniform("u_disk_model[1]", 2, 0.55, 4, 1)
        uniform("u_disk_model[2]", 3, 0, 1, 1)
        uniform("u_tide[0]", 0, 0, 1, 2)
        uniform("u_tide[1]", 0.15, 0, 0.988686, 0)
        uniform("u_tide[3]", 0, 0, 1, 2)
        uniform("u_tide[4]", 0, 0, 1, 0)
        if scene == 5:
            uniform("u_holes[2]", -10, 3, 0, 0.8)
            uniform("u_tide[6]", 0, 0, 1, 2)
            uniform("u_tide[7]", 0, 0.3, 0.95394, 0)
            uniform("u_scn", 5.2, 0, 0, 0)
        frame = gpu.draw()
        captured = frame[:, :, 3] > 0.5
        assert captured[128, 128]
        # Sheets in front of a shadow stay visible; only the march decides capture.
        assert frame[captured, :3].max() > 0.001
        assert np.percentile(frame[~captured, 0], 90) > 0.1
        uniform("u_pal_a", 6)
        radio = gpu.draw()
        assert np.percentile(radio[~captured, 0], 90) > 0.1
        uniform("u_disk_emission", 0)
        empty = gpu.draw()
        assert not empty[:, :, :3].any()
        assert np.array_equal(empty[:, :, 3], frame[:, :, 3])

        if scene != 2:
            return

        # Once the centers coincide, the march and the single-hole atlas
        # must agree on the critical curve to within one sample.
        uniform("u_holes[1]", 0, 0, 0, 0)
        uniform("u_fx", 0, 0, 0, 1)
        uniform("u_gw2", 53.9, 52.5, 9, 0)
        hit = gpu.draw()[:, :, 3] > 0.5
        y, x = np.indices(hit.shape) - 127.5
        impact = np.hypot(x, y) / 26
        critical = np.sqrt(27) / 2
        assert impact[hit].max() < critical + 1 / 26
        assert impact[~hit].min() > critical - 1 / 26
    finally:
        gpu.g.glDeleteProgram(program)


def test_local_orbital_averaging(gpu):
    """Face-on, compare temperature and angular contrast at fixed radius."""
    shader = (ROOT / "vendor/blackhole/blackhole.frag").read_text()
    version, body = shader.split("\n", 1)
    program = gpu.program(f"""{version}
#define BH_SCENE 0
#define BH_LITE 1
#define main sceneMain
{body}
#undef main
uniform float oblique;
void main(){{
 vec2 uv=gl_FragCoord.xy/256.;
 float a=6.2831853*uv.x, r=3.+11.*uv.y;
 g_dout=14.;
 g_photon=vec3(oblique,0.,sqrt(1.-oblique*oblique));
 vec3 p=vec3(r*cos(a),r*sin(a),0.);
 fragColor=vec4(disk_color_folded(p,vec3(0.,0.,1.),0.),g_cov);
}}""")

    def uniform(name, *args):
        setter = gpu.g.glUniform1f if len(args) == 1 else gpu.g.glUniform4f
        setter(gpu.loc(program, name), *args)

    def sample(mass, phase):
        uniform("u_time", phase)
        uniform("u_fold", 1, 4.9, 40 + phase, 621)
        uniform("u_disk_model[0]", 3, 0, (1e6 / mass)**.055, 1.7 * (10 / mass)**.055)
        uniform("u_disk_exposure", .022 / (2 * np.pi * mass * 4.92549e-6), 0, 0, 1)
        return gpu.draw()

    try:
        uniform("u_seed", 12345)
        uniform("u_rotation", 1)
        uniform("u_pal_a", 2)
        uniform("u_temperature", .65)
        uniform("u_disk_emission", 1)
        # Isolate the extra filament light from the thermal sheet.
        # Rows 36..55 are ~4.6..5.4 Rs, fully averaged for 10 solar masses.
        inner = slice(36, 56)
        outer = slice(155, 196)
        fast = sample(10, 16)
        slow = sample(1e9, 16)
        assert fast[inner, :, 2].mean() > fast[inner, :, 0].mean()
        assert slow[inner, :, 2].mean() < slow[inner, :, 0].mean()
        assert fast[inner, :, 0].min() > .1
        assert fast[inner, :, 0].std(axis=1).mean() < .001
        assert slow[inner, :, 0].std(axis=1).mean() > .01
        later = sample(10, 18)
        assert np.abs(fast[inner] - later[inner]).mean() < .001
        assert np.abs(fast[outer] - later[outer]).mean() > .005
        for image in (fast, slow):
            assert image[-1, :, 3].max() < .001
            assert image[188, :, 3].std() > .02

        # Averaging removes orbiting knots, preserving the viewing-angle
        # asymmetry. Reverse rotation with the same observer and zero spin.
        uniform("oblique", .8)
        uniform("u_beaming", 1)
        approaching = sample(10, 16)[inner, :, :3]
        uniform("u_rotation", -1)
        reversed_flow = sample(10, 16)[inner, :, :3]
        assert approaching[:, 192].mean() > 2 * approaching[:, 64].mean()
        assert reversed_flow[:, 64].mean() > 2 * reversed_flow[:, 192].mean()
    finally:
        gpu.g.glDeleteProgram(program)


def test_no_artificial_light_on_empty_multihole_lens():
    shader = (ROOT / "vendor/blackhole/blackhole.frag").read_text()
    assert "gwGlow" not in shader
    trace = shader.split("void traceMulti", 1)[1].split("#if BH_SCENE==3", 1)[0]
    assert "jet_tint()" not in trace


def test_radio_map_samples(gpu):
    shader = (ROOT / "vendor/blackhole/blackhole.frag").read_text()
    version, body = shader.split("\n", 1)
    program = gpu.program(f"""{version}
#define BH_SCENE 0
#define main sceneMain
{body}
#undef main
void main(){{
 fragColor=vec4(ehtSrgb((gl_FragCoord.x-.5)/255.),1.);
}}""")
    try:
        row = gpu.draw()[0, :, :3]
        # ehtplot afmhot_10us samples, including its sharp high-end knee.
        assert np.allclose(row[[16, 128, 192, 250, 255]], [
            [.271155, 0, 0], [.804892, .304893, 0], [1, .619494, .119517],
            [.998300, .998505, .596729], [1, 1, 1]], atol=.001)
        assert np.max(row[:, 2] - row[:, 1]) < .002
    finally:
        gpu.g.glDeleteProgram(program)


def test_warp_intersection_and_spin_lock(gpu):
    """Send parallel rays through a tilted sheet with a twisted outer edge."""
    version, body = (ROOT / "vendor/blackhole/blackhole.frag").read_text().split("\n", 1)
    program = gpu.program(f"""{version}
#define BH_SCENE 1
#define main sceneMain
{body}
#undef main
void main(){{
 vec2 xy=(gl_FragCoord.xy-128.)/20.;
 vec3 o=vec3(xy,10.);
 float t=sheetHit(0,o,vec3(0.,0.,-1.),20.);
 vec3 p=vec3(xy,10.-t);
 vec3 n=annulusNormal(0,length(p));
 fragColor=vec4(p.z,n.xy,dot(n,p));
}}""")
    def set4(name, *v):
        gpu.g.glUniform4f(gpu.loc(program, name), *v)
    try:
        set4("u_holes[0]", 0, 0, 0, 1)
        set4("u_fx", 0, 0, 1, 0)
        set4("u_scn", 6, 0, 0, 0)
        set4("u_disk_model[0]", 1, .8, 1, 1)
        set4("u_tide[0]", .6, 0, .8, 2.5)
        set4("u_tide[1]", 0, -.6, .8, .6)
        hits = gpu.draw()
        assert abs(hits[128, 158, 0] + .75 * 1.525) < .002
        assert hits[228, 128, 0] > 3
        assert abs(hits[128, 248, 0]) < .03
        assert np.max(np.abs(hits[hits[:, :, 0] < 10, 3])) < .005
        set4("u_tide[0]", 0, 0, 1, 2.5)
        set4("u_tide[1]", 0, 0, 1, .6)
        flat = gpu.draw()[:, :, 0]
        assert np.max(np.abs(flat[flat < 10])) < .002
    finally:
        gpu.g.glDeleteProgram(program)


def test_settled_remnant_matches_single(gpu):
    """Equal spin, mass, radius and ray must give the same local emission."""
    version, body = (ROOT / "vendor/blackhole/blackhole.frag").read_text().split("\n", 1)
    def sample(scene, at):
        program = gpu.program(f"""{version}
#define BH_SCENE {scene}
#define BH_LITE 1
#define main sceneMain
{body}
#undef main
void main(){{
 vec2 xy=(gl_FragCoord.xy-128.)/10.;
 g_photon=vec3(.8,0.,.6);
 fragColor=vec4(disk_color_folded(vec3(xy,0.),vec3(0.,0.,1.),0.),g_cov);
}}""")
        try:
            for name, value in {
                "u_pal_a": 1,
                "u_rotation": 1,
                "u_disk_emission": 1,
                "u_temperature": 0.7,
                "u_density": 1,
                "u_isco": 2,
            }.items():
                gpu.g.glUniform1f(gpu.loc(program, name), value)
            for name, args in {f"u_disk_model[{2 if scene else 0}]": (2, .55, 1, 1),
                               "u_disk_exposure": (0, 0, 0, 1), "u_fold": (1, 4.2, 68, 124),
                               "u_gw2": (at, 52.5, 9, 0), "u_scn": (0, 9, 14, 1),
                               "u_fx": (0, 0, 0, 1)}.items():
                gpu.g.glUniform4f(gpu.loc(program, name), *args)
            return gpu.draw()
        finally:
            gpu.g.glDeleteProgram(program)
    single = sample(0, 68)
    assert single[:, :, 0].max() > .1
    assert np.allclose(sample(2, 68), single, atol=2e-4)
    assert np.mean(np.abs(sample(2, 57) - single)) > .01


def test_critical_impact_and_projected_spin(gpu):
    """Measure the shadow in impact coordinates before foreground emission."""
    version, body = (ROOT / "vendor/blackhole/blackhole.frag").read_text().split("\n", 1)
    program = gpu.program(f"""{version}
#define BH_SCENE 2
#define main sceneMain
{body}
#undef main
float impact(vec2 b,vec3 axis,float spin){{
 float R=30.,scale=sqrt(1.-1./R)/R;
 vec2 t=b*scale;
 vec3 ray=vec3(t,-sqrt(1.-dot(t,t)));
 vec3 bent=spinRay(vec3(0.,0.,R),ray,axis,spin);
 return length(bent.xy)/scale;
}}
void main(){{
 vec2 b=(gl_FragCoord.xy-128.)/32.;
 vec3 axis=vec3(0.,1.,0.);
 fragColor=vec4(impact(b,axis,0.),impact(b,axis,.998),
                impact(b,vec3(0.,0.,1.),.998),BH_CRITICAL_IMPACT);
}}""")
    try:
        frame = gpu.draw()
        assert np.isclose(frame[0, 0, 3] * 2, np.sqrt(27))
        assert np.allclose(frame[:, :, 0], frame[:, :, 2])
        inside = frame[:, :, :2] < frame[:, :, 3:]
        # 32 pixels per Rs, equivalent to 16 pixels per GM/c².
        assert abs(inside[128, :, 0].sum() / 32 - np.sqrt(27)) < .04
        mid = np.flatnonzero(inside[128, :, 1])
        high = np.flatnonzero(inside[192, :, 1])
        assert mid.mean() > 128 + 16
        assert high[0] - mid[0] < mid[-1] - high[-1]
    finally:
        gpu.g.glDeleteProgram(program)
