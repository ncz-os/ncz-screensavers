"""Preset drift gates for `docs/BLACKHOLE-PRESETS.md` (brief 11, FB183).

`assets/screensaver-chooser/options/presets/blackhole/*.conf` is the source of
truth for the presets; `src/blackhole_randomize.c` is what turns them into a
random pool, reading `min-gpu-class` and filtering by it, and it keeps its own
copy of the palette list and a modulus over it. The presets doc is a hand
written summary beside both, so it drifts whenever a preset lands, is renamed
or is retired.

Pins:
  - every preset in the catalogue has a row in the doc and every row names a
    preset the catalogue has (no orphans in either direction);
  - every key and value in every preset file is something `BH_OPTS` accepts -
    an unknown key or an out-of-range value is dropped or refused at run time,
    and nothing would say so;
  - `min-gpu-class` uses a class `bh_class_rank` actually ranks (anything else
    silently ranks as weak);
  - the randomizer's palette array follows the header's palette order with
    the explicit-only hybrid palettes omitted and its draw modulus unchanged.

The mutation test writes to `tmp_path` only: the committed doc is never edited
by a test.

Run: python3 -m pytest tools/tests/test_blackhole_presets_doc.py
"""

import pathlib
import re
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

from blackhole_pp_select import select_non_sdl_branches  # noqa: E402

DOC = ROOT / "docs" / "BLACKHOLE-PRESETS.md"
OPTS_H = ROOT / "src" / "blackhole_opts.h"
SCENES_H = ROOT / "src" / "blackhole_scenes.h"
RANDOMIZE = ROOT / "src" / "blackhole_randomize.c"
PRESET_DIR = (
    ROOT / "assets" / "screensaver-chooser" / "options" / "presets" / "blackhole"
)

#: The [preset] section keys a `.conf` may carry, per the doc's "Files" section
#: and `preset_min_class`/`preset_randomize_off` in `src/blackhole_randomize.c`
#: plus the `alias` marker `tools/generate-catalog.py` reads. Keys the
#: catalogue consumer ignores but the engine understands stay here too:
#: `randomize` opts a preset out of the randomize roll
#: (`preset_randomize_off`), `alias` marks a legacy id of a canonical scene
#: (`generate-catalog.py` skips alias rows).
PRESET_KEYS = {
    "name",
    "description",
    "accuracy",
    "sources",
    "min-gpu-class",
    "randomize",
    "measured",
    "randomize",
    "alias",
}
ACCURACY_LABELS = {"faithful", "artistic"}


# --------------------------------------------------------------------------
# parsing
# --------------------------------------------------------------------------


def parse_presets_doc(text):
    """Preset ids named by the tables in the doc.

    The doc documents presets in several tables with different columns
    (accuracy tables, flow tables, notes tables), so only the first cell is
    read: it is the preset id in all of them.
    """
    ids = set()
    for line in text.splitlines():
        match = re.match(r"^\|\s*`?([a-z0-9][a-z0-9-]*)`?\s*\|", line)
        if not match:
            continue
        name = match.group(1)
        if name in ("preset", "not-a-row"):
            continue
        ids.add(name)
    assert ids, "preset tables not found in docs/BLACKHOLE-PRESETS.md"
    return ids


def parse_preset_conf(text):
    """A preset `.conf` key file as {"preset": {...}, "blackhole": {...}}."""
    sections, current = {"preset": {}, "blackhole": {}}, None
    for number, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("[") and line.endswith("]"):
            current = line[1:-1].strip()
            assert current in sections, f"line {number}: unknown section [{current}]"
            continue
        assert current, f"line {number}: value outside any section"
        key, _, value = line.partition("=")
        key = key.strip()
        assert key not in sections[current], f"line {number}: duplicate key {key!r}"
        sections[current][key] = value.strip()
    return sections


