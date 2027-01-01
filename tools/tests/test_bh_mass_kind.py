# SPDX-License-Identifier: Apache-2.0
"""A mass is published because the object record says so, not because of where
the number was written. Every number a preset writes must be its record's."""

import csv
import pathlib
import shutil
import subprocess

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
PRESETS = ROOT / "assets" / "screensaver-chooser" / "options" / "presets" / "blackhole"
# Record ids the engine knows under another preset name.
PRESET_NAME = {"sgr-a-star": "sagittarius-a-star", "cyg-x1": "cygnus-x-1"}
# Artistic presets with a number and no object record: nothing is printed.
NO_RECORD = {"m87-jet"}

PROGRAM = r"""
#include <assert.h>
#include "bh_mass_source.h"
int main(void){
 assert(bh_mass_classify(21.2,21.2,1,0)==BH_MASS_PUBLISHED);
 assert(bh_mass_classify(30.,21.2,1,0)==BH_MASS_ILLUSTRATIVE);
 assert(bh_mass_classify(30.,21.2,1,1)==BH_MASS_ILLUSTRATIVE);
 assert(bh_mass_classify(30.,0.,1,1)==BH_MASS_UNKNOWN);
 assert(bh_mass_classify(30.,0.,0,0)==BH_MASS_ILLUSTRATIVE);
 assert(bh_mass_classify(30.,0.,0,1)==BH_MASS_USER);
 return 0;
}
"""


@pytest.mark.skipif(not shutil.which("cc"), reason="no C compiler")
def test_classify(tmp_path):
    (tmp_path / "t.c").write_text(PROGRAM)
    subprocess.run(
        [
            "cc",
            "-I",
            str(ROOT / "src"),
            str(tmp_path / "t.c"),
            "-o",
            str(tmp_path / "t"),
            "-lm",
        ],
        check=True,
    )
    subprocess.run([str(tmp_path / "t")], check=True)


def table(name):
    with open(ROOT / "data" / name, newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f, delimiter="\t"))


def test_every_preset_mass_is_its_cited_record():
    keys = {r["key"] for r in table("blackhole-sources.tsv")}
    rows = {
        PRESET_NAME.get(r["id"], r["id"]): r for r in table("blackhole-objects.tsv")
    }
    wrong = []
    for conf in sorted(PRESETS.glob("*.conf")):
        values = dict(
            line.split("=", 1)
            for line in conf.read_text().splitlines()
            if "=" in line and not line.startswith("#")
        )
        mass = values.get("mass", "off")
        if mass in ("off", "auto") or conf.stem in NO_RECORD:
            continue
        row = rows.get(conf.stem)
        best = float(row["mass_best_msun"] or 0) if row else 0.0
        cited = [s for s in row["sources"].split(";") if s] if row else []
        # Presets round a long catalog figure (TON 618).
        if (
            not best
            or abs(float(mass) - best) > 2e-3 * best
            or not cited
            or set(cited) - keys
        ):
            wrong.append((conf.stem, mass, best))
    assert not wrong


def test_engine_judges_every_mass_by_the_record():
    engine = (ROOT / "src" / "gles3_blackhole.c").read_text()
    assert "bh_mass_classify(s->mass," in engine


# For every preset: what the object table the engine reads
# says, and how the engine's rule judges the number the preset writes.
SWEEP = r"""
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "blackhole_objects.h"
#include "bh_mass_source.h"
int main(void){
 char preset[128]; double mass;
 while(scanf("%127s %lf",preset,&mass)==2){
  const bh_object*o=bh_object_find(preset);
  double published=o?o->mass_msun:0.;
  if(mass==0.)mass=published;
  printf("%s %.17g %d\n",preset,published,
         mass>0.?(int)bh_mass_classify(mass,published,o!=NULL,0):-1);
 }
 return 0;
}
"""


@pytest.mark.skipif(not shutil.which("cc"), reason="no C compiler")
def test_no_preset_says_unmeasured_beside_a_mass(tmp_path):
    """The Info screen shows the record's mass; the RS card gives a size only
    for a published one. No preset may show the first and deny the second."""
    (tmp_path / "s.c").write_text(SWEEP)
    subprocess.run(
        [
            "cc",
            "-I",
            str(ROOT / "src"),
            str(tmp_path / "s.c"),
            "-o",
            str(tmp_path / "s"),
            "-lm",
        ],
        check=True,
    )
    rows = {
        PRESET_NAME.get(r["id"], r["id"]): r for r in table("blackhole-objects.tsv")
    }
    asked = []
    for conf in sorted(PRESETS.glob("*.conf")):
        values = dict(
            line.split("=", 1)
            for line in conf.read_text().splitlines()
            if "=" in line and not line.startswith("#")
        )
        mass = values.get("mass", "auto")
        # 0 takes the record's own number, -1 draws no hole mass at all.
        number = {"auto": 0.0, "off": -1.0}.get(mass)
        asked.append(f"{conf.stem} {float(mass) if number is None else number}")
    out = subprocess.run(
        [str(tmp_path / "s")],
        input="\n".join(asked),
        check=True,
        capture_output=True,
        text=True,
    ).stdout.split("\n")
    seen, wrong = {}, []
    for preset, published, kind in (line.split() for line in out if line):
        published, kind = float(published), int(kind)
        row = rows.get(preset)
        shown = float(row["mass_best_msun"] or 0) if row else published
        # BH_MASS_PUBLISHED is 1: a size on the card exactly where a mass is shown.
        if (shown > 0) != (published > 0) or (published > 0) != (kind == 1):
            wrong.append((preset, shown, published, kind))
        seen[preset] = kind
    assert not wrong
    assert seen["centaurus-a"] == 1
    assert seen["swift-j1910-2-0546"] == -1  # nobody has measured it
