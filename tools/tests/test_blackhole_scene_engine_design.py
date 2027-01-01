"""Source-structural gate for the Black Hole scene-engine design document.

Pins docs/BLACKHOLE-SCENE-ENGINE-DESIGN.md against the tree it describes:
every file:line citation the design uses must still point at a real line
(full repo-relative paths, bare basenames resolved from a known-file map,
shorthand `:LINE` continuations, and comma-separated line lists), the design
must carry the sections the task asked for, and the measurement tool
tools/bh-scene-variants.py must still agree with the design's variant counts
(scene count, warm rows, per-scene rows, BH_MULTI set, emitted define axes).
Pure source reads; no GPU, no build.

Registered as the meson test `blackhole-scene-engine-design`.
"""
import importlib.util
import io
import re
import shutil
import sys
import tempfile
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
from bh_zoom_variants import ZOOM_VARIANTS  # noqa: E402

DOC = ROOT / 'docs/BLACKHOLE-SCENE-ENGINE-DESIGN.md'
TOOL = ROOT / 'tools/bh-scene-variants.py'
_spec = importlib.util.spec_from_file_location('bh_scene_variants', TOOL)
tool = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(tool)

LINE_SPEC = r'\d+(?:-\d+)?(?:,\d+(?:-\d+)?)*'
FULL_PATH = r'(?:src|vendor|docs|tests|tools|assets)/[\w./-]+|meson\.build'
BASENAME_MAP = {
    'blackhole.frag': 'vendor/blackhole/blackhole.frag',
    'blackhole_opts.h': 'src/blackhole_opts.h',
    'blackhole_scenes.h': 'src/blackhole_scenes.h',
    'bh_warm_variants.c': 'src/bh_warm_variants.c',
    'bh_warm_variants.h': 'src/bh_warm_variants.h',
    'gles3_blackhole.c': 'src/gles3_blackhole.c',
    'bh_specialize.h': 'src/bh_specialize.h',
}
CITATION = re.compile(r'((?:' + FULL_PATH + r')|' +
                      '|'.join(re.escape(k) for k in BASENAME_MAP) + r'):(' + LINE_SPEC + r')')
CITATION_OR_SHORTHAND = re.compile(
    r'(?:(?P<full>(?:' + FULL_PATH + r'|' +
    '|'.join(re.escape(k) for k in BASENAME_MAP) + r')):(?P<lines>' + LINE_SPEC + r')' +
    r'|(?P<shorthand>(?<![\w./-]):(?P<short_lines>' + LINE_SPEC + r')))'
)


def test_design_document_exists_and_covers_the_task():
    text = DOC.read_text()
    assert len(text) > 8000, 'design document is too short to be the deliverable'
    for needle in ('Current structure', 'Target architecture', 'compatibility',
                   'Option, preset', 'Migration plan', 'Port impact',
                   'Open questions', 'NOT verified'):
        assert needle.lower() in text.lower(), f'design doc missing section content: {needle}'


def test_port_addendum_links_the_canonical_acceptance_gates():
    port = (DOC.parent / "BLACKHOLE-METAL-PORT-DESIGN.md").read_text()
    addendum = (DOC.parent / "BLACKHOLE-D3D-IOS-PORT-DESIGN.md").read_text()
    p7, p8 = port.split("- **P7.", 1)[1].split("- **P8.", 1)
    p8 = p8.split("\nPhases P0-P2", 1)[0]
    assert "At package time, SPIRV-Cross" in p7
    assert "neither tool installed" in p7
    assert "physical iOS device with an A-series" in p8
    assert "BLACKHOLE-METAL-PORT-DESIGN.md#4-phases-each-a-separate-hive-job" in addendum
    assert "fps" not in addendum and "fxc" not in addendum
    assert port.count("null depth-stencil\nview") == 1