def test_parse_preset_conf_rejects_duplicate_keys():
    text = "[preset]\nname=A\n[blackhole]\nspin=0.5\nspin=0.9\n"
    with pytest.raises(AssertionError, match="duplicate key"):
        parse_preset_conf(text)
    assert parse_preset_conf("[blackhole]\nspin=0.5\n")["blackhole"] == {"spin": "0.5"}


def read_catalogue(directory=PRESET_DIR):
    """Every preset file in `directory` as {id: parsed conf}."""
    return {
        path.stem: parse_preset_conf(path.read_text())
        for path in sorted(pathlib.Path(directory).glob("*.conf"))
    }


def preset_findings(documented, catalogue):
    """Every way the doc's preset list and the catalogue disagree."""
    findings = []
    for name in sorted(set(documented) - set(catalogue)):
        findings.append(f"preset documented but not in the catalogue: {name}")
    for name in sorted(set(catalogue) - set(documented)):
        findings.append(f"preset in the catalogue but not documented: {name}")
    return findings


# --------------------------------------------------------------------------
# option table and randomizer, as the presets consume them
# --------------------------------------------------------------------------


def _split_fields(body):
    """Split a C initialiser body on its top-level commas, strings respected."""
    fields, current, quoted, escaped = [], "", False, False
    for char in body:
        if quoted:
            current += char
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == '"':
                quoted = False
            continue
        if char == '"':
            quoted = True
        elif char == ",":
            fields.append(current.strip())
            current = ""
            continue
        current += char
    if current.strip():
        fields.append(current.strip())
    return fields


def _c_string(field):
    field = field.strip()
    if field == "NULL":
        return ""
    match = re.fullmatch(r'"((?:[^"\\]|\\.)*)"', field)
    assert match, f"not a string literal: {field!r}"
    return match.group(1).replace('\\"', '"')


def _defines(*texts):
    out = {}
    for text in texts:
        for match in re.finditer(r'^#define\s+(\w+)\s+"([^"]*)"', text, re.MULTILINE):
            out[match.group(1)] = match.group(2)
    return out


def opt_table():
    """`BH_OPTS` as {name: {type, min, max, choices}}."""
    header = OPTS_H.read_text()
    defines = _defines(header, SCENES_H.read_text())
    # Read the table as the non-SDL compiler sees it (keep the `#else`
    # branch of every `#ifdef NCZ_SDL` row variant); the selection lives in
    # `blackhole_pp_select`, shared with the options-doc gate.
    body = select_non_sdl_branches(
        header.split("BH_OPTS[] = {", 1)[1].rsplit("};", 1)[0]
    )
    entries, depth, current, quoted, escaped = [], 0, "", False, False
    for char in body:
        if quoted:
            current += char
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == '"':
                quoted = False
            continue
        if char == '"':
            quoted = True
            current += char
            continue
        if char == "{":
            depth += 1
            if depth == 1:
                current = ""
                continue
        if char == "}":
            depth -= 1
            if depth == 0:
                entries.append(current)
                continue
        current += char
    assert entries, "BH_OPTS table not found"

    types = {
        "NCZ_OPT_STRING": "string",
        "NCZ_OPT_ENUM": "enum",
        "NCZ_OPT_FLOAT": "float",
        "NCZ_OPT_INT": "int",
        "NCZ_OPT_BOOL": "bool",
        "NCZ_OPT_LIST": "list",
    }
    table = {}
    for entry in entries:
        fields = _split_fields(entry)
        assert len(fields) == 11, (
            f"BH_OPTS row has {len(fields)} fields: {entry[:60]!r}"
        )
        choices = fields[5].strip()
        if choices.startswith('"'):
            choices = _c_string(choices)
        else:
            choices = defines[choices]
        table[_c_string(fields[0])] = {
            "type": types[fields[1].strip()],
            "min": fields[3].strip(),
            "max": fields[4].strip(),
            "choices": choices,
        }
    return table


