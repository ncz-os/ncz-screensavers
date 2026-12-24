#!/usr/bin/env python3
"""Read-only audit of the Black Hole object data.

An object's numbers live in three places and they drift apart:

* ``data/blackhole-objects.tsv``: the research-derived catalog, converted from
  ``docs/research/blackhole-objects/`` (the source of truth);
* ``assets/screensaver-chooser/options/presets/blackhole/<id>.conf``: what the
  renderer actually uses, generated from the catalog except for the six
  hand-written presets, which are exactly where drift starts;
* ``docs/BLACKHOLE-OBJECTS.md``: the human-readable table;
* ``src/blackhole_objects.h``: the C table the telemetry and the caption read.

This tool compares all three and reports every disagreement. It never writes:
``--check`` exits 1 on drift so a build or a test can fail on it.

Physics status: the mass and spin of a hand-written preset must match the
catalog row it names (within the rounding the preset is allowed), the catalog
row must be reachable from the research file that produced it, and the doc row
must quote the catalog value. Anything the audit cannot trace is listed under
gaps, not guessed.

    python3 tools/bh_object_audit.py            # human report
    python3 tools/bh_object_audit.py --check    # exit 1 on drift
    python3 tools/bh_object_audit.py --json     # machine report
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import bh_objects_gen as gen  # noqa: E402

#: A preset mass may differ from the catalog by this fraction: the presets
#: quote the catalog value to two or three significant figures (TON 618 is
#: 6.6e10 for 6.607e10), and nothing looser is defensible.
MASS_TOLERANCE = 0.005
#: Spins are single-decimal values in both files: anything but an exact match
#: means one of them cites a different paper.
SPIN_TOLERANCE = 1e-6

#: Strings the hand-written doc row for a catalog object must contain. Each
#: one is a number the research file states, rendered the way the doc renders
#: it, so a silent edit on either side fails here.
DOC_NUMBERS = {
    "sgr-a-star": ("4.297 million", "8,277 pc"),
    "m87-star": ("6.5 billion", "16.8 million pc"),
    "ton-618": ("66 billion", "2.219"),
    "phoenix-a": ("0.596",),
    "cyg-x1": ("21.2", "2,220 pc"),
    "gw150914": ("63.1", "440 million pc"),
}

#: Presets that deliberately republish another object's mass (the M87 jet is
#: M87* seen side-on). Value is the catalog id whose mass it must equal.
MASS_PINS = {"m87-jet": "m87-star"}

#: The hand-written C object table the telemetry reads.
C_TABLE = gen.ROOT / "src" / "blackhole_objects.h"
#: One ``bh_object`` initializer; entries carry no nested braces.
C_ENTRY = re.compile(r'\{[^{}]*?\.preset = "([^"]+)"[^{}]*?\}', re.S)
C_FIELDS = (
    "mass_msun", "distance_pc", "redshift", "spin_min", "spin_max",
    "primary_msun", "secondary_msun",
)


def read_conf(path: Path) -> dict[tuple[str, str], str]:
    """``{(section, key): value}`` for one key-file preset."""
    section = ""
    values: dict[tuple[str, str], str] = {}
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1]
            continue
        if "=" in line:
            key, value = line.split("=", 1)
            values[(section, key.strip())] = value.strip()
    return values


def conf_float(values: dict[tuple[str, str], str], key: str) -> float | None:
    """The numeric ``key`` from the ``[blackhole]`` section, or None when unset,
    blank or ``off`` (the two ways a preset says 'no mass')."""
    raw = values.get(("blackhole", key))
    if raw is None:
        return None
    raw = raw.strip()
    if not raw or raw.lower() == "off":
        return None
    try:
        return float(raw)
    except ValueError:
        return None


def c_table(path: Path) -> dict[str, dict[str, float]]:
    """``{preset: {field: value}}`` for ``src/blackhole_objects.h``."""
    text = path.read_text(encoding="utf-8")
    table: dict[str, dict[str, float]] = {}
    for match in C_ENTRY.finditer(text):
        block = match.group(0)
        values: dict[str, float] = {}
        for field in C_FIELDS:
            found = re.search(rf"\.{field} = ([0-9.]+(?:[eE][+-]?\d+)?)", block)
            if found:
                values[field] = float(found.group(1))
        table[match.group(1)] = values
    return table


def preset_files(preset_dir: Path) -> dict[str, dict[tuple[str, str], str]]:
    return {p.stem: read_conf(p) for p in sorted(preset_dir.glob("*.conf"))}


def _float(value: str | None) -> float | None:
    try:
        return float(value) if value not in (None, "") else None
    except ValueError:
        return None


def close(a: float, b: float, tolerance: float) -> bool:
    if tolerance < 1.0:
        return abs(a - b) <= max(abs(b), 1.0) * tolerance
    return abs(a - b) <= tolerance


def doc_row(doc: str, name: str) -> str | None:
    """The doc table row whose first cell starts with ``name``."""
    for line in doc.splitlines():
        if not line.startswith("|"):
            continue
        cells = line.split("|")
        if len(cells) > 1 and cells[1].strip().startswith(name):
            return line
    return None


def audit(
    *,
    preset_dir: Path = gen.PRESET_DIR,
    objects_tsv: Path = gen.OBJECTS_TSV,
    doc_path: Path | None = None,
    header_path: Path | None = None,
) -> dict:
    """Compare presets, catalog and doc; return counts, drift and gaps."""
    rows = gen.read_catalog() if objects_tsv == gen.OBJECTS_TSV else gen.read_tsv(
        objects_tsv, ["id", "name", "class", "mass_best_msun", "scene"]
    )
    confs = preset_files(preset_dir)
    doc = (doc_path or gen.ROOT / "docs" / "BLACKHOLE-OBJECTS.md").read_text(encoding="utf-8")
    table = c_table(header_path or C_TABLE)
    by_pid = {gen.preset_id(r["id"]): r for r in rows}

    drift: list[str] = []
    notes: list[str] = []
    for pid, values in sorted(confs.items()):
        mass = conf_float(values, "mass")
        spin = conf_float(values, "spin")
        if pid in MASS_PINS:
            target = by_pid.get(MASS_PINS[pid])
            if target is None:
                drift.append(f"{pid}: pinned to missing catalog row {MASS_PINS[pid]}")
            elif mass is None:
                continue
            elif not close(mass, gen.engine_mass(target), MASS_TOLERANCE):
                drift.append(
                    f"{pid}: mass {mass:g} is not the pinned {MASS_PINS[pid]} mass "
                    f"{gen.engine_mass(target):g}"
                )
            continue
        row = by_pid.get(pid)
        if row is None:
            continue
        expected = gen.engine_mass(row)
        if expected:
            if mass is not None and not close(mass, expected, MASS_TOLERANCE):
                drift.append(
                    f"{pid}: preset mass {mass:g} does not match catalog {expected:g} "
                    f"({row['id']}, {row['confidence']}, {row['mass_method']})"
                )
        elif mass is not None:
            drift.append(
                f"{pid}: preset sets mass {mass:g} but catalog row {row['id']} has no mass"
            )
        expected_spin = gen.engine_spin(row)
        if expected_spin is None and spin is not None:
            notes.append(f"{pid}: illustrative spin {spin:g}, catalog has no value")
        elif expected_spin is not None and spin is not None and not close(
            spin, expected_spin, SPIN_TOLERANCE
        ):
            drift.append(
                f"{pid}: preset spin {spin:g} does not match catalog {expected_spin:g}"
            )

    # The C table carries the same numbers to the telemetry and the caption.
    for pid, values in sorted(table.items()):
        row = by_pid.get(pid)
        if row is None:
            continue
        # Mass and distance are the scale numbers the depiction uses: the
        # catalog value must be carried, not dropped. The redshift is an
        # optional display field, so a carried value must match but an absent
        # one is not drift.
        for field, expected in (
            ("mass_msun", gen.engine_mass(row)),
            ("distance_pc", _float(row.get("distance_pc"))),
        ):
            got = values.get(field)
            if got is None or got == 0:
                if expected:
                    drift.append(
                        f"src/blackhole_objects.h: {pid} {field} is unset but the catalog has {expected:g}"
                    )
                continue
            if expected is None:
                drift.append(
                    f"src/blackhole_objects.h: {pid} sets {field} {got:g} but the catalog has no value"
                )
            elif not close(got, expected, MASS_TOLERANCE):
                drift.append(
                    f"src/blackhole_objects.h: {pid} {field} {got:g} does not match catalog {expected:g}"
                )
        redshift = values.get("redshift")
        expected_z = _float(row.get("redshift"))
        if redshift and expected_z is None:
            drift.append(
                f"src/blackhole_objects.h: {pid} sets redshift {redshift:g} but the catalog has no value"
            )
        elif redshift and expected_z is not None and not close(redshift, expected_z, MASS_TOLERANCE):
            drift.append(
                f"src/blackhole_objects.h: {pid} redshift {redshift:g} does not match catalog {expected_z:g}"
            )
        spin = gen.engine_spin(row)
        lo, hi = values.get("spin_min"), values.get("spin_max")
        if spin is not None and lo is not None and hi is not None and not lo <= spin <= hi:
            drift.append(
                f"src/blackhole_objects.h: {pid} spin range {lo:g}..{hi:g} excludes catalog {spin:g}"
            )

    for cid, wanted in DOC_NUMBERS.items():
        row = by_pid.get(gen.preset_id(cid))
        if row is None:
            drift.append(f"doc check: no catalog row for {cid}")
            continue
        line = doc_row(doc, gen.display_name(row["name"], gen.preset_id(cid)))
        if line is None:
            drift.append(f"doc check: no table row for {gen.display_name(row['name'], cid)}")
            continue
        for text in wanted:
            if text not in line:
                drift.append(
                    f"docs/BLACKHOLE-OBJECTS.md: {cid} row does not quote {text!r}"
                )

    catalogued = set(by_pid)
    uncatalogued = sorted(set(confs) - catalogued)
    # Below the manual input floor, auto takes the mass from the object record.
    with_mass = [
        pid for pid, v in confs.items()
        if conf_float(v, "mass") is not None
        or (v.get(("blackhole", "mass")) == "auto" and pid in by_pid
            and gen.engine_mass(by_pid[pid]) > 0)
    ]
    massless_rows = sorted(r["id"] for r in rows if not gen.engine_mass(r))
    return {
        "counts": {
            "presets": len(confs),
            "catalog_rows": len(rows),
            "presets_with_mass": len(with_mass),
            "presets_without_mass": len(confs) - len(with_mass),
            "catalog_rows_without_mass": len(massless_rows),
            "presets_without_catalog_row": len(uncatalogued),
            "confidence": {
                label: sum(1 for r in rows if r["confidence"] == label)
                for label in ("measured", "estimated", "model-dependent", "disputed", "candidate")
            },
        },
        "drift": drift,
        "notes": notes,
        "gaps": {
            "catalog_rows_without_mass": massless_rows,
            "presets_without_catalog_row": uncatalogued,
            "presets_without_sources": sorted(
                pid for pid, v in confs.items() if not v.get(("preset", "sources"))
            ),
            "presets_without_accuracy": sorted(
                pid for pid, v in confs.items() if not v.get(("preset", "accuracy"))
            ),
            "catalog_rows_without_confidence": sorted(
                r["id"] for r in rows if not r["confidence"].strip()
            ),
        },
    }


def report(result: dict) -> str:
    counts = result["counts"]
    lines = [
        "Black Hole object data audit",
        "",
        f"presets {counts['presets']}, catalog rows {counts['catalog_rows']}, "
        f"presets with a mass {counts['presets_with_mass']}, "
        f"without {counts['presets_without_mass']}",
        "confidence: " + ", ".join(f"{k} {v}" for k, v in counts["confidence"].items()),
        f"presets with no catalog row: {counts['presets_without_catalog_row']}",
        f"catalog rows with no mass: {counts['catalog_rows_without_mass']}",
        "",
    ]
    lines.append(f"drift: {len(result['drift'])}")
    lines += [f"  {d}" for d in result["drift"]]
    lines.append(f"notes: {len(result['notes'])}")
    lines += [f"  {n}" for n in result["notes"]]
    gaps = result["gaps"]
    for key in (
        "presets_without_sources",
        "presets_without_accuracy",
        "catalog_rows_without_confidence",
    ):
        lines.append(f"gaps.{key}: {len(gaps[key])} {gaps[key] if gaps[key] else ''}".rstrip())
    return "\n".join(lines)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true", help="exit 1 when the data has drifted")
    ap.add_argument("--json", action="store_true", help="print the report as JSON")
    args = ap.parse_args()
    result = audit()
    print(json.dumps(result, indent=2, sort_keys=True) if args.json else report(result))
    if args.check and result["drift"]:
        sys.exit(1)


if __name__ == "__main__":
    main()
