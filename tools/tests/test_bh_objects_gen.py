# SPDX-License-Identifier: Apache-2.0
"""tools/bh_objects_gen.py: determinism, no invented mass, clamping, ASCII."""

import csv
import pathlib
import re
import subprocess
import sys

import pytest

TOOLS = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
import bh_objects_gen as gen

ROOT = gen.ROOT


def row(**over):
    base = {
        c: ""
        for c in [
            "id",
            "name",
            "group",
            "class",
            "host",
            "constellation",
            "distance_pc",
            "distance_method",
            "redshift",
            "mass_best_msun",
            "mass_lo_msun",
            "mass_hi_msun",
            "mass_method",
            "confidence",
            "spin_best",
            "spin_basis",
            "inclination_lo_deg",
            "inclination_hi_deg",
            "environment",
            "scene",
            "caption",
            "caveats",
            "sources",
        ]
    }
    base.update(
        id="test-obj",
        name="Test Object, alias",
        group="supermassive",
        scene="single",
        caption="A caption.",
        **{"class": "galactic nucleus"},
    )
    base.update(over)
    return base


def build(**over):
    guesses = []
    return gen.build_object(row(**over), {}, guesses), guesses


def test_generation_is_deterministic():
    first, _, _ = gen.generated_files()
    second, _, _ = gen.generated_files()
    assert first == second


def test_check_passes_on_the_committed_files():
    result = subprocess.run(
        [sys.executable, str(TOOLS / "bh_objects_gen.py"), "--check"],
        capture_output=True,
        text=True,
        check=False,
    )
    assert result.returncode == 0, result.stderr


def test_generated_about_text_keeps_parentheses_balanced():
    """Every generated About line opens and closes every parenthesis.

    A method or class cell that wraps a nested note in its own parentheses
    makes the generator's `Field: value (cell)` form leave one open, which
    reads as a truncated sentence in the marquee."""
    srcs = {
        s["key"]: s
        for s in csv.DictReader(
            (ROOT / "data/blackhole-sources.tsv").open(newline="", encoding="utf-8"),
            delimiter="\t",
        )
    }
    with open(gen.OBJECTS_TSV, newline="", encoding="utf-8") as f:
        rows = list(csv.DictReader(f, delimiter="\t"))
    unbalanced = [
        (row["id"], seg)
        for row in rows
        for seg in gen.about_text(row, srcs).split("   *   ")
        if seg.count("(") != seg.count(")")
    ]
    assert not unbalanced, unbalanced


def test_every_catalog_row_is_covered():
    with open(gen.OBJECTS_TSV, newline="") as f:
        rows = list(csv.DictReader(f, delimiter="\t"))
    files, objs, _ = gen.generated_files()
    assert len(rows) == 224
    assert len(objs) == 218
    assert len([p for p in files if p.suffix == ".conf"]) == 218


def missing_confidence(**over):
    """A fixture row with the required confidence column removed entirely."""
    r = row(**over)
    del r["confidence"]
    return r


def test_missing_confidence_is_an_error():
    r = missing_confidence()
    with pytest.raises(KeyError, match="required column 'confidence' is missing"):
        gen.about_text(r, {})


def test_missing_confidence_is_an_error_in_build():
    r = missing_confidence()
    with pytest.raises(KeyError, match="required column 'confidence' is missing"):
        gen.build_object(r, {}, [])


def test_massless_row_gets_no_mass():
    obj, _ = build(mass_best_msun="")
    assert obj["mass"] == 0
    text = gen.conf_text(obj)
    assert "mass=off" in text.splitlines()
    assert ".mass_msun = 0," in gen.header_text([obj], [])


def test_catalog_mass_below_manual_minimum_uses_auto():
    obj = build(mass_best_msun="2.5")[0]
    assert obj["mass"] == 2.5
    assert "mass=auto" in gen.conf_text(obj).splitlines()
    assert ".mass_msun = 2.5," in gen.header_text([obj], [])

    assert build(mass_best_msun="1e12")[0]["mass"] == 1e11
    assert build(mass_best_msun="21.2")[0]["mass"] == 21.2


def test_spin_is_capped():
    assert build(spin_best="1.0")[0]["spin"] == 0.998
    assert build(spin_best="")[0]["spin"] is None
    assert "spin=" not in gen.conf_text(build(spin_best="")[0])


def test_inclination_midpoint():
    obj, _ = build(
        inclination_lo_deg="20",
        inclination_hi_deg="40",
        inclination_axis="orbital axis",
    )
    assert obj["inclination"] == (30.0, 20.0, 40.0)
    assert "inclination=60" in gen.conf_text(obj).splitlines()  # elevation = |90 - 30|
    with pytest.raises(SystemExit):
        build(inclination_lo_deg="20")


