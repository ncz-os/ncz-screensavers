"""Per-type galaxy colour indices and nucleus structure, measured from the
production bake shader (src/blackhole_galaxy.h) on local EGL.

The bake is rendered at its native 2048x2048 for every galaxy type at a fixed
seed and measured in disk scale lengths. Documented targets (the population
model intent), with tolerance for llvmpipe codegen drift:

  * old bulge is redder than the star-forming arms: B/R(bulge) < B/R(arm)-.04
  * dust lanes darken the arm annulus: mean alpha < .92, std > .015
  * pink HII knots resolve in the arms: >= 10 px with R-B>.02, R-G>.02, B>G
  * the barred bulge is more elongated than the plain spiral (axis ratio)
  * smooth types keep a red centre: B/R(bulge) < .85
  * every pair of types bakes a visibly different galaxy (mean |dRGB| > .002
    over the disk); spiral/edge-on are exempt because edge-on bakes the same
    face-on population and is set apart by a camera pinned near the disk plane
  * the Sgr A* nucleus is nested, not a flat grey centre: the CMZ ring, CND
    torus and minispiral each rise above their neighbouring background
  * the M87 nucleus keeps a bright compact core and cold dust to the centre

The dark shadow and the one-sided / south-bright ring asymmetry are rendered
by the radiatively inefficient flow at runtime (the 3D disk/flow pass), not by
this flat bake; they are verified in the zoom contact sheet, not here.
"""
import ctypes
import importlib.util
import math
import re
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('gpu_eval', ROOT / 'tools/bh-parity/gpu_eval.py')
ev = importlib.util.module_from_spec(spec); spec.loader.exec_module(ev)
egl = ev.egl  # EGL/GL bindings module (constants + Gl context) used below
SEED = 12345
N = 2048
CEN = N / 2.0


@pytest.fixture(scope='module')
def gpu():
    try:
        g = ev.GPU()
    except egl.GlError as error:
        pytest.skip(str(error))
    yield g
    g.ctx.close()


def _shader():
    source = ROOT / 'tools/bh-parity/galaxy_shader.py'
    spec = importlib.util.spec_from_file_location('galaxy_shader', source)
    module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
    return module.galaxy_shader(ROOT)


def _bake(gpu, prog, kind, refinement=0.0, nucleus=0.0):
    g = gpu.g
    g.glUseProgram(prog)
    g.glUniform1f(gpu.loc(prog, 'seed'), SEED)
    g.glUniform1i(gpu.loc(prog, 'kind'), kind)
    g.glUniform1f(gpu.loc(prog, 'refinement'), refinement)
    g.glUniform1f(gpu.loc(prog, 'nucleus'), nucleus)
    g.glRenderbufferStorage(egl.GL_RENDERBUFFER, 0x8058, N, N)
    g.glViewport(0, 0, N, N)
    g.glDrawArrays(4, 0, 3)
    a = np.empty((N, N, 4), np.uint8)
    g.glReadPixels(0, 0, N, N, 0x1908, 0x1401, a.ctypes.data)
    gpu.ctx.check('galaxy colour readback')
    g.glRenderbufferStorage(egl.GL_RENDERBUFFER, 0x8814, 256, 256)
    g.glViewport(0, 0, 256, 256)
    return a.astype(np.float32) / 255.0


def _radius(scale):
    # radius in disk scale lengths: wide spans 12, near spans 12*.03125=.375
    yy, xx = np.mgrid[0:N, 0:N]
    return np.hypot(xx + .5 - CEN, yy + .5 - CEN) * (12.0 * scale / N)


def _annulus(img, r, lo, hi):
    return img[(r >= lo) & (r < hi)]


def _lum(px):
    return px[..., 0] * .3 + px[..., 1] * .59 + px[..., 2] * .11


def _br(px):
    return px[:, 2].mean() / max(px[:, 0].mean(), 1e-6)


ARM_TYPES = [0, 1, 2, 6, 7, 8]  # spiral, flocculent, barred, ring, edge-on, interacting


