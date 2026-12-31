"""Geometric checks for the bounded stellar slab sampling interval.

The interval is executed from the production shader text, not from a private
copy of the formula: ``_program`` lifts ``galaxy()`` (and with it ``galDisk()``)
verbatim out of vendor/blackhole/blackhole.frag, splices a two-float readout in
after the shipped ``last`` assignment, and compiles it on EGL. A shader edit
that moves the bound therefore changes what these assertions see, and a rename
cannot leave a hand-written twin drifting behind.

Contract under test: galDisk() rejects any footprint with p = X / max(u_gal.z,1)
satisfying p^2 >= 36, so the slab must only be sampled where it intersects the
disk footprint. In particular a ray that never enters that footprint must yield
an empty interval, not a chord that runs out to a sphere of radius 6*Rd the ray
never reaches.
"""
import importlib.util
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
INVALID = -1.0e6  # probe sentinel for "last > first is false"


def _blackhole_text():
    return (ROOT / 'vendor/blackhole/blackhole.frag').read_text()


def _galaxy_fn(text, host=False):
    """Lift the galaxy() under test out of the production shader text.

    The BH_SCENE==4 galaxy-zoom branch and the BH_HOST_GALAXY branch are
    separate functions with the same signature; the default lifts the first
    (galaxy-zoom), while host=True lifts the host-galaxy one exercised by the
    quasar and supermassive single-hole scenes.
    """
    start = text.index('vec3 galaxy(vec3 o,vec3 d)')
    if host:
        start = text.index('vec3 galaxy(vec3 o,vec3 d)', start + 1)
    return text[start:text.index('\n}\n', start) + 3]


def _galdisk_fn(text):
    start = text.index('vec3 galDisk(vec2 X,float footprint')
    return text[start:text.index('\n}\n', start) + 3]


@pytest.fixture(scope='module')
def gpu():
    spec = importlib.util.spec_from_file_location(
        'gpu_eval', ROOT / 'tools/bh-parity/gpu_eval.py')
    module = importlib.util.module_from_spec(spec)
    try:
        spec.loader.exec_module(module)
    except OSError:  # pragma: no cover - no libEGL on this machine
        pytest.skip('EGL is unavailable')
    try:
        instance = module.GPU()
    except module.egl.GlError as error:
        pytest.skip(str(error))
    yield instance
    instance.ctx.close()


def _inject(source):
    """Instrument the production galaxy() where it finishes the slab bound.

    The probe assignment is inserted immediately after the line that computes
    ``last`` inside galaxy(), so the value the shader returns is the one the
    shipped code computes -- changing the bound, or the footprint test feeding
    it, changes the result. galaxy() then returns through its own early-out so
    no texture is sampled.
    """
    start = source.index('vec3 galaxy(vec3 o,vec3 d)')
    marker = ' float last='
    position = source.index(marker, start)
    position = source.index('\n', position) + 1
    probe = 'g_probeFirst=first;g_probeLast=last;'
    instrumented = source[:position] + ' ' + probe + '\n' + source[position:]
    if 'if(u_zoom.w<=0.)return vec3(0.);' not in instrumented:
        raise AssertionError('galaxy() shape changed; update the probe')
    return instrumented.replace(
        # MAIN_CALL is replaced with the probe read; galaxy() itself only
        # reports what its shipped bound produced.
        'if(u_zoom.w<=0.)return vec3(0.);', 'if(u_zoom.w<=0.)return vec3(0.);')


