#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check disk structure in the production shader."""

import ctypes
from pathlib import Path
import re
import struct

import pytest
from .test_blackhole_shader_egl import context, egl  # noqa: F401

ROOT = Path(__file__).resolve().parents[2]
FRAG = (ROOT / 'vendor/blackhole/blackhole.frag').read_text()


def body(source, name):
    code = re.sub(r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"',
                  lambda match: re.sub(r'[^\n]', ' ', match[0]), source)
    opening = re.search(rf'(?m)^[ \t]*\w+\s+{re.escape(name)}\s*\([^();{{}}]*\)\s*\{{', code)
    assert opening, f'GLSL function definition missing: {name}'
    depth = 1
    for brace in re.finditer(r'[{}]', code[opening.end():]):
        depth += 1 if brace[0] == '{' else -1
        if not depth:
            return code[opening.end():opening.end() + brace.start()]
    pytest.fail(f'Unclosed GLSL function body: {name}')


def test_body_reads_definition_and_ignores_comments_and_strings():
    source = '// foo() {\nfloat foo();\nfloat foo() { /* } */ "{"; return 1.; }'
    assert 'return 1.' in body(source, 'foo')
    with pytest.raises(AssertionError, match='definition missing: foo'):
        body('float foo();\nfloat bar() { if (foo()) { return 1.; } }', 'foo')
    with pytest.raises(pytest.fail.Exception, match='Unclosed GLSL function body: foo'):
        body('float foo() { /* } */', 'foo')


def probe(context, egl, main, uniforms=None, width=1, defines=''):
    version, shader = FRAG.split('\n', 1)
    frag = context.compile(
        f'{version}\n{defines}#define main production_main\n{shader}\n#undef main\n'
        f'void main() {{ {main} }}\n', egl.GL_FRAGMENT_SHADER, 'disk diagnostic')
    vert = context.compile(
        '#version 300 es\nvoid main(){\n'
        '  vec2 p = vec2(gl_VertexID == 1 ? 3. : -1., gl_VertexID == 2 ? 3. : -1.);\n'
        '  gl_Position = vec4(p, 0., 1.);\n}\n',
        egl.GL_VERTEX_SHADER, 'fullscreen triangle')
    program = context.link(vert, frag)
    gl = context.gl
    for name, value in (uniforms or {}).items():
        location = gl.glGetUniformLocation(program, name.encode())
        gl.glUniform1f(location, value)
    gl.glViewport(0, 0, width, 1)
    gl.glDrawArrays(egl.GL_TRIANGLES, 0, 3)
    pixels = (ctypes.c_ubyte * (4 * width))()
    gl.glReadPixels(0, 0, width, 1, egl.GL_RGBA, egl.GL_UNSIGNED_BYTE, pixels)
    context.check('disk diagnostic')
    return bytes(pixels)


def test_seed_is_reduced_before_offset_is_added():
    seed_body = body(FRAG, 'diskSeed')
    assert 'noiseSeed()' in seed_body
    assert 'u_seed+g_foldSeed' not in seed_body

    # Adding the fold offset before reduction loses it at large seed values.
    def fp32(value):
        return struct.unpack("f", struct.pack("f", value))[0]

    seed = fp32(4294967295.)
    fold = 7.
    old = fp32(seed + fold) % 8191.
    new = (seed % 8191. + fold) % 8191.
    assert new != seed % 8191.
    assert old == seed % 8191.


@pytest.mark.parametrize('swirl', [0., 1.])
def test_disk_material_has_a_bounded_debris_fringe(context, egl, swirl):
    pixels = probe(context, egl, """
        // Probe the material before the single-scene coverage wrapper.
        #undef disk_color
        g_dout = 10.;
        g_photon = vec3(0., 0., 1.);
        g_foldSeed = 7. * floor(gl_FragCoord.x);
        float theta = gl_FragCoord.x * 2. * PI / 128.;
        vec2 dir = vec2(cos(theta), sin(theta));
        // Sample past the sheet cutoff at 10.5, and past the debris cutoff at 11.
        bool outside = gl_FragCoord.x > 128.;
        float radius = outside ? 11.1 : 10.65 + .2 * fract(gl_FragCoord.x * .13);
        vec3 color = disk_color(vec3(radius * dir, 0.), vec3(0., 0., 1.), 1.);
        fragColor = vec4(float(length(color) > 1e-6), 0., 0., 1.);
    """, {'u_disk_swirl': swirl, 'u_isco': 3., 'u_density': 1.,
          'u_disk_emission': 1., 'u_temperature': 1., 'u_pal_a': 1.}, width=256)
    assert max(pixels[:512:4]) == 255
    assert max(pixels[512::4]) == 0