def test_m87_dust_reduces_transmittance():
    text = (ROOT / 'src/blackhole_galaxy.h').read_text()
    match = re.search(r'"  (dust=(?:min|max)\(.*?\*lane\*\.7\);)', text, re.S)
    assert match, 'M87 dust update not found'
    expression = match.group(1)
    assert expression.startswith('dust=min(dust,1.-')
    assert expression.endswith('*lane*.7);')
    assert '.05' in expression
    assert '.16' in expression


def test_sgra_nucleus_adds_to_existing_cluster():
    text = (ROOT / 'src/blackhole_galaxy.h').read_text()
    _, _, branch = text.partition('if(nucleus>.5&&refinement>.5){')
    branch, _, _ = branch.partition('if(nucleus==-1.&&refinement>.5){')
    assert 'c+=vec3(1.,.72,.43)' in branch
    assert 'c=vec3(1.,.72,.43)' not in branch


def test_nuclear_diffuse_fade_rises_when_stretched():
    text = (ROOT / 'vendor/blackhole/blackhole.frag').read_text()
    match = re.search(r'float over=clamp\(-log2\(max\(nearTexels,([0-9.e-]+)\)\),0\.,1\.\);', text)
    assert match, 'nuclear magnification formula not found'
    assert 'detail.rgb*=1.-.26*over;' in text
    floor = float(match.group(1))
    assert floor >= 1e-4
    # Below one texel per pixel the diffuse component recedes as the
    # finer point-source layer resolves. Minification leaves it unchanged.
    assert max(0.0, min(1.0, -math.log2(max(0.1, floor)))) == pytest.approx(1.0)
    assert max(0.0, min(1.0, -math.log2(max(1.0, floor)))) == pytest.approx(0.0)
    assert max(0.0, min(1.0, -math.log2(max(2.0, floor)))) == pytest.approx(0.0)


def test_bulge_redder_than_arms_and_dust_hii(gpu):
    prog = gpu.program(_shader())
    r = _radius(1.0)
    measured = {}
    images = {}
    try:
        for kind in range(9):
            img = _bake(gpu, prog, kind)
            images[kind] = img
            bulge = _annulus(img, r, 0.05, 0.30)
            arm = _annulus(img, r, 1.0, 2.5)
            b_br, a_br = _br(bulge), _br(arm)
            alpha = arm[:, 3]
            rb = arm[:, 0] - arm[:, 2]; rg = arm[:, 0] - arm[:, 1]
            # pink HII knots: a red excess with B above G (old disk has B<G)
            hii = int(((rb > .02) & (rg > .02) & (arm[:, 2] > arm[:, 1])).sum())
            measured[kind] = (round(b_br, 3), round(a_br, 3), round(float(alpha.mean()), 3),
                              round(float(alpha.std()), 3), hii)
            if kind in ARM_TYPES:
                assert b_br < a_br - .04, (kind, b_br, a_br)
                assert alpha.mean() < .92 and alpha.std() > .015, (kind, alpha.mean(), alpha.std())
                assert hii >= 10, (kind, hii)
            elif kind in (3, 4):
                # lenticular / elliptical: smooth old red centre
                assert b_br < .85, (kind, b_br)
            else:
                # irregular: gas-rich and blue, not a red bulge
                assert b_br > .80, (kind, b_br)
        # Every pair of types must bake a visibly different galaxy. Annulus
        # colour alone cannot separate types that share a stellar population
        # but differ in structure (the interacting companion, the ring), so
        # measure the mean absolute RGB difference over the disk. The one
        # exempt pair is spiral/edge-on: edge-on bakes the same face-on
        # population and is set apart at runtime by a camera pinned near the
        # disk plane, verified numerically in test_edge_on_camera below.
        # Validate the readback layout before masking so a shape change fails
        # loudly here instead of broadcasting into a silent wrong mean.
        for kind in range(9):
            assert images[kind].shape == (N, N, 4), (kind, images[kind].shape)
        assert r.shape == (N, N)
        disk = r < 5.8
        assert disk.shape == (N, N) and disk.any()
        for i in range(9):
            for j in range(i + 1, 9):
                if (i, j) == (0, 7):
                    continue
                a = images[i][disk][:, :3]
                b = images[j][disk][:, :3]
                assert a.shape == b.shape and a.ndim == 2 and a.shape[1] == 3
                diff = float(np.abs(a - b).mean())
                assert diff > .002, (i, j, diff)
    finally:
        gpu.g.glDeleteProgram(prog)
    print('colour indices (bulge B/R, arm B/R, arm alpha mean/std, HII px):', measured)