def test_name_is_first_name_before_a_comma():
    assert build()[0]["name"] == "Test Object"
    assert build(name='"Ansky", nucleus of x')[0]["name"] == "Ansky"
    assert build(name="Poniuaena (Pōniuāʻena), J1007")[0]["name"] == "Poniuaena"


def test_ascii_fold_maps_and_fails_loudly():
    assert gen.ascii_fold("it’s a – b — c") == "it's a - b - c"
    assert gen.ascii_fold("Pōniuāʻena") == "Poniua'ena"
    with pytest.raises(SystemExit):
        gen.ascii_fold("snow☃")


def test_generated_text_is_printable_ascii():
    files, objs, _ = gen.generated_files()
    for path, text in files.items():
        if path == gen.PRESETS_DOC:
            continue  # hand-written prose around the generated table
        assert all(c == "\n" or 0x20 <= ord(c) <= 0x7E for c in text), path
    assert all(len(o["caption"]) <= gen.caption_max() for o in objs)


def test_caption_too_long_is_an_error():
    with pytest.raises(SystemExit):
        build(caption="x" * (gen.caption_max() + 1))


def test_scene_mapping():
    assert build(**{"class": "blazar (BL Lac)"})[0]["scene"] == "quasar"
    assert (
        build(group="stellar", scene="binary", **{"class": "low-mass X-ray binary"})[0][
            "scene"
        ]
        == "single"
    )
    assert (
        build(scene="binary", **{"class": "binary SMBH candidate"})[0]["scene"]
        == "binary"
    )
    assert (
        build(group="exotic", scene="tidal-disruption")[0]["scene"]
        == "tidal-disruption"
    )
    assert build(group="stellar", scene="supernova")[0]["scene"] == "single"
    with pytest.raises(SystemExit):
        build(scene="bogus")


def test_merger_ratio_from_caption_else_fallback():
    obj, _ = build(
        group="gw",
        scene="merger",
        mass_best_msun="63",
        caption="black holes of about 36 and 31 suns merged.",
    )
    assert obj["progenitors"] == (36.0, 31.0)
    assert abs(obj["mass_ratio"] - 31 / 36) < 1e-12
    obj, guesses = build(group="gw", scene="merger", caption="two holes merged.")
    assert obj["mass_ratio"] == gen.MERGER_FALLBACK_RATIO and obj["progenitors"] is None
    assert guesses


def test_scenes_and_environments_are_in_the_schema():
    _, objs, _ = gen.generated_files()
    scenes = {
        "single",
        "binary",
        "merger",
        "tidal-disruption",
        "galaxy-zoom",
        "three-body",
        "quasar",
        "pulsar",
        "magnetar",
    }
    environments = {"stellar", "intermediate", "supermassive"}
    for o in objs:
        assert o["scene"] in scenes
        assert o["environment"] in environments


# ---- review 2026-12-03: collisions, orphans, locale, finite numbers, inclination ----

import os

COLUMNS = list(row().keys())
CATALOG_COLUMNS = [
    "id",
    "name",
    "group",
    "class",
    "host",
    "constellation",
    "redshift",
    "distance_pc",
    "distance_method",
    "mass_best_msun",
    "mass_lo_msun",
    "mass_hi_msun",
    "mass_method",
    "confidence",
    "spin_best",
    "spin_lo",
    "spin_hi",
    "spin_basis",
    "inclination_lo_deg",
    "inclination_hi_deg",
    "inclination_axis",
    "environment",
    "scene",
    "featured",
    "caption",
    "sources",
    "caveats",
]


@pytest.fixture
def sandbox(tmp_path, monkeypatch):
    """A tiny repo: catalog, sources, header sources, doc markers, hand confs."""
    for d in ("data", "src", "docs", "presets"):
        (tmp_path / d).mkdir()
    (tmp_path / "src" / "blackhole_objects.h").write_text(
        "#define BH_CAPTION_MAX 400\n"
    )
    (tmp_path / "data" / "blackhole-sources.tsv").write_text(
        "key\tcitation\tdoi\tarxiv\n"
    )
    (tmp_path / "docs" / "P.md").write_text(f"x\n{gen.DOC_BEGIN}\n{gen.DOC_END}\ny\n")
    for hand in ("quasar", "sagittarius-a-star"):
        (tmp_path / "presets" / f"{hand}.conf").write_text("[preset]\nname=Hand\n")
    for name, value in {
        "ROOT": tmp_path,
        "OBJECTS_TSV": tmp_path / "data" / "blackhole-objects.tsv",
        "SOURCES_TSV": tmp_path / "data" / "blackhole-sources.tsv",
        "PRESET_DIR": tmp_path / "presets",
        "HEADER_OUT": tmp_path / "src" / "blackhole_objects_gen.h",
        "OBJECTS_H": tmp_path / "src" / "blackhole_objects.h",
        "PRESETS_DOC": tmp_path / "docs" / "P.md",
        "MANIFEST": tmp_path / "data" / "objects-generated.txt",
    }.items():
        monkeypatch.setattr(gen, name, value)
    return tmp_path