def conf_findings(catalogue, table):
    """Preset keys and values the option table does not accept."""
    findings = []
    for preset_id, sections in sorted(catalogue.items()):
        preset, values = sections["preset"], sections["blackhole"]
        for key in sorted(set(preset) - PRESET_KEYS):
            findings.append(f"{preset_id}: unknown [preset] key {key}")
        if preset.get("accuracy") and preset["accuracy"] not in ACCURACY_LABELS:
            findings.append(
                f"{preset_id}: accuracy {preset['accuracy']!r} is not a label"
            )
        if "randomize" in preset and preset["randomize"] != "off":
            findings.append(f"{preset_id}: randomize metadata must be off")
        for key, value in sorted(values.items()):
            opt = table.get(key)
            if opt is None:
                findings.append(f"{preset_id}: {key} is not an option")
            elif opt["choices"]:
                # A list option carries several choices per value, comma
                # separated (cycle-palettes=synthwave,psychedelic).
                items = value.split(",") if opt["type"] == "list" else [value]
                for item in items:
                    if item.strip() not in opt["choices"].split(","):
                        findings.append(
                            f"{preset_id}: {key}={item.strip()} is not one of "
                            f"{opt['choices']}"
                        )
            elif opt["type"] in ("float", "int"):
                try:
                    number = float(value)
                except ValueError:
                    findings.append(f"{preset_id}: {key}={value} is not a number")
                    continue
                if not float(opt["min"]) <= number <= float(opt["max"]):
                    findings.append(
                        f"{preset_id}: {key}={value} is outside "
                        f"{opt['min']}..{opt['max']}"
                    )
            elif opt["type"] == "bool" and value not in ("true", "false"):
                findings.append(f"{preset_id}: {key}={value} is not true or false")
    return findings


def randomizer_palettes():
    """The palette array the randomizer indexes: size, entries, draw modulus."""
    text = RANDOMIZE.read_text()
    match = re.search(
        r"static const char \*const BH_PALETTES\[(\d+)\] = \{(.*?)\};", text, re.DOTALL
    )
    assert match, "BH_PALETTES array not found in blackhole_randomize.c"
    palettes = re.findall(r'"([^"]*)"', match.group(2))
    modulus = re.search(r'bh_stream\(seed, "palette"\) % (\d+)u', text)
    assert modulus, "palette draw not found in blackhole_randomize.c"
    return int(match.group(1)), palettes, int(modulus.group(1))


def randomizer_gpu_classes():
    """The classes `bh_class_rank` recognises, plus the implicit weak default."""
    body = RANDOMIZE.read_text().split("int bh_class_rank", 1)[1].split("\n}", 1)[0]
    return {"weak"} | set(re.findall(r'strcmp\(name, "([a-z]+)"\)', body))


# --------------------------------------------------------------------------
# the committed files agree
# --------------------------------------------------------------------------


def test_presets_doc_lists_exactly_the_catalogue():
    documented = parse_presets_doc(DOC.read_text())
    assert preset_findings(documented, read_catalogue()) == []


def test_every_preset_value_is_a_valid_option():
    assert conf_findings(read_catalogue(), opt_table()) == []


def test_every_preset_min_gpu_class_is_ranked_by_the_randomizer():
    known = randomizer_gpu_classes()
    assert known == {"weak", "mid", "strong"}, known
    for preset_id, sections in sorted(read_catalogue().items()):
        value = sections["preset"].get("min-gpu-class", "weak")
        assert value in known, (
            f"{preset_id}: min-gpu-class={value} is not one of {sorted(known)}; "
            "bh_class_rank would rank it as weak"
        )


def test_randomizer_palette_list_matches_the_header():
    table = opt_table()
    size, palettes, modulus = randomizer_palettes()
    hybrid_table = (ROOT / "src" / "blackhole_palette.h").read_text()
    hybrid_palettes = re.findall(r'^    \{"([a-z]+)", \{\{', hybrid_table, re.MULTILINE)
    assert len(hybrid_palettes) == 13
    catalogue = read_catalogue()
    for name in hybrid_palettes:
        assert catalogue[name]["preset"]["randomize"] == "off"
    assert (
        table["palette"]["choices"].split(",")
        == [
            *palettes,  # every standard palette can be drawn, Lilac included
            "holidays",  # themes, not palettes
            *hybrid_palettes[1:],  # the holiday palettes are chosen, never drawn
            "random",
        ]
    )
    assert size == len(palettes)
    assert modulus == len(palettes), (
        f"the palette draw is modulo {modulus} over {len(palettes)} palettes"
    )


