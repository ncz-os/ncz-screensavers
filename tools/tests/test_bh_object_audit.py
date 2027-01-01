# SPDX-License-Identifier: Apache-2.0
"""tools/bh_object_audit.py: drift between presets, catalog and doc is caught.

Each test builds a small, internally consistent tree, proves the audit is
quiet on it, then corrupts one value and proves the audit names it. The last
test runs the audit over the real tree so the committed data stays reconciled.
"""

import csv
import pathlib
import subprocess
import sys

TOOLS = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
import bh_object_audit as audit  # noqa: E402

COLUMNS = [
    "id", "name", "class", "mass_best_msun", "mass_lo_msun", "mass_hi_msun",
    "mass_method", "confidence", "spin_best", "scene", "distance_pc", "redshift",
]

OBJECTS = {
    # id: (name, mass, spin, confidence, doc mass, doc distance)
    "sgr-a-star": ("Sagittarius A*, Sgr A*", "4297000", "", "measured", "4.297 million", "8,277 pc"),
    "m87-star": ("M87*, nucleus of Messier 87", "6500000000", "", "measured", "6.5 billion", "16.8 million pc"),
    "ton-618": ("TON 618 (B2 1225+31)", "66069344800.75964", "", "estimated", "66 billion", "2.219"),
    "phoenix-a": ("Phoenix A, central galaxy", "", "", "disputed", "—", "0.596"),
    "cyg-x1": ("Cygnus X-1, X-ray binary", "21.2", "", "measured", "21.2", "2,220 pc"),
    "gw150914": ("GW150914", "63.1", "0.69", "measured", "63.1", "440 million pc"),
}
DIRECTORY = {
    # catalog id -> hand-written preset id (two renamed rows)
    "sgr-a-star": "sagittarius-a-star",
    "cyg-x1": "cygnus-x-1",
}


DISTANCE = {
    "sgr-a-star": "8277", "m87-star": "16.8e6", "ton-618": "", "phoenix-a": "",
    "cyg-x1": "2220", "gw150914": "440e6",
}
REDSHIFT = {
    "sgr-a-star": "", "m87-star": "", "ton-618": "2.219", "phoenix-a": "0.596",
    "cyg-x1": "", "gw150914": "",
}


def name_of(cid):
    return OBJECTS[cid][0].split(",")[0]


def c_header():
    lines = ["static const bh_object bh_objects[] = {"]
    for cid, (name, mass, spin, _c, _dm, _dd) in OBJECTS.items():
        pid = DIRECTORY.get(cid, cid)
        fields = [f'.preset = "{pid}", .name = "{name}"']
        if mass:
            fields.append(f".mass_msun = {mass}")
        if DISTANCE[cid]:
            fields.append(f".distance_pc = {DISTANCE[cid]}")
        if REDSHIFT[cid]:
            fields.append(f".redshift = {REDSHIFT[cid]}")
        lines.append("    {\n        " + ", ".join(fields) + ",\n    },")
    lines.append("};")
    return "\n".join(lines) + "\n"


def make_tree(tmp_path, *, mass=None, spin=None, doc=None, header=None):
    """A consistent preset dir, catalog and doc; overrides corrupt one value."""
    mass = mass or {}
    spin = spin or {}
    objects = tmp_path / "blackhole-objects.tsv"
    with objects.open("w", encoding="utf-8", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=COLUMNS, delimiter="\t")
        writer.writeheader()
        for cid, (name, m, s, confidence, _dm, _dd) in OBJECTS.items():
            writer.writerow({
                "id": cid, "name": name, "class": "x", "mass_best_msun": m,
                "mass_lo_msun": "", "mass_hi_msun": "", "mass_method": "method",
                "confidence": confidence, "spin_best": s, "scene": "single",
                "distance_pc": DISTANCE[cid], "redshift": REDSHIFT[cid],
            })
    preset_dir = tmp_path / "presets"
    preset_dir.mkdir()
    for cid, (name, m, s, _c, _dm, _dd) in OBJECTS.items():
        pid = DIRECTORY.get(cid, cid)
        body = ["[preset]", f"name={name}", "accuracy=artistic", "sources=src"]
        body.append("[blackhole]")
        value = m if m else "off"
        if pid in mass:
            value = mass[pid]
        if value != "off":
            body.append(f"mass={value}")
        else:
            body.append("mass=off")
        spin_value = s if s else ""
        if pid in spin:
            spin_value = spin[pid]
        if spin_value:
            body.append(f"spin={spin_value}")
        (preset_dir / f"{pid}.conf").write_text("\n".join(body) + "\n", encoding="utf-8")
    rows = ["| Preset and type | Estimated mass | Estimated distance |", "| --- | ---: | --- |"]
    for line in (doc or {}).get("rows", ()):
        rows.append(line)
    if not doc:
        for cid, (_n, _m, _s, _c, dm, dd) in OBJECTS.items():
            rows.append(f"| {name_of(cid)}, class | {dm} | {dd} |")
    doc_path = tmp_path / "BLACKHOLE-OBJECTS.md"
    doc_path.write_text("\n".join(rows) + "\n", encoding="utf-8")
    header_path = tmp_path / "blackhole_objects.h"
    header_path.write_text(header if header is not None else c_header(), encoding="utf-8")
    return preset_dir, objects, doc_path, header_path