def write_catalog(root, *rows, encoding="utf-8"):
    lines = ["\t".join(CATALOG_COLUMNS)]
    for r in rows:
        full = {c: "" for c in CATALOG_COLUMNS}
        full.update(
            group="supermassive",
            scene="single",
            caption="A caption.",
            name=r["id"],
            **{"class": "galactic nucleus"},
        )
        full.update(r)
        lines.append("\t".join(full[c] for c in CATALOG_COLUMNS))
    (root / "data" / "blackhole-objects.tsv").write_text(
        "\n".join(lines) + "\n", encoding=encoding
    )


def run_main(*args):
    old = sys.argv
    sys.argv = ["bh_objects_gen.py", *args]
    try:
        gen.main()
    except SystemExit as exc:
        return exc.code
    finally:
        sys.argv = old
    return 0


def test_renamed_id_colliding_with_a_hand_preset_is_rejected(sandbox):
    # sgr-a-star maps to sagittarius-a-star; a second row using that id collides.
    write_catalog(sandbox, {"id": "sgr-a-star"}, {"id": "sagittarius-a-star"})
    with pytest.raises(SystemExit, match="map to one preset id"):
        gen.generated_files()


def test_catalog_id_equal_to_an_existing_hand_conf_is_rejected(sandbox):
    write_catalog(sandbox, {"id": "quasar"})
    with pytest.raises(SystemExit, match="collides with a hand-authored"):
        gen.generated_files()
    assert (sandbox / "presets" / "quasar.conf").read_text() == "[preset]\nname=Hand\n"
    assert run_main() != 0
    assert (sandbox / "presets" / "quasar.conf").read_text() == "[preset]\nname=Hand\n"


def test_generated_conf_is_not_a_collision_on_regeneration(sandbox):
    write_catalog(sandbox, {"id": "obj-a"})
    assert run_main() == 0
    assert run_main("--check") == 0
    assert "obj-a.conf" in (sandbox / "data" / "objects-generated.txt").read_text()


def test_orphan_conf_is_reported_and_removed(sandbox, capsys):
    write_catalog(sandbox, {"id": "obj-a"}, {"id": "obj-b"})
    assert run_main() == 0
    assert (sandbox / "presets" / "obj-b.conf").exists()
    write_catalog(sandbox, {"id": "obj-a"})  # obj-b removed from the catalog
    assert run_main("--check") == 1
    assert "orphan" in capsys.readouterr().err
    assert run_main() == 0
    assert not (sandbox / "presets" / "obj-b.conf").exists()
    assert (sandbox / "presets" / "quasar.conf").exists()  # hand conf untouched
    assert run_main("--check") == 0


@pytest.mark.parametrize(
    "column", ["mass_best_msun", "spin_best", "distance_pc", "redshift"]
)
@pytest.mark.parametrize("value", ["nan", "inf", "-inf", "1e999"])
def test_non_finite_numbers_are_rejected_with_row_and_column(column, value):
    with pytest.raises(SystemExit, match=f"test-obj: {column} is not finite"):
        build(**{column: value})


@pytest.mark.parametrize("column", ["inclination_lo_deg", "inclination_hi_deg"])
def test_non_finite_inclination_is_rejected(column):
    other = (
        "inclination_hi_deg" if column == "inclination_lo_deg" else "inclination_lo_deg"
    )
    with pytest.raises(SystemExit, match=f"test-obj: {column} is not finite"):
        build(**{column: "nan", other: "40", "inclination_axis": "orbital axis"})


def test_inclination_is_converted_to_the_renderer_elevation():
    for lo, hi, axis, expected in [
        (130, 150, "orbital axis", 50.0),
        (110, 150, "jet axis", 40.0),
        (20, 40, "approaching jet", 60.0),
        (90, 90, "spin axis", 0.0),
        (0, 0, "spin axis", 90.0),
        (180, 180, "spin axis", 90.0),
    ]:
        obj, _ = build(
            inclination_lo_deg=str(lo),
            inclination_hi_deg=str(hi),
            inclination_axis=axis,
        )
        text = gen.conf_text(obj)
        assert f"inclination={gen.fmt_number(expected)}" in text.splitlines(), (
            lo,
            hi,
            text,
        )
        value = float(
            next(x for x in text.splitlines() if x.startswith("inclination=")).split(
                "="
            )[1]
        )
        assert 0 <= value <= 90
        # the C table keeps the catalog angle itself
        assert f".inclination_max_deg = {gen.c_short(hi)}" in gen.header_text([obj], [])


