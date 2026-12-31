# SPDX-License-Identifier: Apache-2.0
"""Both black hole jet poles must stream OUTWARD from the hole.

Regression for the bug where the knot phase in ``jet_glow`` carried a
``sign(sa)`` factor.  ``h`` is the unsigned distance along the jet axis
(``abs(sa)``), so multiplying the time term by ``sign(sa)`` inverted ``dh/dt``
on the negative pole: one jet ran inward, the other outward, and on screen both
appeared to travel the same way.

These checks drive the *actual* phase expression parsed out of the shader
source, so they fail if the sign ever comes back.  The GPU-side counterpart
(offscreen EGL/GLES3 capture of the real shader) lives in
``tools/jet-validation/``.
"""

import pathlib
import re
import math
import os
import subprocess

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
# Commit that carried the sign(sa) phase; the negative control below must fail
# against it.  Override with JET_BASE_REF when re-running on a later base.
BASE_REF = os.environ.get("JET_BASE_REF", "8f8433c4")

FRAG = ROOT / "vendor" / "blackhole" / "blackhole.frag"


def _knots_phase_expr() -> str:
    """First argument of the noise() call inside the jet knots line."""
    body = FRAG.read_text()
    body = body[body.index("vec3 jet_lobes(") :]
    line = next(l for l in body.splitlines() if l.strip().startswith("float knots="))
    return line[line.index("noise(vec2(") + len("noise(vec2(") : line.index(",atan")]


def _phase(expr: str, h: float, t: float, sa: float) -> float:
    """Evaluate the shader phase expression with h, u_time and sa substituted."""
    py = expr.replace("u_time", repr(float(t))).replace("h", repr(float(h)))
    py = py.replace("sa", repr(float(sa)))
    # GLSL abs/absf map onto Python; nothing else in the expression may be free.
    py = py.replace("absf(", "abs(")
    if re.search(r"[A-Za-z_]", re.sub(r"\b(abs|sign)\b", "", py)):
        raise AssertionError("unhandled identifier in phase expression: %r" % expr)
    return eval(  # noqa: S307 - fixed input, no free identifiers
        py,
        {"__builtins__": {}},
        {"abs": abs, "sign": lambda x: math.copysign(1.0, x)},
    )


def _dh_dt(expr: str, sa: float, t: float) -> float:
    """Outward drift speed of a knot, in height units per second.

    A knot sits where the phase is stationary, i.e. where dphase/dh = 0.  With
    phase = h*k - t*v the stationary point is h = t*v/k, so the knot's outward
    speed is v = -dphase/dt.  Positive means "moving away from the hole".
    """
    h = abs(sa)
    dt = 1e-3
    return -(_phase(expr, h, t + dt, sa) - _phase(expr, h, t, sa)) / dt


def test_knot_phase_has_no_pole_sign():
    expr = _knots_phase_expr()
    assert "sign(" not in expr, expr
    # time must still advance the phase: knots must actually animate.
    assert "u_time" in expr, expr


def test_both_poles_phase_outward():
    expr = _knots_phase_expr()
    # Positive knot drift speed toward increasing h, on both poles.
    for t in (0.0, 3.7, 41.25):
        assert _dh_dt(expr, +20.0, t) > 0.0, (expr, "positive pole", t)
        assert _dh_dt(expr, -20.0, t) > 0.0, (expr, "negative pole", t)
    # ...and the two poles are in phase with each other (same world direction).
    assert abs(_dh_dt(expr, +20.0, 5.0) - _dh_dt(expr, -20.0, 5.0)) < 1e-9


def test_pre_fix_shader_source_fails_the_same_check():
    """Negative control: the exact base-commit source must trip this check."""
    shown = subprocess.run(
        ["git", "-C", str(ROOT), "show",
        "%s:vendor/blackhole/blackhole.frag" % BASE_REF,],
        capture_output=True,
        text=True,
    )
    if shown.returncode != 0:
        pytest.skip("base commit %s is not in this checkout" % BASE_REF)
    base = shown.stdout
    body = base[base.index("vec3 jet_glow(") :]
    line = next(l for l in body.splitlines() if l.strip().startswith("float knots="))
    old = line[line.index("noise(vec2(") + len("noise(vec2(") : line.index(",atan")]
    assert "sign(sa)" in old, old
    assert _dh_dt(old, -20.0, 5.0) < 0.0 < _dh_dt(old, +20.0, 5.0), old


def test_jet_axis_is_free_to_rotate():
    """A non-world-up axis must not reintroduce a fixed world direction.

    The phase depends only on the axial coordinate h, never on ray.x/ray.y/ray.z,
    so a tilted axis (e.g. normalize(vec3(.6,.8,0))) keeps both poles outward.
    """
    expr = _knots_phase_expr()
    assert not re.search(r"\b(ray|cam|axis|gl_FragCoord|q)\b", expr), expr
    body = FRAG.read_text()
    body = body[body.index("vec3 jet_lobes(") :]
    body = body[:body.index("float knots=")]
    assert "axis0" in body  # axis comes from the caller, per frame