def run(tmp_path, **overrides):
    preset_dir, objects, doc, header = make_tree(tmp_path, **overrides)
    return audit.audit(
        preset_dir=preset_dir, objects_tsv=objects, doc_path=doc, header_path=header
    )


def test_consistent_tree_has_no_drift(tmp_path):
    result = run(tmp_path)
    assert result["drift"] == [], result["drift"]
    assert result["counts"]["presets"] == 6


def test_auto_counts_only_available_catalog_masses(tmp_path):
    result = run(tmp_path, mass={"cygnus-x-1": "auto", "phoenix-a": "auto"})
    assert result["counts"]["presets_with_mass"] == 5


def test_mass_drift_is_named(tmp_path):
    result = run(tmp_path, mass={"sagittarius-a-star": "4154000"})
    assert any("sagittarius-a-star: preset mass" in d for d in result["drift"]), result["drift"]


def test_mass_within_the_quoted_rounding_is_accepted(tmp_path):
    # TON 618 is quoted as 6.6e10 for a catalog 6.607e10: 0.1 percent, allowed.
    result = run(tmp_path, mass={"ton-618": "6.6e10"})
    assert result["drift"] == [], result["drift"]


def test_mass_on_an_unmeasured_row_is_drift(tmp_path):
    result = run(tmp_path, mass={"phoenix-a": "1e11"})
    assert any("phoenix-a: preset sets mass" in d for d in result["drift"]), result["drift"]


def test_spin_drift_is_named(tmp_path):
    result = run(tmp_path, spin={"gw150914": "0.67"})
    assert any("gw150914: preset spin" in d for d in result["drift"]), result["drift"]


def test_illustrative_spin_without_a_catalog_value_is_a_note(tmp_path):
    result = run(tmp_path, spin={"m87-star": "0.94"})
    assert result["drift"] == []
    assert any("m87-star: illustrative spin" in n for n in result["notes"])


def test_pinned_duplicate_mass_must_match(tmp_path):
    preset_dir, objects, doc, header = make_tree(tmp_path)
    (preset_dir / "m87-jet.conf").write_text(
        "[preset]\nname=M87 Jet\naccuracy=artistic\nsources=src\n[blackhole]\nmass=6500000000.0\n",
        encoding="utf-8",
    )
    clean = audit.audit(
        preset_dir=preset_dir, objects_tsv=objects, doc_path=doc, header_path=header
    )
    assert clean["drift"] == [], clean["drift"]
    (preset_dir / "m87-jet.conf").write_text(
        "[preset]\nname=M87 Jet\naccuracy=artistic\nsources=src\n[blackhole]\nmass=7000000000.0\n",
        encoding="utf-8",
    )
    drifted = audit.audit(
        preset_dir=preset_dir, objects_tsv=objects, doc_path=doc, header_path=header
    )
    assert any("m87-jet: mass" in d for d in drifted["drift"]), drifted["drift"]


def test_doc_row_must_quote_the_catalog_number(tmp_path):
    rows = [f"| {name_of(c)}, class | {dm} | {dd} |" for c, (_n, _m, _s, _c2, dm, dd) in OBJECTS.items()]
    rows[0] = rows[0].replace("4.297 million", "4.154 million")
    result = run(tmp_path, doc={"rows": rows})
    assert any("sgr-a-star row does not quote '4.297 million'" in d for d in result["drift"]), result["drift"]


def test_missing_doc_row_is_drift(tmp_path):
    rows = [f"| {name_of(c)}, class | {dm} | {dd} |" for c, (_n, _m, _s, _c2, dm, dd) in OBJECTS.items()]
    result = run(tmp_path, doc={"rows": rows[1:]})
    assert any("no table row for" in d for d in result["drift"]), result["drift"]