def test_inclination_without_a_usable_axis_is_rejected():
    for axis in ("", "line of sight"):
        with pytest.raises(SystemExit, match="inclination_axis"):
            build(
                inclination_lo_deg="130",
                inclination_hi_deg="150",
                inclination_axis=axis,
            )
    with pytest.raises(SystemExit):
        build(
            inclination_lo_deg="130",
            inclination_hi_deg="190",
            inclination_axis="spin axis",
        )


def test_non_ascii_catalog_reads_under_the_c_locale(sandbox):
    write_catalog(sandbox, {"id": "obj-a", "caption": "Pōniuāʻena shines – brightly."})
    code = (
        f"import sys; sys.path.insert(0, {str(TOOLS)!r}); import bh_objects_gen as g; "
        "rows = g.read_catalog(); print(len(rows), g.caption_max())"
    )
    env = dict(
        os.environ, LC_ALL="C", LANG="C", PYTHONUTF8="0", PYTHONCOERCECLOCALE="0"
    )
    done = subprocess.run(
        [sys.executable, "-c", code],
        env=env,
        capture_output=True,
        text=True,
        check=False,
    )
    assert done.returncode == 0, done.stderr
    assert (
        done.stdout.split()[0] == "224"
    )  # the shipped catalog, read with no locale help


# ---- review round 2: manifest trust, adoption, axis table, id length ----


def seed_manifest(sandbox, *lines):
    (sandbox / "data" / "objects-generated.txt").write_text(
        gen.MANIFEST_HEAD + "".join(f"{x}\n" for x in lines)
    )


@pytest.mark.parametrize(
    "entry",
    [
        "sagittarius-a-star.conf",
        "../escape.conf",
        "sub/obj.conf",
        "/abs/obj.conf",
        "Obj-A.conf",
        "obj-a.txt",
        "obj-a",
        ".conf",
        "obj..a.conf",
        "a" * 64 + ".conf",
    ],
)
def test_invalid_manifest_entry_aborts_before_any_removal(sandbox, entry):
    write_catalog(sandbox, {"id": "obj-a"})
    victim = sandbox / "presets" / "sagittarius-a-star.conf"
    outside = sandbox / "escape.conf"
    outside.write_text("keep\n")
    (sandbox / "presets" / "obj-gone.conf").write_text("x\n")
    seed_manifest(sandbox, "obj-gone.conf", entry)
    before = victim.read_text()
    assert run_main() != 0
    assert victim.read_text() == before
    assert outside.read_text() == "keep\n"
    assert (sandbox / "presets" / "obj-gone.conf").exists()  # nothing was removed
    assert run_main("--check") != 0


def test_symlink_manifest_entry_is_rejected(sandbox):
    write_catalog(sandbox, {"id": "obj-a"})
    target = sandbox / "outside.conf"
    target.write_text("keep\n")
    (sandbox / "presets" / "obj-link.conf").symlink_to(target)
    seed_manifest(sandbox, "obj-link.conf")
    assert run_main() != 0
    assert target.read_text() == "keep\n"
    assert (sandbox / "presets" / "obj-link.conf").is_symlink()


def test_identical_unlisted_conf_is_not_silently_adopted(sandbox, capsys):
    write_catalog(sandbox, {"id": "obj-a"})
    assert run_main() == 0
    text = (sandbox / "presets" / "obj-a.conf").read_text()
    (sandbox / "data" / "objects-generated.txt").unlink()  # file is now hand-owned
    assert run_main() != 0
    assert run_main("--check") != 0
    assert not (sandbox / "data" / "objects-generated.txt").exists()
    assert (sandbox / "presets" / "obj-a.conf").read_text() == text
    assert run_main("--adopt") == 0
    assert "obj-a.conf" in (sandbox / "data" / "objects-generated.txt").read_text()
    assert run_main("--check") == 0


def test_adopt_never_takes_a_differing_conf(sandbox):
    write_catalog(sandbox, {"id": "quasar"})
    assert run_main("--adopt") != 0  # differs from the generated text
    assert (sandbox / "presets" / "quasar.conf").read_text() == "[preset]\nname=Hand\n"