def withheld(rel):
    """True for a path the public tree leaves out (tools/public-exclude.txt)."""
    listing = ROOT / "tools/public-exclude.txt"
    if not listing.exists():  # the published tree has no list: withheld is absent
        return not (ROOT / rel).exists()
    entries = [ln.strip() for ln in listing.read_text().splitlines()]
    return any(rel == e or (e.endswith("/") and rel.startswith(e))
               for e in entries if e and not e.startswith("#"))


def test_variant_math_sentence_states_the_count_coherently():
    """The variant-count sentence must match the 4-core-program claim."""
    text = DOC.read_text()
    assert 'Variant math: two `BH_INTEGRATOR` families (single, multi), with `BH_LIGHT`' in text
    assert 'yields 3 Schwarzschild core programs' in text
    assert 'plus the one Kerr single program = **4 core programs**' in text
    # The broken arithmetic phrasing from the review must not return.
    assert '2 families + 2 light modes under multi = 3 core programs' not in text
    assert '4 scene-independent' in text


def test_cited_lines_exist():
    """Every full citation and nearest-preceding shorthand is checked once."""
    text = DOC.read_text()
    cache = {}
    seen = set()
    checked = 0

    def verify(rel, spec):
        nonlocal checked
        for part in spec.split(','):
            first, _, last = part.partition('-')
            first = int(first)
            last = int(last) if last else first
            key = (rel, first, last)
            if key in seen:
                continue
            seen.add(key)
            if rel not in cache:
                path = ROOT / rel
                cache[rel] = (path.read_text(errors='replace').splitlines()
                              if path.is_file() else None)
            lines = cache[rel]
            if lines is None and withheld(rel):
                continue
            assert lines is not None, f'cited file does not exist: {rel}'
            assert 1 <= first <= last <= len(lines), \
                f'{rel}:{first}-{last} out of range ({len(lines)} lines)'
            checked += 1

    for rel, spec in citations(text):
        verify(rel, spec)
    assert checked >= 120, f'expected many citations in the design doc, found {checked}'


def citations(text):
    last_rel = None
    for m in CITATION_OR_SHORTHAND.finditer(text):
        if m.group('full'):
            last_rel = BASENAME_MAP.get(m.group('full'), m.group('full'))
            yield last_rel, m.group('lines')
        else:
            assert last_rel is not None, \
                f'shorthand citation with no preceding path: {m.group(0)}'
            yield last_rel, m.group('short_lines')


def test_shorthand_inherits_immediate_file_and_options_basename_resolves():
    text = ('src/blackhole_scenes.h:27 blackhole_opts.h:185-188 :200-201 '
            'src/bh_specialize.h:38-49 unknown.h:21')
    assert list(citations(text)) == [
        ('src/blackhole_scenes.h', '27'),
        ('src/blackhole_opts.h', '185-188'),
        ('src/blackhole_opts.h', '200-201'),
        ('src/bh_specialize.h', '38-49'),
    ]
    with pytest.raises(AssertionError, match='no preceding path'):
        list(citations(':12 ' + text))


def test_strip_comments_preserves_literals_division_and_final_slash():
    source = 'a/b // line comment\n"/* literal */" /* block\ncomment */ /'
    stripped = tool.strip_c_comments(source)
    assert stripped.splitlines()[0].rstrip() == 'a/b'
    assert stripped.splitlines()[1].rstrip() == '"/* literal */"'
    assert stripped.splitlines()[2].strip() == '/'
    assert len(source) == len(stripped)