# --------------------------------------------------------------------------
# the gates fire: mutate copies, never the committed doc
# --------------------------------------------------------------------------


def test_mutating_a_copy_of_the_presets_doc_fires_in_both_directions(tmp_path):
    original = DOC.read_text()
    catalogue = read_catalogue()

    def mutated(old, new):
        assert original.count(old) == 1, (
            f"the mutation anchor {old!r} appears {original.count(old)} times, "
            "this test needs exactly one"
        )
        copy = tmp_path / DOC.name
        copy.write_text(original.replace(old, new))
        return copy

    # A preset the catalogue does not have.
    copy = mutated(
        "| m87-jet | unmeasured |",
        "| no-such-preset | artistic | x |\n| m87-jet | unmeasured |",
    )
    assert "preset documented but not in the catalogue: no-such-preset" in (
        preset_findings(parse_presets_doc(copy.read_text()), catalogue)
    )

    # Remove both references to the catalogue preset.
    copy = tmp_path / DOC.name
    copy.write_text(re.sub(r"(?m)^\| m87-jet \|.*\n", "", original))
    assert "m87-jet" not in parse_presets_doc(copy.read_text())
    assert "preset in the catalogue but not documented: m87-jet" in preset_findings(
        parse_presets_doc(copy.read_text()), catalogue
    )

    assert DOC.read_text() == original, "the committed doc must not be touched"


def test_a_preset_with_an_unknown_option_is_reported(tmp_path):
    directory = tmp_path / "presets"
    directory.mkdir()
    (directory / "broken.conf").write_text(
        "[preset]\nname=Broken\naccuracy=artistic\nmin-gpu-class=weak\n"
        "[blackhole]\nexposure=1\nno-such-option=3\n"
    )
    assert conf_findings(read_catalogue(directory), opt_table()) == [
        "broken: no-such-option is not an option"
    ]


def test_a_preset_with_an_unknown_preset_key_is_reported(tmp_path):
    """Widening PRESET_KEYS for `randomize`/`alias` must not open the gate.

    Both keys are read by real code (`preset_randomize_off` in
    `src/blackhole_randomize.c` and the generator's alias branch), so they belong
    on the allow list; a key nothing reads is still a typo and must fire.
    """
    directory = tmp_path / "presets"
    directory.mkdir()
    (directory / "broken.conf").write_text(
        "[preset]\nname=Broken\naccuracy=artistic\nmin-gpu-class=weak\n"
        "randomize=off\nalias=kerr\nnonsense=1\n"
        "[blackhole]\nexposure=1\n"
    )
    assert conf_findings(read_catalogue(directory), opt_table()) == [
        "broken: unknown [preset] key nonsense"
    ]


@pytest.mark.parametrize(
    ("line", "expected"),
    [
        ("exposure=9", "broken: exposure=9 is outside 0.2..4"),
        ("palette=mauve", "broken: palette=mauve is not one of"),
        ("lensing=maybe", "broken: lensing=maybe is not true or false"),
        ("cycle-palettes=mauve", "broken: cycle-palettes=mauve is not one of"),
    ],
)
def test_a_preset_value_outside_the_schema_is_reported(tmp_path, line, expected):
    directory = tmp_path / "presets"
    directory.mkdir()
    (directory / "broken.conf").write_text(
        f"[preset]\nname=Broken\naccuracy=artistic\n[blackhole]\n{line}\n"
    )
    findings = conf_findings(read_catalogue(directory), opt_table())
    assert len(findings) == 1 and findings[0].startswith(expected), findings