@pytest.mark.parametrize(
    "axis",
    [
        "disk plane",
        "plane of the disk",
        "line of sight",
        "binary plane",
        "",
        "spin axis in the disk plane",
        "orbital plane",
    ],
)
def test_plane_relative_axis_labels_are_rejected(axis):
    with pytest.raises(SystemExit, match="inclination_axis"):
        build(
            inclination_lo_deg="110",
            inclination_hi_deg="150",
            inclination_axis=axis,
        )


@pytest.mark.parametrize("axis", sorted(gen.AXIS_NORMAL_TO_DISK))
def test_supported_axis_labels_are_accepted(axis):
    obj, _ = build(
        inclination_lo_deg="110", inclination_hi_deg="150", inclination_axis=axis
    )
    assert obj["elevation"] == 40.0


def test_axis_label_matching_is_case_and_space_insensitive():
    obj, _ = build(
        inclination_lo_deg="110",
        inclination_hi_deg="150",
        inclination_axis="  Spin   AXIS ",
    )
    assert obj["elevation"] == 40.0


def test_preset_id_length_contract_matches_the_c_header():
    header = (ROOT / "src" / "ncz_preset_id.h").read_text()
    match = re.search(r"#define\s+NCZ_PRESET_ID_MAX\s+(\d+)", header)
    assert match and int(match.group(1)) == gen.PRESET_ID_MAX == 63


def test_preset_id_of_63_characters_is_accepted_and_64_rejected():
    assert gen.preset_id("a" * 63) == "a" * 63
    with pytest.raises(SystemExit, match="preset id"):
        gen.preset_id("a" * 64)
    with pytest.raises(SystemExit):
        gen.preset_id("")
    # the longest id the C readers accept is exactly one the generator writes
    assert len("a" * 63 + ".conf") - len(".conf") == gen.PRESET_ID_MAX


# --- round-3 ownership hardening -------------------------------------------


def test_every_shipped_conf_without_the_marker_is_never_an_orphan(monkeypatch):
    """A manifest naming a shipped hand-authored preset must not get it deleted."""
    files, _, _ = gen.generated_files()
    unmarked = [
        p
        for p in sorted(gen.PRESET_DIR.glob("*.conf"))
        if not p.read_bytes().startswith(gen.CONF_MARKER.encode())
    ]
    assert any(p.name == "quasar.conf" for p in unmarked)
    assert len(unmarked) >= 45
    for conf in unmarked:
        monkeypatch.setattr(gen, "read_manifest", lambda n=conf.name: {n})
        with pytest.raises(SystemExit, match="generator-marked|marker"):
            gen.orphans({p: t for p, t in files.items() if p != conf})
        assert conf.exists()


def test_manifest_naming_quasar_does_not_delete_it(sandbox):
    write_catalog(sandbox, {"id": "obj-a"})
    seed_manifest(sandbox, "quasar.conf")
    assert run_main() != 0
    assert (sandbox / "presets" / "quasar.conf").read_text() == "[preset]\nname=Hand\n"
    assert run_main("--check") != 0


def test_marked_conf_is_deleted_and_marker_is_first_line(sandbox):
    write_catalog(sandbox, {"id": "obj-a"}, {"id": "obj-b"})
    assert run_main() == 0
    conf = sandbox / "presets" / "obj-b.conf"
    assert conf.read_bytes().startswith(gen.CONF_MARKER.encode())
    write_catalog(sandbox, {"id": "obj-a"})
    assert run_main() == 0 and not conf.exists()


def test_manifest_listed_directory_aborts_before_any_deletion(sandbox):
    write_catalog(sandbox, {"id": "obj-a"}, {"id": "obj-b"})
    assert run_main() == 0
    (sandbox / "presets" / "z-directory.conf").mkdir()
    seed_manifest(sandbox, "obj-a.conf", "obj-b.conf", "z-directory.conf")
    write_catalog(sandbox, {"id": "obj-a"})  # obj-b is an orphan, listed before z-
    assert run_main() != 0
    assert (sandbox / "presets" / "obj-b.conf").exists()  # nothing was deleted
    assert run_main("--check") != 0


def test_unlisted_symlink_is_not_adopted_or_written_through(sandbox):
    write_catalog(sandbox, {"id": "obj-a"})
    assert run_main() == 0
    text = (sandbox / "presets" / "obj-a.conf").read_bytes()
    (sandbox / "presets" / "obj-a.conf").unlink()
    target = sandbox / "outside.conf"
    target.write_bytes(text)
    (sandbox / "presets" / "obj-a.conf").symlink_to(target)
    (sandbox / "data" / "objects-generated.txt").unlink()
    assert run_main("--adopt") != 0
    assert (sandbox / "presets" / "obj-a.conf").is_symlink()
    assert target.read_bytes() == text