def test_warm_row_parser_handles_comments_trailing_commas_and_semicolons():
    root = Path(tempfile.mkdtemp(prefix='bh-scene-variants-'))
    try:
        (root / 'src').mkdir()
        (root / 'src/bh_warm_variants.c').write_text('''
static const struct {
    int scene;
    int axes;
} bh_warm_table[] = {
    /* a row */
    { BH_SC_SINGLE, 0, },
    /* another
       multi-line comment */
    { BH_SC_QUASAR, 1, },
};
''', encoding='utf-8')
        assert tool.warm_rows(root) == [('BH_SC_SINGLE', (0,)),
                                        ('BH_SC_QUASAR', (1,))]
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_emit_axes_is_scoped_to_primary_snprintf_not_prose():
    root = Path(tempfile.mkdtemp(prefix='bh-scene-variants-'))
    try:
        (root / 'src').mkdir()
        (root / 'src/gles3_blackhole.c').write_text('''
static void elsewhere() {
    /* Prose mentioning "#define BH_WRONG 1" is not emitted. */
    fprintf(stderr, "#define BH_AFTER_CALL 1\\n");
}
static char *load(void) {
    char def[640];
    int dl = snprintf(def, sizeof def,
        "#define BH_SCENE %d;\\n"
        "#define BH_LIGHT %d\\n",
        0, 1);
    return dl > 0 ? def : NULL;
}
''', encoding='utf-8')
        assert tool.emit_axes(root) == ['BH_LIGHT', 'BH_SCENE']
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_warm_rows_rejects_malformed_tables():
    root = Path(tempfile.mkdtemp(prefix='bh-scene-variants-'))
    try:
        (root / 'src').mkdir()
        (root / 'src/bh_warm_variants.c').write_text('''
static const struct {
    int scene;
    int axes;
} bh_warm_table[] = {
    { BH_SC_SINGLE, one, },
};
''', encoding='utf-8')
        with pytest.raises(SystemExit, match='unparsed warm-variant row'):
            tool.warm_rows(root)
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_cli_reports_parser_failures_without_a_traceback(monkeypatch):
    root = Path(tempfile.mkdtemp(prefix='bh-scene-variants-'))
    err = io.StringIO()
    try:
        (root / 'src').mkdir()
        (root / 'src/blackhole_scenes.h').write_text('''
#define BH_SCENES "single,binary,merger,tidal-disruption,galaxy-zoom,three-body,quasar,pulsar,magnetar,xray-binary,precessing-jets,colliding-winds,supernova-remnant,type-ia,wormhole,birth-collapse,birth-neutron,core-collapse,grb,grb-far,random"
enum { BH_SC_SINGLE, BH_SC_BINARY, BH_SC_MERGER, BH_SC_TDE, BH_SC_GALAXY, BH_SC_THREE, BH_SC_QUASAR, BH_SC_PULSAR, BH_SC_MAGNETAR, BH_SC_XRAY, BH_SC_JETS, BH_SC_WINDS, BH_SC_REMNANT, BH_SC_TYPE_IA, BH_SC_WORMHOLE, BH_SC_BIRTH, BH_SC_BIRTH_NS, BH_SC_COLLAPSE, BH_SC_GRB, BH_SC_GRB_FAR, BH_SC_COUNT };
''', encoding='utf-8')
        (root / 'src/bh_warm_variants.c').write_text('''
static const struct {
    int scene;
    int axes;
} bh_warm_table[] = {
    { BH_SC_SINGLE, one, },
};
''', encoding='utf-8')
        monkeypatch.setattr(sys, 'argv', ['bh-scene-variants.py', '--repo', str(root)])
        with redirect_stderr(err):
            with pytest.raises(SystemExit, match='unparsed warm-variant row'):
                tool.main()
        assert 'Traceback' not in err.getvalue()
    finally:
        shutil.rmtree(root, ignore_errors=True)


