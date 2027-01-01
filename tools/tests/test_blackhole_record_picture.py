# SPDX-License-Identifier: Apache-2.0
"""What a record says is what both engines draw.

Run: NCZ_BH_TEST_BINARY=/path/to/blackhole_gles3 python3 -m pytest \
        tools/tests/test_blackhole_record_picture.py -q
"""

import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).parent))
from test_blackhole_zoom_nucleus import draw  # noqa: E402, F401  (fixture)

AT = "--capture-at=6"


def _changed(a, b):
    """Pixels of the upper middle, where a jet leaves the disk, that differ."""
    h, w = len(a), len(a[0])
    return sum(
        sum(abs(p - q) for p, q in zip(a[y][x][:3], b[y][x][:3])) > 0.1
        for y in range(h // 2)
        for x in range(w // 3, 2 * w // 3)
    )


@pytest.mark.parametrize("engine", ["voxel", "raymarch"])
@pytest.mark.parametrize("preset", ["m87-star", "centaurus-a", "a0620-00"])
def test_jet_of_the_record_is_drawn(draw, preset, engine):  # noqa: F811
    args = (f"--preset={preset}", f"--render={engine}", "--seed=7", AT)
    _, with_jet, _ = draw(*args)
    _, without, _ = draw(*args, "--jet=0")
    assert _changed(with_jet, without) > 60


def test_dormant_hole_has_nothing_falling_in(draw):  # noqa: F811
    _, _, log = draw("--preset=gaia-bh1", "--render=raymarch", AT)
    assert "infall bodies cap=0 " in log