def test_adopt_rejects_crlf_copy(sandbox):
    write_catalog(sandbox, {"id": "obj-a"})
    assert run_main() == 0
    conf = sandbox / "presets" / "obj-a.conf"
    crlf = conf.read_bytes().replace(b"\n", b"\r\n")
    conf.write_bytes(crlf)
    (sandbox / "data" / "objects-generated.txt").unlink()
    assert run_main("--adopt") != 0
    assert conf.read_bytes() == crlf


def test_check_reports_crlf_generated_file_as_stale(sandbox, capsys):
    write_catalog(sandbox, {"id": "obj-a"})
    assert run_main() == 0
    conf = sandbox / "presets" / "obj-a.conf"
    conf.write_bytes(conf.read_bytes().replace(b"\n", b"\r\n"))
    assert run_main("--check") == 1
    assert "stale" in capsys.readouterr().err


def test_case_alias_of_a_hand_conf_is_refused(sandbox):
    # Quasar.conf and quasar.conf are one file on a case-insensitive filesystem;
    # the check holds on both kinds because the names fold equal.
    (sandbox / "presets" / "quasar.conf").unlink()
    (sandbox / "presets" / "Quasar.conf").write_text("[preset]\nname=Hand\n")
    write_catalog(sandbox, {"id": "quasar"})
    assert run_main() != 0
    assert (sandbox / "presets" / "Quasar.conf").read_text() == "[preset]\nname=Hand\n"


# ---- review round 4 ----


def test_orphan_with_case_only_renamed_entry_is_not_deleted(sandbox, monkeypatch):
    # No case-insensitive filesystem needed: the directory listing reports the
    # entry as NGC-4889.conf while the manifest (and lexists) say ngc-4889.conf,
    # which is what a case-insensitive volume shows after a case-only rename.
    write_catalog(sandbox, {"id": "obj-a"}, {"id": "ngc-4889"})
    assert run_main() == 0
    victim = sandbox / "presets" / "ngc-4889.conf"
    assert victim.exists()
    write_catalog(sandbox, {"id": "obj-a"})
    real = os.listdir
    monkeypatch.setattr(
        gen.os,
        "listdir",
        lambda p: ["NGC-4889.conf" if n == "ngc-4889.conf" else n for n in real(p)],
    )
    with pytest.raises(SystemExit, match="spelled differently or aliased"):
        gen.orphans(gen.generated_files()[0])
    assert run_main() != 0
    assert run_main("--check") != 0
    assert victim.exists()


def test_orphan_with_samefile_alias_is_not_deleted(sandbox):
    write_catalog(sandbox, {"id": "obj-a"}, {"id": "obj-b"})
    assert run_main() == 0
    write_catalog(sandbox, {"id": "obj-a"})
    alias = sandbox / "presets" / "alias.conf"
    os.link(sandbox / "presets" / "obj-b.conf", alias)  # same inode, other name
    # a hard link is hand-owned by name, but the orphan must still be refused
    assert run_main() != 0
    assert (sandbox / "presets" / "obj-b.conf").exists() and alias.exists()


@pytest.mark.parametrize("which", ["manifest", "doc", "header"])
def test_fifo_input_is_refused_before_it_is_read(sandbox, which):
    import subprocess

    write_catalog(sandbox, {"id": "obj-a"})
    assert run_main() == 0
    target = {
        "manifest": gen.MANIFEST,
        "doc": gen.PRESETS_DOC,
        "header": gen.HEADER_OUT,
    }[which]
    target.unlink()
    os.mkfifo(target)
    code = f"""
import sys, pathlib
sys.path.insert(0, {str(pathlib.Path(gen.__file__).parent)!r})
import bh_objects_gen as g
r = pathlib.Path({str(sandbox)!r})
g.ROOT = r
g.OBJECTS_TSV = r / "data/blackhole-objects.tsv"
g.SOURCES_TSV = r / "data/blackhole-sources.tsv"
g.PRESET_DIR = r / "presets"
g.HEADER_OUT = r / "src/blackhole_objects_gen.h"
g.OBJECTS_H = r / "src/blackhole_objects.h"
g.PRESETS_DOC = r / "docs/P.md"
g.MANIFEST = r / "data/objects-generated.txt"
sys.argv = ["x", *sys.argv[1:]]
g.main()
"""
    for args in ([], ["--check"]):
        proc = subprocess.run(
            [sys.executable, "-c", code, *args],
            capture_output=True,
            text=True,
            timeout=20,
            check=False,
        )
        assert proc.returncode != 0
        assert "not a regular file" in str(proc.stderr)


