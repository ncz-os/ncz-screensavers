"""Software-rendered Black Hole image regression checks."""
import importlib.util
import os
from pathlib import Path
import re
import subprocess

from PIL import Image, ImageDraw
import pytest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('bh_golden', ROOT / 'tools/bh-golden.py')
golden = importlib.util.module_from_spec(spec)
spec.loader.exec_module(golden)


def test_palette_matrix_matches_schema():
    schema = (ROOT / 'src/blackhole_opts.h').read_text()
    match = re.search(r'^#define BH_PALETTES "([^"]+)"', schema, re.MULTILINE)
    assert match, 'palette schema definition missing'
    names = set(match.group(1).split(','))
    assert names == set(golden.PALETTES) - set(golden.PALETTE_ALIASES)
    assert set(golden.PALETTES) - names <= set(golden.PALETTE_ALIASES)
    for name in names | set(golden.PALETTE_ALIASES):
        for scene in ('single', 'binary'):
            assert f'{name}-{scene}' in golden.CASES


def test_comparison_rejects_changed_reference(tmp_path):
    reference = golden.GOLDEN / 'stylized-single.png'
    with Image.open(reference) as image:
        changed = image.convert('RGB')
    ImageDraw.Draw(changed).rectangle((0, 0, 159, 179), fill='white')
    actual = tmp_path / 'changed.png'
    changed.save(actual)
    diff = tmp_path / 'diff.png'
    passed, _, _ = golden.compare_image(actual, reference, diff, .025, .10)
    assert not passed
    assert diff.is_file()


@pytest.mark.parametrize('message', ['blackhole compile: error', 'shader compilation failed'])
def test_shader_compilation_failure_is_not_skipped(tmp_path, monkeypatch, message):
    # golden imports subprocess as a module (import subprocess), so patching
    # golden.subprocess.run replaces the attribute on the real module object.
    assert golden.subprocess is subprocess
    result = subprocess.CompletedProcess([], 1, '', message)
    monkeypatch.setattr(golden.subprocess, 'run', lambda *args, **kwargs: result)
    with pytest.raises(RuntimeError, match='(?i)shader compilation failed') as exc:
        golden.render(tmp_path, tmp_path / 'blackhole')
    assert not isinstance(exc.value, golden.RenderUnavailable)
    assert golden.CASES  # render loops over cases; the first name is bound before any raise


def test_seed_is_explicit_per_case():
    # The seed is a 4th tuple element, not hidden in the options list, so each
    # case passes exactly one --seed argument whose value is unambiguous.
    assert golden.CASES
    for case_name, (options, seeds, mae_limit, fraction_limit) in golden.CASES.items():
        assert '--seed=' not in ' '.join(options)
        assert len(seeds) == 1
        assert seeds[0] in (golden.DEFAULT_SEED, golden.EHT_SEED)
        assert (mae_limit, fraction_limit) == (0.025, 0.10)
    eht = ('preset-m87-star', 'preset-sagittarius-a-star')
    for name in eht:
        assert golden.CASES[name][1] == (golden.EHT_SEED,)
        assert '--flyby=legacy' in golden.CASES[name][0]
    for name, case in golden.CASES.items():
        if name not in eht:
            assert case[1] == (golden.DEFAULT_SEED,)
            assert '--flyby=legacy' not in case[0]


def _make_png(path):
    """Write a minimal valid 1x1 PNG so PIL can open it."""
    Image.new('RGB', (1, 1), (0, 0, 0)).save(path)


def _case_name_from_cmd(cmd):
    """Extract the case name from the --capture argument (pattern is {name}-%d.png)."""
    for arg in cmd:
        if arg.startswith('--capture='):
            pattern = arg[len('--capture='):]
            return pattern.rsplit('-%d.png', 1)[0]
    return None


def test_render_passes_single_seed_argument(tmp_path, monkeypatch):
    # The command must carry the per-case seed as the only --seed argument.
    assert golden.subprocess is subprocess
    commands = []
    first_name = next(iter(golden.CASES))
    expected_seed = golden.CASES[first_name][1][0]

    def fake_run(cmd, *args, **kwargs):
        commands.append(cmd)
        name = _case_name_from_cmd(cmd)
        _make_png(tmp_path / f'{name}-0.png')
        return subprocess.CompletedProcess(
            [], 0, '', 'loaded\nblackhole shader=vendor/blackhole/blackhole.frag')

    monkeypatch.setattr(golden.subprocess, 'run', fake_run)
    golden.render(tmp_path, tmp_path / 'blackhole')
    assert commands, 'render must invoke the binary for each case'
    for cmd in commands:
        seeds = [a for a in cmd if a.startswith('--seed=')]
        assert len(seeds) == 1, f'duplicated --seed in {cmd}'
    assert f'--seed={expected_seed}' in commands[0]
    assert '--flyby=legacy' not in commands[0]


def test_generic_markers_do_not_skip_successful_or_failing_runs(tmp_path, monkeypatch):
    # Generic substrings ('permission denied', 'no display', 'egl error',
    # 'gl error', 'libegl') are no longer classified as RenderUnavailable:
    # either they are specific initialization markers, or they are only
    # consulted when a case actually failed to produce a frame.
    for generic in ('permission denied', 'no display', 'egl error', 'gl error', 'libegl'):
        assert generic not in golden._RENDER_UNAVAILABLE_MARKERS

    # A successful run that emits a generic warning must not be skipped.
    def ok_run(cmd, *args, **kwargs):
        name = _case_name_from_cmd(cmd)
        _make_png(tmp_path / f'{name}-0.png')
        return subprocess.CompletedProcess(
            [], 0, '',
            'warning: permission denied reading asset\n'
            'blackhole shader=vendor/blackhole/blackhole.frag')
    monkeypatch.setattr(golden.subprocess, 'run', ok_run)
    golden.render(tmp_path, tmp_path / 'blackhole')

    # A failing run with only generic substrings reports capture failure, not
    # an unavailable renderer.
    result_bad = subprocess.CompletedProcess([], 1, '', 'error: permission denied reading asset')
    monkeypatch.setattr(golden.subprocess, 'run', lambda *args, **kwargs: result_bad)
    with pytest.raises(RuntimeError, match='capture failed'):
        golden.render(tmp_path, tmp_path / 'blackhole')


def test_software_golden_images(tmp_path):
    binary = Path(os.environ.get('NCZ_BH_TEST_BINARY', ROOT / 'build/blackhole_gles3'))
    if not binary.is_file():
        pytest.skip('set NCZ_BH_TEST_BINARY to the built Black Hole binary')
    try:
        golden.render(tmp_path / 'render', binary)
    except golden.RenderUnavailable as exc:
        pytest.skip(f'software GL/EGL unavailable: {exc}')
    diff_dir = tmp_path / 'diffs'
    assert golden.compare(tmp_path / 'render', golden.GOLDEN, diff_dir), f'image diffs: {diff_dir}'
