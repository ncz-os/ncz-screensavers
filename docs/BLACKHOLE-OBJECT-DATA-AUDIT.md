# Black Hole object data audit (step 1)

Status: audit complete, 2026-12-08. This is step 1 of
[BLACKHOLE-OBJECT-MODEL-SPEC.md](BLACKHOLE-OBJECT-MODEL-SPEC.md): reconcile the
object data with the research files, fix the drift, and list what has no
source. No engine or shader change is part of it.

## Where the numbers live

| Artifact | Role |
| --- | --- |
| `docs/research/blackhole-objects/` | Source of truth. One section per object, each number with a method, a confidence label and a primary source. |
| `data/blackhole-objects.tsv`, `data/blackhole-sources.tsv` | Converted from the research notes by `tools/bh_catalog_from_research.py`. |
| `assets/screensaver-chooser/options/presets/blackhole/*.conf` | What the renderer uses. Six are hand-written (`sagittarius-a-star`, `m87-star`, `ton-618`, `phoenix-a`, `cygnus-x-1`, `gw150914`); the other 88 carry `mass`, `spin` and the camera distances `tools/bh_objects_gen.py` derives from the catalog. |
| `docs/BLACKHOLE-OBJECTS.md` | The human table for the six named objects, plus the note that explains the generated presets. |
| `src/blackhole_objects.h` | The C table the telemetry and the caption read: mass, distance, redshift, spin range and progenitor masses. This is the "telemetry" half of the problem. |

Hand-written presets are the only place the values can drift, and the audit
found that they had.

## How to re-run

```
python3 tools/bh_object_audit.py            # report
python3 tools/bh_object_audit.py --check    # exit 1 on drift
python3 tools/bh_object_audit.py --json     # machine report
python3 -m pytest -q tools/tests/test_bh_object_audit.py
```

The audit is also a meson test (`blackhole-object-audit`). It compares every
preset mass and spin with the catalog row of the same object, allows only the
rounding the presets are written to (0.5 percent on mass, exact on spin),
requires the pinned duplicate masses, checks that each of the six rows in
`docs/BLACKHOLE-OBJECTS.md` quotes the catalog number, and checks the C table's
mass, distance, redshift and spin range against the same rows.

## Counts

| Measure | Value |
| --- | ---: |
| Presets | 133 |
| Catalog rows | 94 |
| Presets with a numeric mass | 54 |
| Presets without one | 79 |
| Catalog rows without a mass | 41 |
| Presets with no catalog row | 39 |
| Rows marked measured / estimated / model-dependent / disputed / candidate | 28 / 22 / 15 / 23 / 6 |

The 79 massless presets are 41 generated from rows with no published mass
(they carry `mass=off`) and 38 presets that do not describe a catalog object
(scene and palette demonstrations). No preset invents a mass: every mass that
is set comes from a catalog value or, for the six hand-written presets, from
the research entry.

## Drift found and fixed

| Object | Artifact | Before | After | Research value |
| --- | --- | --- | --- | --- |
| Sagittarius A* | `sagittarius-a-star.conf` mass | 4,154,000 | 4,297,000 | 4.297 +/- 0.012 e6 at R0 = 8277 pc (GRAVITY 2022) |
| Sagittarius A* | `sagittarius-a-star.conf` `eht-distance` | 0.008178 kpc | 0.008277 kpc | R0 = 8277 pc |
| Sagittarius A* | `.conf` description and `sources` | "4.154 million", GRAVITY 2019 | "4.297 million", GRAVITY 2022 DOI | as above |
| GW150914 | `gw150914.conf` mass | 62 | 63.1 | GWTC-1 remnant 63.1 +3.4/-3.0 |
| GW150914 | `gw150914.conf` spin | 0.67 | 0.69 | GWTC-1 remnant a_f = 0.69 +0.05/-0.04 |
| GW150914 | `gw150914.conf` `mass-ratio` | 0.805556 (29/36) | 0.859551 (30.6/35.6) | GWTC-1 progenitors 35.6 and 30.6 |
| GW150914 | `.conf` `sources` | 2016 discovery paper only | GWTC-1 (2019) for the parameters, 2016 for the detection | both, picked and cited |
| Sagittarius A* | `src/blackhole_objects.h` mass, distance, caption | 4.154e6, 8178 pc, "approx. 4.154 million" | 4.297e6, 8277 pc, "approx. 4.297 million" | as above |
| GW150914 | `src/blackhole_objects.h` mass, distance, spin range, progenitors, caption | 62, 410 Mpc, 0.60-0.72, 36 and 29 | 63.1, 440 Mpc, 0.65-0.74, 35.6 and 30.6 | GWTC-1 |
| Sagittarius A*, GW150914 | `docs/BLACKHOLE-OBJECTS.md` rows | old values, 410 million pc | as above, 440 million pc | as above |
| Phoenix A | `data/blackhole-objects.tsv` `name` (via `supermassive.md`) | "central galaxy (BCG) of the Phoenix cluster" | "Phoenix A, central galaxy (BCG) of the Phoenix cluster" | the object has a name |