def test_gaps_list_uncatalogued_presets_and_massless_rows(tmp_path):
    preset_dir, objects, doc, header = make_tree(tmp_path)
    (preset_dir / "quasar.conf").write_text("[preset]\nname=Quasar\n[blackhole]\n", encoding="utf-8")
    result = audit.audit(
        preset_dir=preset_dir, objects_tsv=objects, doc_path=doc, header_path=header
    )
    assert "quasar" in result["gaps"]["presets_without_catalog_row"]
    assert "phoenix-a" in result["gaps"]["catalog_rows_without_mass"]
    assert result["drift"] == [], result["drift"]


def test_c_table_mass_drift_is_named(tmp_path):
    header = c_header().replace(".mass_msun = 4297000", ".mass_msun = 4.154e6")
    result = run(tmp_path, header=header)
    assert any("blackhole_objects.h: sagittarius-a-star mass_msun" in d for d in result["drift"]), result["drift"]


def test_c_table_unset_field_is_drift(tmp_path):
    header = c_header().replace(", .distance_pc = 8277", "")
    result = run(tmp_path, header=header)
    assert any("sagittarius-a-star distance_pc is unset" in d for d in result["drift"]), result["drift"]


def test_c_table_spin_range_must_contain_the_catalog_spin(tmp_path):
    header = c_header().replace(
        '.preset = "gw150914"', '.preset = "gw150914", .spin_min = 0.60, .spin_max = 0.64'
    )
    result = run(tmp_path, header=header)
    assert any("gw150914 spin range" in d for d in result["drift"]), result["drift"]


def test_committed_tree_is_reconciled():
    """The real tree: 279 presets, 224 catalog rows, 104 presets with a mass, no drift."""
    result = audit.audit()
    assert result["drift"] == [], result["drift"]
    counts = result["counts"]
    assert counts["presets"] == 279
    assert counts["catalog_rows"] == 224
    assert counts["presets_with_mass"] == 104


def test_check_exits_zero_on_the_committed_tree():
    proc = subprocess.run(
        [sys.executable, str(TOOLS / "bh_object_audit.py"), "--check"],
        capture_output=True, text=True, check=False,
    )
    assert proc.returncode == 0, proc.stdout + proc.stderr
    assert "drift: 0" in proc.stdout


def test_tidal_disruption_claims_follow_cited_sources():
    root = TOOLS.parent
    with (root / "data/blackhole-objects.tsv").open(encoding="utf-8", newline="") as catalog:
        rows = {row["id"]: row for row in csv.DictReader(catalog, delimiter="\t")}

    # Andreoni et al. (2022), main text and Methods sections 4 and 6.
    event = rows["at2022cmc"]
    assert "src-10.1038-s41586-022-05465-8" in event["sources"].split(";")
    assert float(event["redshift"]) == 1.19325
    assert abs(float(event["distance_pc"]) - 8.444e9) < 1.
    assert "luminosity distance" in event["distance_method"]
    assert not event["mass_best_msun"] and float(event["mass_hi_msun"]) == 5e8
    assert "jets like this one" in event["caveats"]
    assert "beaming factor is about 0.01" in event["caveats"]

    # Saxton et al. (2012) identify a TDE-like flare. Liu et al. (2014)
    # describe two possible binary models, neither a direct mass measurement.
    candidate = rows["sdss-j1201-30"]
    assert set(candidate["sources"].split(";")) == {
        "src-10.1051-0004-6361-201118367", "src-10.1088-0004-637x-786-2-103",
    }
    assert "Tidal disruption candidate" in candidate["class"]
    assert "consistent with" in candidate["caption"]
    assert not any(candidate[key] for key in ("mass_best_msun", "mass_lo_msun", "mass_hi_msun"))
    preset = root / "assets/screensaver-chooser/options/presets/blackhole/sdss-j1201-30.conf"
    assert f'description={candidate["caption"]}\n' in preset.read_text(encoding="utf-8")
    chooser = root / "assets/screensaver-chooser/presets.tsv"
    entry = next(line for line in chooser.read_text(encoding="utf-8").splitlines()
                 if line.startswith("blackhole_gles3--sdss-j1201-30\t"))
    assert entry.split("\t")[6] == candidate["caption"]
    enrichment = (root / "src/blackhole_enrichment_gen.h").read_text(encoding="utf-8")
    assert "beaming factor is about 0.01" in enrichment
    assert "A circular model with a 1e6 Msun primary also fits" in enrichment
