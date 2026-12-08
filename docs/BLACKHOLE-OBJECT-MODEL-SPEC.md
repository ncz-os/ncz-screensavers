# Black Hole object model, HUD and marquee: specification

Status: draft for review, 2026-12-08. Nothing here is implemented yet.

## 1. Why

Operator requirement (2026-12-08): the screensaver must have real educational value, not be only an
interesting toy. Scientists, researchers, educators and students may read it. Different objects must
look different, and what the HUD says must be defensible.

Audit of the current state (package line 708b8440):

- 133 object presets. 54 set `mass`. The rest use scene defaults.
- Framing is by class bucket, not by object: stellar-mass singles sit at `distance-min/max` 32 to 36,
  supermassive singles at 15 to 18, quasars at 32 to 42. M87* (6.5e9 solar masses) and NGC 4258 (4e7)
  are framed identically. Merger presets set no framing.
- `disk-outer` is set on three presets only (Sgr A* 7, M87* 9, TON 618 38).
- The depicted object is named only in a caption, only when a preset is chosen. The top-left
  telemetry shows class, seed and flight plan.
- Preset and research data have drifted: the Sgr A* preset says 4.154 million solar masses, the
  research file says 4.297e6 at R0 = 8277 pc.

## 2. Principles

1. The research files under `docs/research/blackhole-objects/` stay the source of truth. Catalogue,
   presets and HUD text derive from them. A test keeps them consistent.
2. Every displayed number carries a confidence label: measured, estimated, model-dependent, disputed,
   candidate, or artistic. A depiction detail that is chosen for display is labelled artistic.
3. No number is invented. Values that cannot be traced to a primary source are omitted, not guessed.
4. Physical limits are enforced in code, not left to the preset author.
5. US spelling, plain wording, no exploit or marketing language.

## 3. Scale model

Inputs per object (from the verified record): mass M, distance D, type, spin, inclination, optional
binary masses and separation, accretion state.

Derived, all computed, none hand-tuned per object:

| Quantity | Rule |
|---|---|
| Horizon, shadow | r_s = 2GM/c^2 (2.95 km per solar mass); shadow about 2.6 r_s radius, spin dependent |
| Time unit | t_g = GM/c^3 = 4.93 microseconds x M/Msun |
| Inner-edge orbital time | about 90 t_g for a non-spinning hole, spin dependent |
| Apparent angular size | shadow / D. Only Sgr A* and M87* are resolvable; others are shown at a chosen viewing distance and the HUD says so |
| Disk temperature class | peak T scales as M^(-1/4) at fixed Eddington ratio: X-ray hot for stellar mass, UV for quasars; drives palette choice, with the visible-light caveat in the HUD |
| Disk structure | thin disk for luminous quasars and X-ray binaries in soft state; thick, hot, radiatively inefficient flow for Sgr A* and M87*; no luminous thin disk drawn for those |
| Camera framing | distance in r_s chosen from a monotonic function of log M inside a cinematic band, so the hole appears larger for more massive objects while staying inside render-safe limits; the band and function are documented and tested |
| Disk extent | from class model in r_s (inner bright region plotted to scale, outer extent marked as compressed for display) |
| Companion | X-ray binaries show donor star and stream when the record has them |
| Jets | only where the record says so; length compressed and labelled |

Physical gates:

- Tidal disruption of a Sun-like star is offered only for M below about 1e8 solar masses (tidal radius
  larger than the horizon). Heavier objects show a swallowed star with no flare, or are not offered.
- Merger and three-body scenes take their masses and separations from the record. Where the record has
  no separation, the HUD says "illustrative separation".

Open question: which objects form the golden-image set. Proposal: 12 representative objects spanning
stellar mass to 6.6e10 solar masses, reviewed side by side.

## 4. Scene to object tie

- Each scene class draws from objects of that class (merger from merging pairs, quasar from quasars,
  tidal from disruption events, single from isolated holes and X-ray binaries). Random scenes pick an
  object by seed, so every launch names the object it depicts.
- Three-body: the catalogue has no confirmed black-hole triple that has been resolved. The scene is
  labelled "illustrative triple" unless a real candidate is added with a source.
- `--preset` still pins an object. Presets without a verified record keep working and are labelled
  artistic.

## 5. HUD

Top-left (fixed): object name, class, mass with confidence tag, distance.
Top-left (rotating, 2 to 3 lines, about 8 to 10 s per set, short crossfade, order deterministic from
the object): spin and source; apparent size; inner-edge orbital time and light-crossing time; host
galaxy, redshift, discovery year; one type-specific measured quantity.
Bottom-right: clock block. Adds `sim t` (simulated time elapsed) and speed-up versus real time, in
auto-scaled units. Merger: time to merge from the real separation, with
t = 1.25 n^4 t_g for equal masses at separation n r_s (general mass ratio uses the standard
quadrupole formula). Three-body: simulated time and orbital period.
Continuously changing values never rotate. Reduced-motion option switches crossfade to an instant swap.

Check against the research: for supermassive pairs the countdown reads years to millions of years,
for stellar mass it reads seconds. This follows from the mass, not from a display choice.

## 6. About marquee

After the trivia facts, the object's "about" text scrolls once, right to left, in a band above the
facts line. Content is generated from the verified record: two or three sentences ending in source
tags. Speed about 12 to 15 characters per second. Option `about-marquee` (default on), a speed
multiplier, and static paging for reduced motion. Objects without an about text show none.

## 7. Data and tests

- New fields in the catalogue: `about`, `accuracy`, `confidence`, separation and mass ratio where
  known, accretion state, jet flag, host and discovery year. Generated from the research files.
- Tests: consistency of presets with research (mass, distance, spin); framing monotonic in log M
  within each class; gates (tidal below the mass limit); merge-time formula against known values;
  HUD text lines fit and carry a confidence tag; marquee scroll length and speed.
- Golden images for the representative set; performance must not regress (the baked-shader path
  applies unchanged).

## 8. Work breakdown

1. Research audit: reconcile preset values with research files, fix drift, source gaps listed
   (Hive, research lane, non-author review).
2. Scale model and gates (engine, tests).
3. Scene to object tie and object name in telemetry.
4. Rotating HUD block and simulated clock.
5. About marquee and `about` generation.
6. Golden images, review, release notes (features and fixes only).

Each step is its own branch off the package line with a structured non-author review.
