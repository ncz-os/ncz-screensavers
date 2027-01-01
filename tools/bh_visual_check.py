#!/usr/bin/env python3
"""Check data/blackhole-visual.json against the object and reference tables.

Usage: bh_visual_check.py [REPO_ROOT]
"""

import csv
import json
import math
import sys
from pathlib import Path

STATUSES = (
    "measured",
    "estimated",
    "model",
    "claim",
    "limit",
    "derived",
    "derived_in_source",
)
G_MSUN = 1.32712440018e20  # m^3 s^-2
C = 299792458.0
PC = 3.0856775814913673e16
RAD_TO_UAS = 180 / math.pi * 3600e6


def shadow_uas(mass_msun, distance_pc):
    """Angular diameter of the shadow of a non-spinning hole."""
    rg = G_MSUN * mass_msun / C**2
    return 2 * math.sqrt(27) * rg / (distance_pc * PC) * RAD_TO_UAS


def _ids(path, column):
    with open(path, newline="", encoding="utf-8") as handle:
        reader = csv.DictReader(handle, delimiter="\t", quoting=csv.QUOTE_NONE)
        return {row[column] for row in reader}


def check(root):
    """Return (stats, problems)."""
    data = Path(root) / "data"
    doc = json.loads((data / "blackhole-visual.json").read_text(encoding="utf-8"))
    objects = _ids(data / "blackhole-objects.tsv", "id")
    refs = _ids(data / "blackhole-references.tsv", "key")
    known = doc["_schema"]["fields"]
    keys = set(doc["_schema"]["entry_keys"])
    problems, values = [], 0
    for oid, record in doc["objects"].items():
        if oid not in objects:
            problems.append(f"{oid}: not in blackhole-objects.tsv")
        position = record.get("position")
        if position:
            if not 0 <= position["ra_deg"] < 360:
                problems.append(f"{oid}: ra_deg out of range")
            if not -90 <= position["dec_deg"] <= 90:
                problems.append(f"{oid}: dec_deg out of range")
            if "ref" in position and position["ref"] not in refs:
                problems.append(f"{oid}: position cites an unknown reference")
        for name, entries in record["fields"].items():
            if name not in known:
                problems.append(f"{oid}: field {name} is not in the schema")
            for entry in entries:
                values += 1
                where = f"{oid}.{name}"
                if set(entry) - keys:
                    problems.append(f"{where}: unknown keys {set(entry) - keys}")
                if entry.get("status") not in STATUSES:
                    problems.append(f"{where}: bad status")
                if entry.get("value") is None and "lo" not in entry:
                    problems.append(f"{where}: neither value nor range")
                if entry.get("status") == "derived":
                    if not entry.get("formula"):
                        problems.append(f"{where}: derived without a formula")
                    if "ref" not in entry and "inputs" not in entry:
                        problems.append(f"{where}: derived without inputs")
                elif entry.get("ref") not in refs or not entry.get("quote"):
                    problems.append(f"{where}: needs a known ref and a quote")
                if name == "shadow_diameter_uas":
                    inputs = entry["inputs"]
                    want = shadow_uas(
                        inputs["mass_msun"], inputs["angular_diameter_distance_pc"]
                    )
                    if not math.isclose(entry["value"], want, rel_tol=0.01):
                        problems.append(f"{where}: does not match its formula")
                if known.get(name, {}).get("unit"):
                    value = entry.get("value")
                    if value is not None and not isinstance(value, (int, float)):
                        problems.append(f"{where}: a field with a unit needs a number")
                if "log10" in entry and entry.get("value") is not None:
                    if not math.isclose(
                        entry["value"], 10 ** entry["log10"], rel_tol=0.01
                    ):
                        problems.append(f"{where}: value does not match log10")
    return {"objects": len(doc["objects"]), "values": values}, problems


def main(argv):
    root = argv[0] if argv else Path(__file__).resolve().parent.parent
    stats, problems = check(root)
    for problem in problems:
        print(problem)
    print(
        f"visual: {stats['objects']} objects, {stats['values']} values, "
        f"{len(problems)} problems"
    )
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