# ---- rebase onto f18aea68: pin the about-table properties the review questioned ----


def test_about_table_covers_every_catalog_row():
    """Every catalog row keeps its about entry in the committed header. A
    regeneration must never drop a candidate (e.g. the Gaia DR4 dormant
    holes gaia-bh22..gaia-bh26); a contiguous replace hunk is not a deletion."""
    header = gen.HEADER_OUT.read_text(encoding="utf-8")
    for row in gen.read_catalog():
        assert '{"%s",' % row["id"] in header, row["id"]


def test_about_orbital_period():
    row = next(r for r in gen.read_catalog() if r["id"] == "gaia-bh3")
    about = gen.about_text(row, gen.read_sources())
    assert "12-year orbit" in about and "Orbital period: 12 years" in about
    assert gen.orbital_period(48) == "2 days"
    assert gen.orbital_period(24) == "24 hours"


def test_about_strings_have_balanced_parentheses():
    """No about line may leave a parenthesis unclosed: the distance-method
    wrapper and every nested citation must balance."""
    sources = gen.read_sources()
    for row in gen.read_catalog():
        about = gen.about_text(row, sources)
        assert about.count("(") == about.count(")"), row["id"]


def test_distance_method_with_nested_citation_is_not_double_wrapped():
    """A distance method that already closes its own parenthesis (a nested
    arXiv citation) is rendered without a redundant outer wrapper, exactly
    as the catalog generator intends; a plain method is still wrapped."""
    rows = {r["id"]: r for r in gen.read_catalog()}
    sources = gen.read_sources()
    for rid in ("gaia-bh4", "gaia-bh5"):
        row = rows[rid]
        method = row["distance_method"]
        assert method.endswith(")")
        about = gen.about_text(row, sources)
        dist = next(p for p in about.split(gen.ABOUT_SEP) if p.startswith("Distance:"))
        assert method in dist
        assert "(" + method not in dist  # no redundant outer wrapper
        assert dist.count("(") == dist.count(")")
    # A method that does not close its own parenthesis keeps the wrapper.
    plain = next(
        r for r in rows.values()
        if r["distance_pc"].strip() and r["distance_method"].strip()
        and not r["distance_method"].endswith(")")
        and "verif" not in r["distance_method"].lower()
    )
    about = gen.about_text(plain, sources)
    dist = next(p for p in about.split(gen.ABOUT_SEP) if p.startswith("Distance:"))
    assert "(" + plain["distance_method"] + ")" in dist


def test_strip_verify_notes_preserves_science_status_case_insensitively():
    """A science-status caveat ("UNVERIFIED: ...") is a fact about the object
    and survives in any case; a curator note about what was re-checked does
    not. The status exception must be case-insensitive like the rest of the
    verification handling."""
    for token in ("UNVERIFIED", "unverified", "Unverified"):
        text = "Mass: 1e9. %s: pending review." % token
        assert gen.strip_verify_notes(text) == text
    # A curator note with no science-status token is still dropped.
    assert gen.strip_verify_notes("Mass: 1e9. Not re-verified by us.") == "Mass: 1e9."
    # A parenthesised verification note is stripped.
    assert gen.strip_verify_notes("Mass: 1e9 (not re-verified).") == "Mass: 1e9."


def test_about_text_keeps_lowercase_unverified_science_status():
    """apm-08279 carries a lowercase science-status caveat ('... value:
    unverified here.'); it must survive into the about line, not be dropped
    as a curator note."""
    rows = {r["id"]: r for r in gen.read_catalog()}
    about = gen.about_text(rows["apm-08279"], gen.read_sources())
    assert "unverified here" in about


def test_gaia_distance_field_exact_rendering():
    """Lock the exact approved Distance rendering for the Gaia DR4 holes: a
    method that already closes its own parenthesis is appended after a single
    space with no outer wrapper, leaving exactly one balanced paren pair."""
    rows = {r["id"]: r for r in gen.read_catalog()}
    sources = gen.read_sources()
    for rid in ("gaia-bh4", "gaia-bh5"):
        row = rows[rid]
        method = row["distance_method"]
        expected = "Distance: %s light years %s" % (
            gen.compact(gen.parse_float(row["distance_pc"], rid, "distance_pc") * 3.26156),
            method,
        )
        about = gen.about_text(row, sources)
        dist = next(p for p in about.split(gen.ABOUT_SEP) if p.startswith("Distance:"))
        assert dist == expected
        assert dist.count("(") == dist.count(")") == 1


