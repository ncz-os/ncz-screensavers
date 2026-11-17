"""Production GLSL temporal rejection and Page-Thorne quadrature checks."""
import importlib.util
from pathlib import Path
import pytest
ROOT=Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('gpu_eval',ROOT/'tools/bh-parity/gpu_eval.py')
eval=importlib.util.module_from_spec(spec);spec.loader.exec_module(eval)
@pytest.fixture(scope='module')
def gpu():
    try: g=eval.GPU()
    except eval.egl.GlError as e: pytest.skip(str(e))
    yield g
    g.ctx.close()
def test_taa_rejects_stale_history(gpu): eval.taa_test(gpu)
def test_page_thorne_matches_conservation_integral(gpu): eval.profile_test(gpu)
