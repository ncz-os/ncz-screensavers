# Chart object distances: catalog audit, 2026-12-13

Scope: the three objects where the operator's 2026-12-13 chart of nearby black
holes disagrees with `data/blackhole-objects.tsv`. This is an audit only. No
catalog distance was changed in this pass; each disagreement is left as an open
question for the operator unless a primary source clearly supports a change and
the existing row's source is weaker.

Conversion used throughout: 1 pc = 3.2616 ly, the value named in the operator
brief. `tools/bh_objects_gen.py` uses 3.26156 when it renders a distance in
light-years, a 0.001% difference that does not change any rounded figure here.

Sources read for this audit:

- Gaia Collaboration, Mazeh T. et al. (2026), Gaia Data Release 4: Dormant black
  holes discovered in binaries, arXiv:2612.04279, accepted for A&A (Gaia DR4
  special issue). Catalog key `src-arxiv-2612.04279`.
- El-Badry K. (2026), A magnetic white dwarf merger product orbiting the nearest
  known black hole, arXiv:2612.05617. Catalog key `src-arxiv-2612.05617`.
- Howil K. et al. (2025), A&A 694, A94, arXiv:2403.09006. Catalog key
  `src-10.1051-0004-6361-202451046`.

## Summary table

| Object | Catalog `distance_pc` | Chart | Primary-source value | Action taken |
|---|---|---|---|---|
| A0620-00 | 1060 (3,457 ly) | 1,441 pc (4,700 +-800 ly) | 1.06 +-0.12 kpc, Cantrell et al. 2010 | none; open question |
| GRS 1124-683 | 4950 (16,145 ly) | 1,656 pc (5,400 +6,900/-1,900 ly) | 4.95 (+0.69/-0.65) kpc, Wu et al. 2016 | none; open question |
| Gaia BH3 | 590 (1,924 ly) | 564 pc (1,840 +-30 ly) | not verified in a primary source here | none; open question |

## A0620-00 (V616 Mon)

- Catalog: `distance_pc = 1060`, caption says 3,457 light-years.
- Chart: 4,700 +-800 ly, i.e. 1,441 pc.
- Primary source: Cantrell A.G. et al. (2010), ApJ 710, 1127,
  doi:10.1088/0004-637X/710/2/1127, arXiv:1001.0261, quoted in
  `docs/research/blackhole-objects/stellar.md` as "1.06 +-0.12 kpc, from the
  dynamical model plus stellar magnitudes with disk light removed. Not a
  parallax." That value is already cited in the row
  (`src-10.1088-0004-637x-710-2-1127`).
- Recommendation: keep 1060 pc. The chart value is about 36% high and sits
  outside the published 1 sigma range (1.06 +-0.12 kpc = 940 to 1,180 pc). No
  primary source read here supports 1,441 pc.
- Open question for the operator: where does the chart's 4,700 +-800 ly come
  from? If it is a Gaia DR4 parallax for the optical counterpart, that is a
  different measurement basis than the 2010 dynamical model and is worth a
  separate citation before any row change.
- Change made nearby: the caption rounded 3,457 ly up to 3,500 ly. It now says
  3,457 light-years so the caption matches the row's own `distance_pc`. The
  distance value itself is unchanged.

## GRS 1124-683 (GS 1124-683, Nova Muscae 1991, GU Mus)

- Catalog: `distance_pc = 4950` (16,145 ly).
- Chart: 5,400 +6,900/-1,900 ly, i.e. 1,656 pc, with an implied range of about
  1,073 to 3,770 pc.
- Primary source: Wu J. et al. (2016), ApJ 825, 46,
  doi:10.3847/0004-637X/825/1/46, arXiv:1601.00616, quoted in
  `docs/research/blackhole-objects/stellar.md` as "4.95 (+0.69/-0.65) kpc,
  photometric/dynamical model". That value is already cited in the row
  (`src-10.3847-0004-637x-825-1-46`).
- Recommendation: keep 4950 pc. The chart value is a factor of about three
  smaller and is not inside the published range. The two cannot both be right,
  and the catalog side is the one with a cited primary measurement.
- Open question for the operator: the chart figure looks like it belongs to a
  different object or to a much older, pre-2016 distance. Please confirm the
  chart row before anything changes. A Gaia parallax for GU Mus would settle it;
  none was read here.
- Note: this row also carries `confidence = disputed` (the published spin
  analyses conflict). The distance disagreement is separate from that and does
  not change the label.

## Gaia BH3

- Catalog: `distance_pc = 590` (1,924 ly), caption says 1,900 light-years.
- Chart: 1,840 +-30 ly, i.e. 564 pc.
- Primary source: not verified in this pass. The row cites
  `src-10.1051-0004-6361-202449763` (Gaia Collaboration 2024, A&A) plus
  `src-arxiv-2612.04279`. The Gaia DR4 dormant-black-hole paper's abstract was
  read for this audit and it names Gaia BH3 only for its mass (about 31 solar
  masses); it gives no BH3 distance in the abstract. The 590 pc figure is
  recorded in the row without a distance method, and the research note
  `docs/research/blackhole-objects/stellar.md` carries the same number.
- The difference is 26 pc, about 4.6%, and the chart quotes a +-30 ly (about
  +-9 pc) error, so the two are close but not the same measurement.