def test_variant_tool_runs_and_agrees_with_the_design():
    output = io.StringIO()
    with redirect_stdout(output):
        assert tool.check_repo(ROOT) is None
    result = output.getvalue()
    text = DOC.read_text()
    assert re.search(r'21 warm rows over 9 scenes', text)
    assert re.search(r'9 distinct `BH_SCENE` values', text)
    assert '4 scene-independent' in text
    assert 'scene values (--scene, excluding random): 20' in result
    assert 'warm-variant table rows: 21' in result
    section = text.split('### 1.5 ', 1)[1].split('### 1.6 ', 1)[0]
    assert '16 primary axes' in section
    assert set(re.findall(r'`(BH_[A-Z_]+)`', section)) == tool.EXPECTED_PRIMARY_AXES
    assert "compile-time axes named in load()'s primary format: 16 ->" in result
    for name, count in (('single', 6), ('binary', 2), ('merger', 2),
                        ('tidal-disruption', 2), ('galaxy-zoom', 4),
                        ('three-body', 2), ('quasar', 1),
                        ('pulsar', 0), ('magnetar', 0), ('xray-binary', 0),
                        ('precessing-jets', 0), ('colliding-winds', 0),
                        ('supernova-remnant', 0), ('type-ia', 0), ('wormhole', 0),
                        ('core-collapse', 0), ('grb', 0)):
        line = re.search(rf'^  {re.escape(name)}\s+\(BH_SC_.*\): (\d+) warm rows',
                         result, re.M)
        assert line, f'missing tool row for {name}:\n{result}'
        assert int(line.group(1)) == count
        assert f'(design doc expects {count})' in result
    assert 'integrator families: multi-hole = [1, 2, 5]' in result
    assert re.search(r'BH_MULTI` is 1 exactly for scenes 1 \(binary\), '
                     r'2 \(merger\), 5 \(three-body\)', text)
    assert re.search(r'single 6,\s+binary 2,\s+merger 2,\s+TDE 2,\s+galaxy 4,\s+'
                     r'three-body 2,\s+quasar 1', text) is not None


def test_zoom_compile_matrices_match_the_warm_inventory():
    flags = ('BH_ZOOM_NO_JET', 'BH_ZOOM_BAKED_NOISE')
    assert set(flags) <= tool.EXPECTED_PRIMARY_AXES
    warm = [tuple(flag for flag, enabled in zip(flags, axes[-2:]) if enabled)
            for scene, axes in tool.warm_rows(ROOT) if scene == 'BH_SC_GALAXY']
    assert sorted(warm) == sorted(ZOOM_VARIANTS.values())
    metal = (DOC.parent / 'BLACKHOLE-METAL-PORT-DESIGN.md').read_text()
    assembly = metal.split('Assembly steps in `load()`', 1)[1].split('5. `bh_build_program', 1)[0]
    assert tool.EXPECTED_PRIMARY_AXES <= set(re.findall(r'`(BH_[A-Z_]+)`', assembly))


def test_p7_gates_the_shipped_shader_bytecode():
    metal = (ROOT / 'docs/BLACKHOLE-METAL-PORT-DESIGN.md').read_text()
    acceptance = metal.split('## 7. Native Direct3D backend', 1)[1].split('## Appendix', 1)[0]
    assert 'fxc -T ps_5_0' in acceptance
    assert 'packaged' in acceptance
    design = DOC.read_text()
    assert '4602' not in design and '4608' not in design


def test_sdl_collection_uses_the_shared_shader_lists_without_python():
    collection = (ROOT / 'ports/sdl/collection/meson.build').read_text()
    assert 'python3' not in collection
    native = (ROOT / 'meson.build').read_text().split("subdir('ports/sdl')", 1)[0]
    for shader_list, folder, extra in (
        ('fractasia_fragments', 'fractasia/glsl', set()),
        ('magmasimplex_fragments', 'magmasimplex', {'magmasimplex', 'sim3d_atlas'}),
    ):
        declaration = re.search(rf'{shader_list} = \[(.*?)\]', native, re.S)
        assert declaration and shader_list in collection
        assert all(f"'{name}'" in collection for name in extra)
        shipped = set(re.findall(r"'([a-z0-9_]+)'", declaration[1])) | extra
        assert shipped == {path.stem for path in (ROOT / 'vendor' / folder).glob('*.frag')}