def test_edge_on_camera(gpu):
    # Edge-on bakes the same face-on population as the spiral; what sets it
    # apart in the galaxy-zoom dive is the camera. Lift the production
    # starting-elevation expression verbatim out of the BH_SCENE==4 camera
    # block and evaluate it on the GPU: kind 7 must stay pinned near the disk
    # plane (a low, edge-on elevation) while the spiral can ride much higher.
    # A numeric geometry check, not a brittle source substring.
    text = (ROOT / 'vendor/blackhole/blackhole.frag').read_text()
    m = re.search(r'float el=mix\((.*?),closingElevation,u_zoom\.z\)', text)
    assert m, 'galaxy-zoom starting-elevation expression not found'
    expr = m.group(1)
    assert 'u_galaxy_kind==7.' in expr
    src = ('#version 300 es\nprecision highp float;out vec4 color;'
           'uniform float u_galaxy_kind;uniform vec4 u_gal2;'
           'void main(){float el=(' + expr + ');color=vec4(el,0.,0.,1.);}')
    prog = gpu.program(src)
    g = gpu.g
    # Self-contained offscreen target: bind this context's renderbuffer and
    # framebuffer explicitly (do not rely on state left by earlier tests),
    # (re)attach the color attachment and require a complete framebuffer
    # before any draw/readback.
    g.glBindRenderbuffer(egl.GL_RENDERBUFFER, gpu.ctx.rbo)
    g.glRenderbufferStorage(egl.GL_RENDERBUFFER, 0x8814, 256, 256)
    g.glBindFramebuffer(egl.GL_FRAMEBUFFER, gpu.ctx.fbo)
    g.glFramebufferRenderbuffer(egl.GL_FRAMEBUFFER, egl.GL_COLOR_ATTACHMENT0,
                                egl.GL_RENDERBUFFER, gpu.ctx.rbo)
    status = g.glCheckFramebufferStatus(egl.GL_FRAMEBUFFER)
    assert status == egl.GL_FRAMEBUFFER_COMPLETE, hex(status)
    g.glViewport(0, 0, 256, 256)

    def elevation(kind, roll):
        g.glUseProgram(prog)
        g.glUniform1f(gpu.loc(prog, 'u_galaxy_kind'), float(kind))
        g.glUniform4f(gpu.loc(prog, 'u_gal2'), roll, 0.0, 0.0, 0.0)
        g.glDrawArrays(4, 0, 3)
        a = np.empty((256, 256, 4), np.float32)
        g.glReadPixels(0, 0, 256, 256, 0x1908, 0x1406, a.ctypes.data)
        gpu.ctx.check('edge-on elevation readback')
        return float(a[..., 0].mean())

    try:
        for roll in (0.0, 0.5, 1.0):
            edge = elevation(7, roll)
            spiral = elevation(0, roll)
            # edge-on is pinned low (near the plane) for every seed roll
            assert abs(edge - .045) < 1e-3, (roll, edge)
            assert 0 < edge < math.radians(3), (roll, edge)
            # the spiral is never lower, and rides higher once the roll opens up
            assert spiral >= edge - 1e-4, (roll, spiral, edge)
            if roll > 0.0:
                assert spiral > edge + 0.05, (roll, spiral, edge)
    finally:
        g.glDeleteProgram(prog)
    print('edge-on camera pinned near the disk plane; spiral rides higher')