- Recommendation: keep 590 pc and leave it as an open question. The task rule is
  to change a catalog value only when a primary source clearly supports it and
  the existing row's source is weaker; here no primary value was read at all, so
  neither condition is met.
- Open question for the operator: which Gaia release and which parallax underly
  the 1,840 +-30 ly figure? With a cited parallax this row can be moved to the
  measured value and the caption updated in the same pass.

## What was changed in this pass

Only these three items, all of them caption-level, all regenerated from
`data/blackhole-objects.tsv` by `tools/bh_objects_gen.py`:

1. A0620-00 caption: 3,500 -> 3,457 light-years, matching the row's 1060 pc.
2. Gaia BH21 caption: 650 -> 649 light-years, matching the row's 199 pc
   (199 x 3.2616 = 649.1). The Gaia DR4 paper's abstract names no per-object
   distance, so the row's derived 199 pc stands and the caption now agrees with
   it.
3. Gaia BH27 caption and caveats: the row's 129 pc and its 8.9 +-0.3 solar
   masses come from arXiv:2612.05617, whose arXiv record was withdrawn on
   2026-12-07 pending consultation with collaborators. The caption and caveats
   now say UNVERIFIED and name the withdrawal. The numbers themselves are
   unchanged.

No `distance_pc` value was changed anywhere in this pass.

## Gaia BH27 and Gaia BH21 citations

- Gaia BH27 cites `src-arxiv-2612.05617` (El-Badry 2026). That is the primary
  paper named in the task. The arXiv abstract page was read on 2026-12-13 and
  confirms: 8.9 +-0.3 solar masses, eccentricity 0.13, a 16.3 year orbit, a
  21.7 minute white dwarf spin, a 1.1 solar mass carbon-atmosphere white dwarf
  with a surface field of a few MG, and a distance of 129 pc. It also states the
  record was withdrawn. The source row and the object row now carry that status.
- Gaia BH21 cites `src-arxiv-2612.04279` (Gaia Collaboration, Mazeh T. et al.
  2026), the Gaia DR4 dormant-black-hole paper, which is its primary source. Its
  abstract confirms 26 high-confidence dormant black hole binaries, 23
  previously unknown, masses mostly below 20 solar masses with two near 31 and
  one near 37, and distances mostly 1 to 2 kpc with one system at 200 pc. It
  does not give per-object numbers, so the row's BH21 figures (10.24 solar
  masses, 199 pc, 0.37 solar mass white dwarf, 172.8 day orbit) stay marked as
  derived from that paper's table and are not independently re-verified here.
- The research note `docs/research/blackhole-objects/stellar.md` cites the same
  Gaia DR4 paper with the journal DOI 10.1051/0004-6361/202662927. The catalog
  source row for that paper carries the arXiv id only, because the catalog TSV
  keeps one identifier column pair per row and the arXiv id is what the engine
  prints. No change was made; recorded here so the operator can see both ids.

## Gaia18ajz, added in this pass

New row `gaia18ajz`, from Howil K. et al. (2025), A&A 694, A94,
arXiv:2403.09006, catalog key `src-10.1051-0004-6361-202451046`. The abstract
page was read on 2026-12-13 and confirms:

- Most probable lens: 4.9 (+5.4/-2.3) solar masses at 1.14 (+0.75/-0.57) kpc.
- Less probable lens: 11.1 (+10.3/-4.7) solar masses at 1.31 (+0.80/-0.60) kpc.
- Einstein timescales of 316 (+36/-30) days and 299 (+25/-22) days.
- The blended light suggests a dark stellar remnant rather than a main-sequence
  star.

Row decisions:

- `distance_pc = 1140` (1.14 kpc), the most probable solution. The chart's
  3,800 +-2,700 ly (1,165 pc) agrees within its error bar.
- `confidence = candidate`: the black hole interpretation is unconfirmed, which
  is what the vocabulary means by candidate.
- `scene = single`, `environment = galaxy`, matching the isolated microlensing
  row `ogle-2011-blg-0462`.
- `mass_best_msun = 4.9`, `mass_lo_msun = 2.6`, `mass_hi_msun = 10.3`. Those are
  4.9 -2.3 and 4.9 +5.4, the most probable solution's own bounds. The less
  probable solution is recorded in `mass_method` and `caveats` instead of being
  folded into the bounds.
- The low-mass alternative of about 1 solar mass at about 8 kpc, and the
  statement that Gaia DR4 astrometry could decide, are recorded in `caveats`.
  The 1 solar mass / 8 kpc figure comes from the operator brief, not from the
  abstract, so it is marked UNVERIFIED in the row.

## Not verified

- The chart itself. It was supplied as text in the task brief; no chart file was
  opened.
- The Gaia BH3 distance in any primary source. The 590 pc catalog value and the
  564 pc chart value are both unconfirmed here.
- Per-object Gaia DR4 numbers for Gaia BH21 and the other 23 dormant black hole
  binaries. The paper's abstract was read; its Table 1 was not.
- The published (post-withdrawal) version of arXiv:2612.05617. Only the arXiv
  record was read.
- Whether the A&A version of the Gaia DR4 dormant-black-hole paper carries the
  same numbers as the arXiv preprint.
- Constellations for Gaia18ajz and Gaia BH27 beyond the paper's own sky
  coordinates; the Gaia18ajz row marks its constellation "(not re-verified)".