The preset had mixed two GW150914 papers: the 62 solar mass remnant from the
2016 discovery paper with the 0.67 spin from the properties paper, and a
progenitor ratio from 2016. All three now come from GWTC-1, which the research
file lists first, and the sources line names both papers.

The Sagittarius A* preset was a full package behind: mass and distance from
GRAVITY 2019 while the research entry, the catalog and the caption had moved to
GRAVITY 2022 at R0 = 8277 pc. The removed note in `BLACKHOLE-OBJECTS.md` that
recorded this as an unresolved discrepancy is no longer true.

## Gaps: no source, no number

These are reported, not repaired. Inventing or guessing a value would break the
principle that every number is traceable.

| Gap | Count | What it means |
| --- | ---: | --- |
| Catalog rows with no mass | 41 | No published dynamical or virial measurement; the caption says so. The preset runs `mass=off`, which the engine maps to the supermassive default. |
| Presets with no catalog row | 39 | Scene and palette demonstrations, plus two that name a real object: `m87-jet` (pinned to the M87* mass, checked by the audit) and `microquasar`, whose name says "Cygnus X-1" while the catalog entry for that object is the separate `cygnus-x-1` preset. |
| Disputed masses | 23 | Published results conflict. The audit does not arbitrate; the confidence label carries the disagreement. |
| Preset confidence label | 133 | Every preset carries `accuracy=artistic` and nothing else. There is no preset or catalog field the engine reads that would let a HUD line show "measured", "estimated" or "disputed" per number. The spec's HUD tags need that field (step 4). |
| TON 618 catalog precision | 1 | The catalog stores 66,069,344,800.75964, converted from log M = 10.82. That is fifteen significant digits for a value the research calls "about 6.6e10" with a factor-of-a-few uncertainty, and the preset already uses 6.6e10. The catalog conversion is left as it is (the number is arithmetic, not invented), but it should not be shown as precision. |

Illustrative spins are recorded as notes, not drift: Sagittarius A* 0.9, M87*
0.94, TON 618 0.9 and Cygnus X-1 0.998 have no measured value in the research,
and the presets label them artistic. Cygnus X-1's value is the renderer's 0.998
cap of a measured lower bound above 0.9985.

## What is not verified

- No primary paper was opened. Every "research value" above is quoted from
  `docs/research/blackhole-objects/`, which the specification names as the
  source of truth; the DOIs in those files were not re-checked.
- The rendered result of the changed presets was not viewed: no build, no GPU
  run. The mass and distance changes alter scale and framing, and the preset
  descriptions now say the new numbers, but whether the frame still looks
  right is for the visual pass in step 6.
- The two C tests (`tests/test_blackhole_objects.c`,
  `tests/test_blackhole_objects_gen.c`) were compiled directly with `cc` and
  run, not through meson, because no build directory exists on this host.
- `data/blackhole-objects.tsv` was regenerated with
  `tools/bh_catalog_from_research.py --outdir data`; the only change it made
  was the Phoenix A name. `tools/bh_objects_gen.py --check` passes, so the 88
  generated presets, the generated header and `docs/BLACKHOLE-PRESETS.md` are
  in step with it.
