# SPDX-License-Identifier: Apache-2.0
"""tools/bh-body-volumes.py: volume baker for the tidal-disruption solid bodies.

Fast unit tests cover the helpers (grid, noise3, smin, unit, shapes,
chamfer) and the header renderer round-trip. main() is covered with a
stubbed bake() so the write/--check/--sheet paths run hermetically in
tmp_path (no network, no GPU), including the missing-header, stale-header
and Pillow-missing error paths. One slow test runs the real bake() and
requires the committed src/bh_body_volumes.h to match byte for byte.

Run:  python3 -m pytest tools/tests/test_bh_body_volumes.py -q
"""

import base64
import importlib.util
import re
import sys
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parents[2]


def load_tool():
    spec = importlib.util.spec_from_file_location(
        "bh_body_volumes", ROOT / "tools" / "bh-body-volumes.py"
    )
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


bv = load_tool()


def fake_volumes(seed=7):
    rng = np.random.default_rng(seed)
    return [
        rng.integers(0, 256, size=(bv.N, bv.N, bv.N)).astype(np.uint8)
        for _ in range(len(bv.NAMES))
    ]


def decode_volumes(text):
    """Split a rendered header into its per-volume payload bytes."""
    volumes = []
    for chunk in text.split("\n ,"):
        b64 = "".join(re.findall(r'"([A-Za-z0-9+/=]+)"', chunk))
        if b64:
            volumes.append(base64.b64decode(b64))
    return volumes


def run_main(mod, monkeypatch, *args):
    monkeypatch.setattr(sys, "argv", ["bh-body-volumes.py", *args])
    return mod.main()


# --- grid ---


def test_grid_covers_the_cube():
    n = 8
    x, y, z = bv.grid(n)
    assert x.shape == (n, n, n) == y.shape == z.shape
    assert x.min() == pytest.approx(-1.0 + 1.0 / n)
    assert x.max() == pytest.approx(1.0 - 1.0 / n)
    # x varies along axis 0 only, y along axis 1, z along axis 2.
    assert (x[0, :, :] == x[0, 0, 0]).all()
    assert (y[:, 0, :] == y[0, 0, 0]).all()
    assert (z[:, :, 0] == z[0, 0, 0]).all()
    # ... and each coordinate actually spans the cube along its own axis.
    assert (x[:, 0, 0] != x[0, 0, 0]).any()
    assert (y[0, :, 0] != y[0, 0, 0]).any()
    assert (z[0, 0, :] != z[0, 0, 0]).any()


# --- noise3 ---


def test_noise3_is_deterministic_for_a_seed():
    a = bv.noise3(np.random.default_rng(bv.SEED), 16, 2.0, 1, 6)
    b = bv.noise3(np.random.default_rng(bv.SEED), 16, 2.0, 1, 6)
    assert np.array_equal(a, b)


def test_noise3_is_zero_mean_and_bounded():
    field = bv.noise3(np.random.default_rng(bv.SEED), 16, 2.0, 1, 6)
    assert field.shape == (16, 16, 16)
    assert np.isfinite(field).all()
    assert field.mean() == pytest.approx(0.0, abs=1e-12)
    assert np.abs(field).max() == pytest.approx(1.0)


# --- smin / unit ---


def test_smin_blends_equal_inputs_below_both():
    # h = 1/2, so smin(a, a, k) = a - k/4.
    assert bv.smin(0.0, 0.0, 0.4) == pytest.approx(-0.1)


def test_smin_returns_the_smaller_side_far_from_the_blend():
    assert bv.smin(-1.0, 1.0, 0.5) == pytest.approx(-1.0)
    assert bv.smin(1.0, -1.0, 0.5) == pytest.approx(-1.0)


def test_smin_is_smooth_at_the_joint():
    a = np.linspace(-1.0, 1.0, 101)
    out = bv.smin(a, np.zeros_like(a), 0.5)
    assert np.isfinite(out).all()
    assert np.abs(np.diff(out)).max() < 0.05


def test_unit_normalizes():
    v = bv.unit([3.0, 4.0, 0.0])
    assert v == pytest.approx([0.6, 0.8, 0.0])
    assert np.linalg.norm(bv.unit([1.0, 1.0, 1.0])) == pytest.approx(1.0)


# --- shapes ---


def test_shapes_yield_eight_finite_fields():
    rng = np.random.default_rng(bv.SEED)
    fields = bv.shapes(rng, 16)
    assert len(fields) == len(bv.NAMES) == 8
    for f in fields:
        assert f.shape == (16, 16, 16)
        assert np.isfinite(f).all()


def test_shapes_differ_from_each_other():
    rng = np.random.default_rng(bv.SEED)
    fields = bv.shapes(rng, 16)
    for i in range(len(fields)):
        for j in range(i + 1, len(fields)):
            assert not np.array_equal(fields[i], fields[j])


def test_shapes_are_deterministic():
    first = bv.shapes(np.random.default_rng(bv.SEED), 16)
    second = bv.shapes(np.random.default_rng(bv.SEED), 16)
    for a, b in zip(first, second):
        assert np.array_equal(a, b)


