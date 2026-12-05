# Black Hole punch list

Open work for the Black Hole saver, in priority order. Status as of 2026-11-20. Items 1 to 5 were set by the operator.

## 1. Fix startup time first (a real problem, not a feature)
- **Evidence:** on an NVIDIA machine (RTX 2060) the master build took 9.6 s to the first frame in one scenario, against 0.95 s on the installed build, and the binary scene produced no frame in 10 s on both builds. A rerun with a 40 s window did not reproduce the startup gap (first frame about 1 s on both builds), so treat it as an intermittent cost to confirm with the cache in place.
- **Fix:** cache compiled GPU programs with `glProgramBinary` on disk, keyed by driver and shader hash. After the first run the saver should start in under a second; it also helps the Mali boards.
- **Constraint (operator):** adaptive resolution scaling stays fully active as the fast safety net, because behaviour on other GPUs is unknown. Quality tiers are the slow layer on top. A per-renderer starting hint is saved but never clamps the scaler.
- **Status:** performance pass job in the queue (tiers, program cache, startup calibration, measurement matrix).

## 2. Kerr shadow and spin-dependent lensing
- **Why:** at high spin the shadow is visibly D-shaped and frame dragging shifts the photon ring. This is the largest remaining physics-visible gap.
- **Plan:** a baked Kerr geodesic atlas; builds on the supermassive-environment work.
- **Status:** queued behind the seasonal palettes in the feature sequence.

## 3. Named-object library with captions
- **What:** TON 618, Phoenix A, Sagittarius A*, M87*, Cygnus X-1 and the GW150914 merger, each with mass, spin and distance in a preset, plus a short caption (building on the existing cosmic-quotes mechanism). Every value is attributed to a primary source; uncertain values are ranges or marked as estimated.
- **Why:** makes the saver educational and fits the TON 618 and Phoenix A reference frames.
- **Status:** queued in the feature sequence.

## 4. Golden-image regression tests
- **What:** render each palette and scene on the software renderer and compare against stored reference frames within a tolerance.
- **Why:** many new palettes are coming (ember, frost, lilac and the seasonal set); today only code-level checks guard the look, which is how the face-on brightness imbalance slipped through.
- **Status:** job running.

## 5. Finish the fidelity gaps
- Per-spin exposure calibration, weighted by lensed area instead of hand-tuned.
- The e^-pi dimming of higher-order photon-ring images, which gives the EHT look.
- Track down the face-on left/right imbalance (1.59 measured against a target of about 1.0; the automatic disk tilt is now capped, so re-measure).
- **Status:** queued in the feature sequence.

## 6. Mass-dependent spaghettification and debris
- **Why:** tidal stress depends on black hole mass relative to the infalling body. Stellar-mass black holes shred bodies far outside the horizon with heavy debris; intermediate and smaller supermassive holes give the classic tidal-disruption stream and flare; above the Hills mass (about 1e8 solar masses for a Sun-like star) the body crosses the horizon nearly whole, with little stretching or debris.
- **Plan:** pure-C tidal model (tidal radius ratio, capped stretch factor, regime-based debris count, t^-5/3 flare envelope), `--tidal auto|off|strong` and `--debris-level`, honouring the performance tier cap.
- **Status:** queued in the feature sequence after the named-object library.

## 7. Accretion disk variety
- **Why:** the saver has the parts (flow geometry, thickness, structure, corona, torus) but most scenes share one disk look.
- **Plan:** seeded disk archetypes (thin, slim, thick torus, RIAF, truncated with inner gap, banded rings, warped, clumpy, fading outer disk) with new knobs for thickness, opacity, gaps, warp and clumps; defaults unchanged; archetype weighted by mass and object type, pinned for named objects.
- **Status:** queued in the feature sequence after the mass-dependent tidal work.

## 8. Represent the named objects correctly (TON 618, Phoenix A)
- **Why:** the two objects are measured by different indirect methods and sit in different environments, so they must not look like the same scene with a different mass.
- **TON 618** (hyperluminous quasar): a bright, thin, fast-rotating accretion disk with a broad-line region of fast-moving gas clouds (Doppler-shifted, blue on the approaching side and red on the receding side) and a dusty torus further out. Its mass (about 4.1 to 6.6 times 10 to the 10 solar masses depending on the method) comes from the line width of the gas plus a radius estimate, so captions say 'estimated' and name the method. Use the supermassive environment profile with the broad-line clouds and torus.
- **Phoenix A** (central black hole of the Phoenix cluster): not a classic unobstructed quasar disk. Show a dim, hot, radiatively inefficient flow, relativistic jets, and an enormous diffuse hot gas halo (X-ray colours) with dark cavities inflated by the jets and faint cooling filaments. Its mass (about 10 to the 11 solar masses) is an upper-bound style estimate from scaling relations, so the caption says 'upper estimate from scaling relations'.
- **Work items:** new cluster-halo environment (diffuse hot halo, jet cavities, filaments, bounded cost, honours the performance tier); Phoenix A preset using the riaf disk archetype plus the halo; TON 618 preset using the thin disk archetype, broad-line clouds and torus; captions that state the method and uncertainty range for every mass; every number attributed to a primary source in docs/BLACKHOLE-OBJECTS.md. A generated explainer is not a source: use the discovery and measurement papers.
- **Evidence gate:** a capture of each object on the GPU hosts, checked against a written description of what each should show; captions reviewed for uncertainty wording.
- **Status:** the named-object library job is delivered and held for re-cut after the palettes and Kerr merge; this item is added to that re-cut and to a new environment job.

## Nice to have
- Multi-monitor: a different seed or scene per output, plus ultrawide framing.
- Accessibility: a reduced-motion mode and colour-blind-safe palettes.
- Static wallpaper: render a still at 4K and set it as the wallpaper (the capture mode already exists).
- Thermal-aware frame rate: extend the T2 power cap idea to any hardware.
- Polarisation ticks: EHT-style, mostly for show.
- **Status:** all queued in the feature sequence after the items above.

## Already in flight (for context)
- Supermassive environment (dusty torus, line clouds, nuclear cluster) with the quasar camera up-vector fix.
- Spiral-arm galaxy backdrop, re-ported onto the supermassive work.
- New palettes: ember (warm hybrid), frost (cool hybrid) and the disk-streaks option, lilac, and the seasonal set with date windows.

## Deliberately not planned
Interactive camera control (a saver rarely needs it), sound, and Hawking-radiation effects (unobservable and misleading).