def test_all_gaia_dr4_candidates_present_in_header():
    """The full Gaia DR4 candidate set gaia-bh1..gaia-bh27 stays in the
    generated about table; a contiguous replace hunk is not a deletion."""
    header = gen.HEADER_OUT.read_text(encoding="utf-8")
    for i in range(1, 28):
        assert '{"gaia-bh%d",' % i in header, i
def test_gro_j1719_uses_the_inferred_mass_and_orbit():
    obj = next(o for o in gen.generated_files()[1] if o["id"] == "gro-j1719")
    assert (obj["mass_lo"], obj["mass"], obj["mass_hi"]) == (4.4, 6.4, 9.6)
    assert obj["elevation"] == 29
    assert obj["companion"] == "orange dwarf"


def test_every_generated_merger_uses_a_catalog_pair():
    mergers = {o["id"]: o for o in gen.generated_files()[1] if o["scene"] == "merger"}
    assert mergers["gw190814"]["mass_ratio"] == pytest.approx(2.59 / 23.2)
    assert mergers["gw230529"]["mass_ratio"] == pytest.approx(1.4 / 3.6)
    for o in mergers.values():
        assert o["progenitors"]
        m1, m2 = o["progenitors"]
        assert o["mass_ratio"] == pytest.approx(m2 / m1)


def test_s5_0014_uses_the_revised_disk_fit():
    obj = next(o for o in gen.generated_files()[1] if o["id"] == "s5-0014-81")
    assert (obj["mass_lo"], obj["mass"], obj["mass_hi"]) == (7e9, 7.5e9, 1e10)
    assert obj["confidence"] == "model-dependent"


def test_grs_1915_uses_the_parallax_revision():
    obj = next(o for o in gen.generated_files()[1] if o["id"] == "grs-1915")
    assert (obj["mass_lo"], obj["mass"], obj["mass_hi"]) == (10.6, 12.4, 14.4)
    assert obj["elevation"] == 30


def test_transient_radio_jets_and_orbital_angles():
    objs = {o["id"]: o for o in gen.generated_files()[1]}
    assert all(objs[i]["jet"] for i in ("maxi-j1820", "a0620-00", "hlx-1"))
    assert objs["a0620-00"]["elevation"] == 39
    assert objs["maxi-j1820"]["elevation"] == 16.5


def test_ogle_uses_updated_hst_solution():
    obj = next(o for o in gen.generated_files()[1] if o["id"] == "ogle-2011-blg-0462")
    assert (obj["mass"], obj["distance"]) == (7.15, 1520)
    assert "adbe6e" in obj["sources"]


def test_isolated_microlenses_have_no_luminous_disk_or_donor():
    objs = {o["id"]: o for o in gen.generated_files()[1]}
    for name in ("ogle-2011-blg-0462", "gaia18ajz"):
        assert objs[name]["accretion"] == "none"
        assert objs[name]["companion"] == "none"
        assert not objs[name]["jet"]


def test_low_luminosity_radio_nuclei_keep_jets_without_a_bright_sheet():
    objs = {o["id"]: o for o in gen.generated_files()[1]}
    for name in ("ngc-4258", "ngc-4261"):
        assert objs[name]["accretion"] == "riaf"
        assert objs[name]["jet"]


def test_cluster_candidates_have_no_bright_disk_but_xray_sources_do():
    objs = {o["id"]: o for o in gen.generated_files()[1]}
    for name in ("omega-cen-imbh", "g1-imbh"):
        assert objs[name]["accretion"] == "none"
    for name in ("hlx-1", "m82-x1"):
        assert objs[name]["accretion"] == "disk"


def test_cited_jet_evidence_takes_precedence_over_class_words():
    obj, _ = build(**{"class": "radio galaxy"})
    assert obj["jet"] == 0
    obj, _ = build(jet_evidence="observed")
    assert obj["jet"] == 1
    obj, _ = build(jet_evidence="none", caption="Past discussion of a jet.")
    assert obj["jet"] == 0
    obj, _ = build(jet_evidence="unknown", caption="A radio galaxy with a jet.")
    assert obj["jet"] == 0
    obj, _ = build(caption="Observed a jet.")
    assert obj["jet"] == 1
    obj, _ = build(jet_evidence="unknown")
    assert obj["jet"] == 0


def test_jetted_source_classes_supply_fallback_when_evidence_is_missing():
    for source_class in ("blazar", "transient microquasar"):
        obj, _ = build(**{"class": source_class})
        assert obj["jet"] == 1
        obj, _ = build(**{"class": source_class}, jet_evidence="none")
        assert obj["jet"] == 0
    _, objects, _ = gen.generated_files()
    by_id = {obj["id"]: obj for obj in objects}
    assert all(by_id[oid]["jet"] for oid in ("s5-0014-81", "oj-287", "cyg-x3"))