# --- chamfer ---


def test_chamfer_marks_a_lone_voxel_one_step_from_the_outside():
    inside = np.zeros((5, 5, 5), dtype=bool)
    inside[2, 2, 2] = True
    assert bv.chamfer(inside)[2, 2, 2] == pytest.approx(1.0)


def test_chamfer_is_zero_where_nothing_is_inside():
    assert (bv.chamfer(np.zeros((4, 4, 4), dtype=bool)) == 0.0).all()


def test_chamfer_grows_with_distance_from_the_face():
    inside = np.zeros((7, 7, 7), dtype=bool)
    inside[:3, :, :] = True  # a slab three voxels thick
    d = bv.chamfer(inside)
    # Inside cells count voxels to the open face; outside cells read zero.
    assert d[0, 3, 3] > d[1, 3, 3] > d[2, 3, 3] > d[3, 3, 3] == pytest.approx(0.0)


# --- render_header ---


def test_render_header_carries_the_bake_constants():
    text = bv.render_header(fake_volumes())
    assert text.startswith("/* Generated by tools/bh-body-volumes.py;")
    assert "#ifndef BH_BODY_VOLUMES_H" in text
    assert "#define BH_BODY_VOLUMES 8" in text
    assert f"#define BH_BODY_VOLUME_SIZE {bv.N}" in text
    assert f"#define BH_BODY_VOLUME_RANGE {bv.RANGE:.2f}f" in text
    for i, name in enumerate(bv.NAMES):
        assert f"{i} {name}" in text
    assert text.rstrip().endswith("#endif")


def test_render_header_round_trips_every_volume():
    volumes = fake_volumes()
    payloads = decode_volumes(bv.render_header(volumes))
    assert len(payloads) == len(volumes) == 8
    for raw, original in zip(payloads, volumes):
        assert len(raw) == bv.N**3
        # Stored x fastest, so undo the (2, 1, 0) transpose to compare.
        assert np.array_equal(
            np.frombuffer(raw, dtype=np.uint8)
            .reshape(bv.N, bv.N, bv.N)
            .transpose(2, 1, 0),
            original,
        )


def test_render_header_quantizes_to_single_bytes():
    volumes = fake_volumes()
    assert all(v.dtype == np.uint8 for v in volumes)
    for raw in decode_volumes(bv.render_header(volumes)):
        assert len(raw) == bv.N**3


# --- main(): write / --check / --sheet with a stubbed bake ---


def test_main_writes_the_header_and_check_passes_after(tmp_path, monkeypatch):
    header = tmp_path / "bh_body_volumes.h"
    monkeypatch.setattr(bv, "HEADER", header)
    monkeypatch.setattr(bv, "bake", lambda: fake_volumes())
    assert run_main(bv, monkeypatch) == 0
    assert header.is_file()
    assert run_main(bv, monkeypatch, "--check") == 0


def test_check_fails_when_the_header_is_missing(tmp_path, monkeypatch, capsys):
    monkeypatch.setattr(bv, "HEADER", tmp_path / "bh_body_volumes.h")
    monkeypatch.setattr(bv, "bake", lambda: fake_volumes())
    assert run_main(bv, monkeypatch, "--check") == 1
    assert "stale" in capsys.readouterr().err


def test_check_fails_when_the_header_is_stale(tmp_path, monkeypatch, capsys):
    header = tmp_path / "bh_body_volumes.h"
    header.write_text("/* out of date */\n")
    monkeypatch.setattr(bv, "HEADER", header)
    monkeypatch.setattr(bv, "bake", lambda: fake_volumes())
    assert run_main(bv, monkeypatch, "--check") == 1
    assert "stale" in capsys.readouterr().err


def test_sheet_writes_a_png_of_the_middle_slices(tmp_path, monkeypatch):
    pytest.importorskip("PIL.Image")
    header = tmp_path / "bh_body_volumes.h"
    sheet = tmp_path / "volumes.png"
    monkeypatch.setattr(bv, "HEADER", header)
    monkeypatch.setattr(bv, "bake", lambda: fake_volumes())
    assert run_main(bv, monkeypatch, "--sheet", str(sheet)) == 0
    assert header.is_file()
    assert sheet.stat().st_size > 1000


def test_sheet_without_pillow_is_an_error(tmp_path, monkeypatch):
    monkeypatch.setattr(bv, "HEADER", tmp_path / "bh_body_volumes.h")
    monkeypatch.setattr(bv, "bake", lambda: fake_volumes())
    monkeypatch.setitem(sys.modules, "PIL", None)
    with pytest.raises(ImportError):
        run_main(bv, monkeypatch, "--sheet", str(tmp_path / "volumes.png"))


# --- slow: the real bake against the committed header ---


@pytest.mark.slow
def test_shipped_header_matches_a_full_bake():
    assert bv.HEADER.is_file()
    assert bv.render_header(bv.bake()) == bv.HEADER.read_text()