def test_debris_hash_closes_across_the_branch_cut(context, egl):
    pixels = probe(context, egl, """
        float seed = gl_FragCoord.x * 7.;
        float drift = (mod(floor(gl_FragCoord.x), 3.) - 1.) * .07;
        float left = diskStructDebris(10.4, PI - .001, 10., seed, drift);
        float right = diskStructDebris(10.4, -PI + .001, 10., seed, drift);
        float away = diskStructDebris(10.4, PI - .8, 10., seed, drift);
        fragColor = vec4(float(abs(left - right) > 1e-6), float(left > 1e-6),
                         float(abs(away - left) > 1e-6), 1.);
    """, width=128)
    assert max(pixels[1::4]) == 255, 'samples must include visible debris'
    assert max(pixels[0::4]) == 0, 'the angle wrap splits a debris cell'
    assert max(pixels[2::4]) == 255, 'debris must vary with azimuth'


def test_clumps_are_zero_centered_and_orbiting(context, egl):
    pixels = probe(context, egl, """
        float seed = 11. * gl_FragCoord.x;
        float mean = 0.;
        float moving = 0.;
        float static_change = 0.;
        for (int i = 0; i < 64; ++i) {
            float theta = float(i) * 2. * PI / 64.;
            float initial = diskStructClumps(8., theta, seed, .7, 0.);
            float later = diskStructClumps(8., theta, seed, .7, 1.);
            mean += later / 64.;
            moving += abs(later - initial) / 64.;
            float static_initial = diskStructClumps(8., theta, seed, 0., 0.);
            float static_later = diskStructClumps(8., theta, seed, 0., 1.);
            static_change += abs(static_later - static_initial) / 64.;
        }
        fragColor = vec4(float(abs(mean) > 1e-5), float(moving > .01),
                         float(static_change > 1e-5), 1.);
    """, width=8)
    assert max(pixels[0::4]) == 0, 'clumps add a DC bias'
    assert min(pixels[1::4]) == 255, 'clumps must move with the orbit'
    assert max(pixels[2::4]) == 0, 'static disks must have static clumps'


def test_streaks_use_theta_and_radius_not_pure_radius():
    streaks = body(FRAG, 'diskStructStreaks')
    assert 'theta' in streaks
    assert re.search(r'sin\(11\.\*theta\+6\.\*r', streaks)


def test_turbulence_falls_off_radially_and_uses_orbit_rate():
    turb = body(FRAG, 'diskStructTurbulence')
    assert 'orbit_rate' in turb
    assert 'exp(' in turb
    assert 'theta' in turb


def test_full_disk_uses_its_seed_for_phase_and_radius_for_turbulence_envelope(context, egl):
    pixels = probe(context, egl, """
        float r = 9., theta = .4, outer = 12., seed = 6923. + gl_FragCoord.x * 13.;
        float spin = .3, t = 1.2;
        float baseline = 1.+diskStructClumps(r,theta,seed,spin,t)
                           +diskStructStreams(r,theta,seed,spin,t)
                           +diskStructStreaks(r,theta,seed,spin,t);
        float expected = clamp(baseline+diskStructTurbulence(r,theta,seed,outer,spin,t),.35,1.9);
        float actual = diskStructureFull(r,theta,seed,outer,spin,t).x;
        fragColor = vec4(float(abs(actual-expected) < 1e-5),0.,0.,1.);
    """, width=8)
    assert pixels[::4] == bytes([255] * 8)


def test_merger_sky_fades_when_only_one_ray_escapes(context, egl):
    pixels = probe(context, egl, """
        float settled = .25;
        bool oldCaptured = gl_FragCoord.x < 1.;
        vec3 sky = vec3(1,0,0);
        float transmission = .8;
        float shadow = blendMergerSky(settled, oldCaptured, !oldCaptured,
                                      vec3(0,1,0), .4, sky, transmission);
        vec3 expected = oldCaptured ? vec3(.1,.75,1.) : vec3(.6,.25,0.);
        vec3 actual = vec3(transmission,shadow,sky.y);
        fragColor = vec4(float(length(actual-expected) < 1e-5),0.,0.,1.);
    """, width=2, defines='#define BH_SCENE 2\n')
    assert pixels[::4] == bytes([255, 255])