def _program(gpu, host=True):
    """Compile the production galaxy() with the slab interval instrumented.

    galDisk() is compiled in so its footprint bound is the shader's own, and
    the uniforms that control it hold Rd = 1 (u_gal.z = 1) so the analysis
    below needs no extra scaling. u_zoom.w = 0 enters galaxy(), reads the
    instrumented interval, and returns before any texture is sampled.

    host=True instruments the BH_HOST_GALAXY galaxy() that carries the slab
    bound under test; host=False instruments the BH_SCENE==4 galaxy-zoom one.
    """
    text = _blackhole_text()
    galaxy = _inject(_galaxy_fn(text, host=host))
    source = '''#version 300 es
#define BH_SCENE 0
#define BH_HOST_GALAXY HOST0
#define BH_LIGHT 1
#define BH_THERMAL 1
#define BH_INFALL_CAMERA 0
precision highp float;
float g_fw=0.;
float g_probeFirst=INVALID0;
float g_probeLast=INVALID0;
vec3 palette(float x){ return vec3(x); }
vec3 srgbLin(vec3 c){ return c; }
vec3 galTint(vec3 c){ return c; }
uniform vec3 u_o;
uniform vec3 u_d;
uniform vec3 u_gal;
uniform vec4 u_gal2;
uniform vec4 u_zoom;
uniform float u_galaxy_kind;
uniform sampler2D u_galaxy_tex;
uniform sampler2D u_galaxy_near_tex;
uniform sampler2D u_galaxy_stars_tex;
uniform float u_galaxy_nucleus;
uniform float u_time;
out vec4 color;
'''.replace('INVALID0', repr(INVALID)).replace('HOST0', '1' if host else '0') + _galdisk_fn(text) + galaxy + '''
void main(){
 vec3 o=u_o,d=normalize(u_d);
 galaxy(o,d);   // run the shipped slab bound; it sets the readout
 color=vec4(g_probeFirst,g_probeLast,0.,1.);
}
'''
    program = gpu.program(source)
    gpu.g.glUseProgram(program)
    gpu.g.glUniform3f(gpu.g.glGetUniformLocation(program, b'u_gal'), 1., 1., 1.)
    gpu.g.glUniform4f(gpu.g.glGetUniformLocation(program, b'u_gal2'), 1., 0., 1., 1.)
    gpu.g.glUniform4f(gpu.g.glGetUniformLocation(program, b'u_zoom'), 1., 0., 0., 0.)
    gpu.g.glUniform1f(gpu.g.glGetUniformLocation(program, b'u_galaxy_kind'), 0.)
    gpu.g.glUniform1f(gpu.g.glGetUniformLocation(program, b'u_galaxy_nucleus'), 0.)
    gpu.g.glUniform1f(gpu.g.glGetUniformLocation(program, b'u_time'), 0.)
    return program


def _shader_first(gpu, program, o, d):
    """Run the shipped slab bound for one ray; None when it yields no interval.

    u_zoom.w = 1 is the production "galaxy visible" value: galaxy() only
    evaluates the slab below its u_zoom.w <= 0 early-out, so the probe must set
    that uniform before the draw, not after it.
    """
    gpu.g.glUseProgram(program)
    gpu.g.glUniform3f(gpu.g.glGetUniformLocation(program, b'u_o'), *o)
    gpu.g.glUniform3f(gpu.g.glGetUniformLocation(program, b'u_d'), *d)
    gpu.g.glUniform4f(gpu.g.glGetUniformLocation(program, b'u_zoom'),
                      1., 0., 0., 1.)
    pixel = gpu.draw()[0, 0]
    first, last = float(pixel[0]), float(pixel[1])
    return first if last > first else None


def interval(o, d, radius=1.0, height=0.11):
    """Readable replay of the production formula, used as a cross-check.

    Mirrors the shipped ray-cylinder clip: the chord through |xy| < 6*radius
    is centred at -od/d_xy_sq with half-chord sqrt(disc)/d_xy_sq. A vertical
    ray never moves in xy, so it keeps the slab interval inside the footprint
    and yields nothing outside it. A ray that misses the cylinder (disc <= 0)
    yields an empty interval, exactly as the shader's negative bound does.
    """
    mu = abs(d[2])
    if mu < 1e-5 and abs(o[2]) >= height:
        return None
    dz = (-1 if d[2] < 0 else 1) * max(mu, 1e-5)
    slab = ((-height - o[2]) / dz, (height - o[2]) / dz)
    bound = 6 * radius
    od = o[0] * d[0] + o[1] * d[1]
    d_xy_sq = d[0] ** 2 + d[1] ** 2
    o_xy_sq = o[0] ** 2 + o[1] ** 2
    mid = -od / max(d_xy_sq, 1e-9)
    if d_xy_sq < 1e-9:
        # Vertical ray: no xy motion, so the footprint test is o alone.
        if o_xy_sq >= bound * bound:
            return 0., 0.
        bound = 1e6
    else:
        disc = od * od - d_xy_sq * (o_xy_sq - bound * bound)
        if disc <= 0.:
            return 0., 0.
        bound = min(disc ** .5 / d_xy_sq, 1e6)
    return max(min(slab), mid - bound, 0.), min(max(slab), mid + bound)