def test_bar_elongation(gpu):
    prog = gpu.program(_shader())
    r = _radius(1.0)
    yy, xx = np.mgrid[0:N, 0:N]
    px = (xx + .5 - CEN) / (N / 12.0); py = (yy + .5 - CEN) / (N / 12.0)

    def axis_ratio(img):
        m = (r >= 0.2) & (r < 0.9)
        w = _lum(img[m]); w = w / max(w.sum(), 1e-6)
        x = px[m]; y = py[m]
        mx = (w * x).sum(); my = (w * y).sum()
        cxx = (w * (x - mx) ** 2).sum(); cyy = (w * (y - my) ** 2).sum()
        cxy = (w * (x - mx) * (y - my)).sum()
        tr = cxx + cyy; det = cxx * cyy - cxy * cxy
        disc = max(tr * tr / 4 - det, 0) ** .5
        return ((tr / 2 + disc) / max(tr / 2 - disc, 1e-9)) ** .5

    try:
        ratios = {k: axis_ratio(_bake(gpu, prog, k)) for k in (0, 2)}
        # the barred bulge is measurably more elongated than the plain spiral
        assert ratios[2] > 1.10 and ratios[2] > ratios[0] * 1.05, ratios
    finally:
        gpu.g.glDeleteProgram(prog)
    print('bar axis ratios (spiral, barred):', ratios)


def test_sgra_nucleus_nested(gpu):
    prog = gpu.program(_shader())
    r = _radius(0.03125)
    try:
        img = _bake(gpu, prog, 2, refinement=1.0, nucleus=1.0)
        # nested structure: CMZ ring, CND torus and minispiral each rise above
        # the smooth neighbouring background (the flat-grey-centre defect)
        cmz = _lum(_annulus(img, r, 0.097, 0.153)).mean()
        cmz_bg = _lum(_annulus(img, r, 0.165, 0.183)).mean()
        cnd = _lum(_annulus(img, r, 0.036, 0.058)).mean()
        cnd_bg = _lum(_annulus(img, r, 0.060, 0.073)).mean()
        mini = _lum(_annulus(img, r, 0.007, 0.025)).mean()
        mini_bg = _lum(_annulus(img, r, 0.026, 0.033)).mean()
        assert cmz > 1.3 * cmz_bg, (cmz, cmz_bg)
        assert cnd > 1.1 * cnd_bg, (cnd, cnd_bg)
        assert mini > 1.1 * mini_bg, (mini, mini_bg)
    finally:
        gpu.g.glDeleteProgram(prog)
    print('sgra nucleus CMZ/CND/minispiral rise above background')


def test_m87_core_and_dust(gpu):
    prog = gpu.program(_shader())
    r = _radius(0.03125)
    try:
        img = _bake(gpu, prog, 4, refinement=1.0, nucleus=-1.0)
        center = _lum(_annulus(img, r, 0, 0.0018)).mean()
        assert center > .25, center  # bright compact core
        # cold dust survives right up to the nucleus (ALMA), no carved cavity
        dust = _annulus(img, r, 0.01, 0.05)[:, 3]
        assert dust.mean() < .95, dust.mean()
    finally:
        gpu.g.glDeleteProgram(prog)
    print('m87 nucleus: core %.3f dust %.3f' % (center, dust.mean()))

def test_zoom_orbits_only_the_resolved_stars():
    shader = (ROOT / 'vendor/blackhole/blackhole.frag').read_text()
    zoom = shader.split('vec3 galDisk(vec2 X){')[1].split('return galTint(light);')[0]
    assert 'vec2 starUV=.5+mat2' in zoom
    assert 'nuclearStars=texture(u_galaxy_near_tex,clamp(starUV,0.,1.)).a' in zoom
    assert 'vec4 detail=texture(u_galaxy_near_tex,clamp(nearUV,0.,1.))' in zoom
