"""The swirl metric must tell combed streaks from spiral filaments, and must keep failing a no-change pair."""

import importlib.util
import os
import sys
from pathlib import Path

import numpy as np
import pytest
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location('bh_swirl_metric', ROOT / 'tools/bh-swirl-metric.py')
metric = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(metric)
GOLDEN = ROOT / 'tests/golden'


def _disk(path, pattern):
    """A 160x90 frame that is all 'disk' (bright blue) with the given luminance texture."""
    yy, xx = np.mgrid[0:90, 0:160]
    luma = pattern(xx, yy)
    rgb = np.zeros((90, 160, 3))
    rgb[..., 0] = 0.15 + 0.35 * luma
    rgb[..., 1] = 0.40 + 0.40 * luma
    rgb[..., 2] = 0.70 + 0.25 * luma
    Image.fromarray((np.clip(rgb, 0, 1) * 255).astype('uint8')).save(path)
    return path


def combed(xx, yy):
    return 0.5 + 0.4 * np.sin(xx * 0.9)  # vertical streaks: one direction everywhere


def spiral(xx, yy):
    rng = np.random.default_rng(7)
    angle = np.arctan2(yy - 45.0, xx - 80.0)
    radius = np.hypot(xx - 80.0, yy - 45.0)
    base = 0.5 + 0.35 * np.sin(6.0 * angle + 0.35 * radius) + 0.15 * rng.standard_normal(xx.shape)
    return np.clip(base, 0, 1)  # direction turns with the angle: low coherence


def test_combed_texture_is_more_coherent_than_a_spiral(tmp_path):
    a, _ = metric.coherence(_disk(tmp_path / 'a.png', combed))
    b, _ = metric.coherence(_disk(tmp_path / 'b.png', spiral))
    assert a > 0.9
    assert a - b >= metric.COH_DROP


def test_a_pair_without_a_change_fails_the_gate(tmp_path):
    frame = _disk(tmp_path / 'f.png', combed)
    assert metric.main.__module__  # the CLI entry exists
    sys.argv = ['bh-swirl-metric.py', '--baseline', str(frame), '--swirl', str(frame)]
    assert metric.main() == 1


def test_a_real_drop_passes_the_gate(tmp_path):
    base = _disk(tmp_path / 'base.png', combed)
    swirl = _disk(tmp_path / 'swirl.png', spiral)
    sys.argv = ['bh-swirl-metric.py', '--baseline', str(base), '--swirl', str(swirl)]
    assert metric.main() == 0


def _golden_module():
    spec = importlib.util.spec_from_file_location('bh_golden_for_metric', ROOT / 'tools/bh-golden.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


@pytest.mark.skipif(not os.environ.get('NCZ_BH_TEST_BINARY'), reason='needs the built binary (NCZ_BH_TEST_BINARY)')
def test_the_swirl_preset_is_less_combed_than_the_baseline_from_the_same_renderer(tmp_path):
    golden = _golden_module()
    try:
        golden.render(tmp_path, Path(os.environ['NCZ_BH_TEST_BINARY']), only=('stylized-single', 'preset-swirl'))
    except golden.RenderUnavailable as error:
        pytest.skip(str(error))
    base, nb = metric.coherence(tmp_path / 'stylized-single.png')
    swirl, ns = metric.coherence(tmp_path / 'preset-swirl.png')
    assert nb > 1000 and ns > 1000
    assert base >= metric.BASE_MIN
    assert metric.swirl_passes(base, swirl, metric.arm_contrast(tmp_path / 'stylized-single.png'),
                               metric.arm_contrast(tmp_path / 'preset-swirl.png'))