def test_slab_interval_is_bounded_to_the_disk_footprint(gpu):
    # A ray that misses the disk still has a closest approach inside the
    # 6*Rd sphere, but every sample it would take lies outside the galaxy
    # footprint; the interval must be empty, the same way galDisk() returns
    # vec3(0.) for those footprints. The old closest-approach bound gave
    # (0, 6) for this ray.
    empty = interval((0, 7, 0), (1, 0, 0))
    assert empty is not None and not empty[1] > empty[0]
    # Rays that do cross the disk keep a chord inside the footprint.
    first, last = interval((10, 0, 0), (-1, 0, 0))
    assert first < last and first >= 0
    assert abs((first + last) / 2 - 10) < 1.0
    first, last = interval((0, 0, 4), (0.6, 0, -0.8))
    assert abs(first - (4 - 0.11) / 0.8) < 1e-9
    assert abs(last - (4 + 0.11) / 0.8) < 1e-9
    # An oblique ray whose 3D closest approach is near the origin still misses
    # the disk when its xy chord never enters it: centring on the 3D closest
    # approach gave [12.3625, 12.6375] here, yet at t = 12.5 the ray is at
    # x = 7.5 > 6, outside the footprint.
    empty = interval((0, 0, 10), (0.6, 0, -0.8))
    assert empty is not None and not empty[1] > empty[0]
    # A vertical ray inside the footprint keeps the slab interval; one born
    # outside it never enters.
    first, last = interval((0, 0, 10), (0, 0, -1))
    assert first < last
    empty = interval((10, 0, 10), (0, 0, -1))
    assert empty is not None and not empty[1] > empty[0]


def test_production_shader_samples_only_inside_the_footprint(gpu):
    program = _program(gpu)
    # (0,7,0) looking along +x: p^2 = 49 >= 36 everywhere, so the shader has
    # no valid interval; the plain closest-approach sphere bound would have
    # produced a chord here.
    assert _shader_first(gpu, program, (0, 7, 0), (1, 0, 0)) is None
    # Just inside the footprint the ray does cross the disk, so the interval
    # is live and starts where it enters the radius-6 footprint. The
    # direction carries a small +z so normalize() does not collapse to
    # d.z == 0 and short-circuit galaxy() on its mu < 1e-5 branch.
    # The ray starts on the y axis at y = 3 and (0.6, 0.8) is a unit vector in
    # the plane, so it enters the radius-6 footprint at t = -3*0.8 - sqrt(27)
    # < 0. The slab entry is t = (-0.11 - 0)/d.z with d.z = 0.06/norm > 0, so
    # the slab and footprint constraints meet at first = 0: the shader's
    # max(..., 0.) clamp, and the ray is sampled from the camera outward.
    inside = _shader_first(gpu, program, (0, 3, 0), (0.6, 0.8, 0.06))
    assert inside is not None
    assert inside == 0.0
    # A ray that starts above the slab and dives through it has its first
    # sample where it enters the footprint, because t = 0 is already past the
    # footprint entry once the slab entry is positive.
    inside = _shader_first(gpu, program, (0, 3, 0), (0.6, 0.8, -0.06))
    assert inside is not None
    assert inside >= 0.0
    # Oblique ray crossing the disk well inside the footprint: the shader
    # agrees with the replay to float precision.
    expected = interval((0, 0, 4), (0.6, 0, -0.8))[0]
    assert abs(_shader_first(gpu, program, (0, 0, 4), (0.6, 0, -0.8)) - expected) < 1e-4
    # Origin outside the footprint (r=10 > 6) with plane > 0: the old formula
    # expanded the interval to [0, 2*plane] even when the ray misses the disk.
    # A ray from (10, 0, 0) in direction (-0.707, 0.707, 0.06) misses the
    # footprint, so the shader returns no interval.
    assert _shader_first(gpu, program, (10, 0, 0), (-0.707, 0.707, 0.06)) is None
    # The xy-chord midpoint, not the 3D closest approach: at t = 12.5 this
    # oblique ray is at x = 7.5 > 6, outside the footprint, so no interval.
    assert _shader_first(gpu, program, (0, 0, 10), (0.6, 0, -0.8)) is None
    # A vertical ray inside the footprint keeps the slab interval; one born
    # outside it never enters (the d_xy_sq ~ 0 branch).
    assert _shader_first(gpu, program, (0, 0, 10), (0, 0, -1)) is not None
    assert _shader_first(gpu, program, (10, 0, 10), (0, 0, -1)) is None
