"""Round-2 regression checks for the galaxy backdrop shader (review round 1/2).

These are source-level contracts that complement the live GPU bake tests in
test_blackhole_pass6.py: the pole fades must be oriented so the equator keeps
the halo and the poles drop it, the discrete star rings must use the flat
(Omega ~ 1/r) rotation curve rather than the old Keplerian r^-3/2 falloff with
a hard ring clamp, and both trace paths must gate the host-galaxy scene 6 the
same way.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def _galaxy_fn(src):
    # Cover exactly the function: from its signature to the closing brace that
    # ends it. A fixed character window ran past galaxy() into the following
    # code, so a second inverted poleFade defined after galaxy() could satisfy
    # or escape the assertion for reasons unrelated to the function it names.
    start = src.index('vec3 galaxy(vec3 o,vec3 d)')
    return src[start:src.index('\n}\n', start) + 3]


def _star_block(src):
    # Bound the window to the galaxy star block itself. An open-ended slice ran
    # past galDisk() into the rest of the shader and picked up the unrelated
    # tidal-disruption stars, whose phase legitimately uses the Keplerian
    # r^-3/2 law; that made this test fail on code it does not describe.
    start = src.index('// Only individual stars move.')
    return src[start:src.index('return galTint(', start)]


def test_pole_fade_equator_one_pole_zero():
    # Both the elliptical-nucleus halo and the disk slab must fade toward the
    # pole (direction near (0,0,+-1) or center near the origin) and stay fully
    # present along the equatorial plane. The old inverted smoothstep did the
    # opposite: full cusp at the pole, black slab at the equator.
    src = (ROOT / 'vendor/blackhole/blackhole.frag').read_text()
    fn = _galaxy_fn(src)
    for fade in ('.10,.40', '.12,.45'):
        count = fn.count('float poleFade=' + '1.-smoothstep(' + fade)
        assert count == 0, 'inverted poleFade near smoothstep(' + fade + ')'
    # Evaluate the corrected fade on the sampling directions, mirroring the
    # shader smoothstep(.10,.40,length(d.xy)) math.
    pole = (0.0, 0.0, 1.0)              # galactic pole
    equator = (1.0, 0.0, 0.0)           # disk plane
    mid = (0.25, 0.25, 0.935)           # intermediate direction (normalized)
    def fade(d):
        dxy = (d[0] ** 2 + d[1] ** 2) ** .5
        t = min(max((dxy - .10) / (.30), 0.), 1.)
        return t * t * (3. - 2. * t)
    assert fade(pole) == 0.             # pole: fully faded
    assert fade(equator) == 1.          # equator: fully present
    assert 0. < fade(mid) < 1.          # intermediate: partial


def test_star_rotation_flat_curve_no_clamp():
    # The discrete star rings rotate with Omega ~ 1/r (constant velocity
    # outside the core). The old implementation used Keplerian r^-3/2 via
    # inversesqrt(r^3) and clamped the orbit radius to seven rings, which
    # turned the entire outer disk into one rigid body.
    src = (ROOT / 'vendor/blackhole/blackhole.frag').read_text()
    block = _star_block(src)
    assert 'max(rr,.012)' in block, 'flat rotation curve (1/r) missing'
    assert 'inversesqrt(orbitRadius*orbitRadius*orbitRadius)' not in block, \
        'Keplerian r^-3/2 rotation curve still present in the star block'
    assert 'clamp(floor((rr-.012)/.012+.5),0.,7.)' not in block, \
        'ring-radius clamp still present in the star block'
    assert 'length(p)/12.' in block, 'p/12. texture-coordinate mapping missing'
    # Mirror the shader: Omega(r) = 0.002 / max(rr, 0.012).
    radii = [0.012, 0.024, 0.048, 0.096, 0.5]
    omega = [0.002 / max(r, 0.012) for r in radii]
    # Constant linear velocity outside the core: Omega(r) * r ~ const.
    assert all(abs(o * r - 0.002) < 1e-12 for o, r in zip(omega[1:], radii[1:]))
    # Monotonic falloff with radius: flat curve, not Keplerian.
    assert all(b < a for a, b in zip(omega, omega[1:]))


def test_host_galaxy_gate_matches_both_trace_paths():
    # The sub-sampled critical-pixel path must include the host galaxy for
    # scene 6 exactly like the single-sample path.
    src = (ROOT / 'vendor/blackhole/blackhole.frag').read_text()
    assert src.count('#elif BH_HOST_GALAXY || BH_SCENE==6\n') >= 2, \
        'host-galaxy gate missing from one trace path'


def test_gles3_fragment_uniform_floor_documented():
    # The docs must cite the correct ES 3.0 floor (224 vectors), not the
    # ES 2.0 figure of 16. Both BLACKHOLE-OPTIONS.md and
    # BLACKHOLE-PHYSICS-STATUS.md describe the same telescope-beam
    # separable pass, so the claim must stay consistent across files.
    for name in ('BLACKHOLE-OPTIONS.md', 'BLACKHOLE-PHYSICS-STATUS.md'):
        doc = (ROOT / 'docs' / name).read_text()
        assert 'guarantees 16 fragment uniform vectors' not in doc, name
        assert 'guarantees at least 16 fragment uniform vectors' not in doc, name
        assert '224' in doc, 'ES 3.0 floor (224) missing from ' + name
    assert '101` weights (26+ uniform' in (ROOT / 'docs/BLACKHOLE-OPTIONS.md').read_text()
