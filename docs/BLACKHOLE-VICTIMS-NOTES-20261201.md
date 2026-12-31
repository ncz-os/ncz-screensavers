# Black Hole: notes on the victims of the tidal disruption (2026-12-01)

What the tidal-disruption scene shows when a body is destroyed, what of it rests on published work, and what is design intent. Only the abstracts of the papers below were read for these notes; nothing here is a claim about their full text.

## Sources read (abstracts)

| paper | what its abstract supports |
|---|---|
| Faber, Rasio, Willems 2004, "Tidal Interactions and Disruptions of Giant Planets on Highly Eccentric Orbits", astro-ph/0407318 | SPH of giant planets near a star. Inside the Roche limit mass can be stripped; no case reached complete disruption. Nothing on streams, clumps or strength. |
| Guillochon, Ramirez-Ruiz, Lin 2010, "Consequences of the Ejection and Disruption of Giant Planets", arXiv:1012.2382 | 3D hydrodynamics over several orbits. Giant planets scattered to within about three tidal radii are destroyed or ejected. |
| Liu, Guillochon, Lin, Ramirez-Ruiz 2012, "On the Survivability and Metamorphism of Tidally Disrupted Giant Planets: the Role of Dense Cores", arXiv:1211.1971 | Core-and-envelope giant planets. A core above about 10 Earth masses keeps more envelope bound and the dense core keeps most of its mass: a core can survive. Fluid models. |
| Hayasaki, Bate, Loeb 2020, "Ionization and dissociation induced fragmentation of a tidally disrupted star into planets around a supermassive black hole", arXiv:2001.04172 | A star, not a planet, on a parabolic orbit round a 10^6 solar-mass black hole. The debris fragments into about 20 clumps of 0.1 to 12 Jupiter masses. Fluid gas only. |
| Loeb, MacLeod 2023, "Interstellar Meteors from Tidal Disruption of Rocky Planets on Eccentric Orbits Around M Dwarfs", arXiv:2310.09399 | Rocky planets sheared by a star (not a black hole) into bound and unbound debris tails; the outer layers leave fastest, so the layering is preserved in the debris. A gas-dynamics simulation, no material strength. |

Not found or not read: Mainetti et al. 2016 (the identifier tried was a different paper); the Sudarsky cloud-class papers; the HST albedo measurement of HD 189733b.

## What the scene does, and its standing

| behaviour in the scene | standing |
|---|---|
| A giant planet loses mass inside the Roche limit and can be destroyed | supported (Faber et al.; Guillochon et al.) |
| A gas giant leaves a small dense core behind for a while | supported for massive cores (Liu et al.); the scene shows it for every giant, which is a simplification |
| A disrupted star's debris gathers into clumps | supported for one case (Hayasaki et al.); the scene shows a star fraying into the stream, with no solid pieces |
| A rocky planet sheds its outer layers first, exposing mantle and core | consistent with the layering result of Loeb and MacLeod, which is for a stellar tidal field and a fluid model |
| A rocky planet BREAKS into jagged blocks while still compact, and each block is then drawn out into a streak | design intent. None of the papers above models a body with material strength in a black hole tidal field, and the fluid models say nothing about fracture. Do not present this as a simulated result. |
| A giant stretches into a smooth spindle, then comes apart into a fine spray of droplets | design intent for the look; the stretching and stripping are supported, the droplet field is art direction |
| Colours of the wake by victim: stars by blackbody temperature, planets by composition, whitening toward the hole | blackbody colours are physical; the planet tints and the heat ramp are art direction |
| Sizes | display scales in the order of the real radii, compressed so a white dwarf and a red giant both stay readable; not to scale |

## Display scale and timelines

Sizes are display scales relative to a Sun-like star (1.00), not radii: red dwarf 0.62, blue giant 1.55, red giant 2.10, white dwarf 0.34; gas giant 1.90, ice giant 1.60, rocky 1.15, ocean and lava 1.20, comet 0.60. The stars keep the order and rough ratios of their radii, compressed. The planets are drawn far larger than life against the stars (a real gas giant is a tenth of the Sun across) so that their breakup can be watched; this is a deliberate departure from scale.

Times are seconds relative to pericenter, at the default scene cycle. The deformation starts earlier than tides would start it, so the breakup can be watched; pericenter is at scene time 13.2 s.

| victim | sequence |
|---|---|
| rocky, lava, ocean, comet | fracture from -9 to -3.5 while compact; drawn out from -6 to +3.5; gone by +19. Up to 10 solid chunks with power-law sizes; the wake carries glowing fragments and grit |
| gas and ice giants | spindle stretch from -8 to +1.5; droplet field from about half stretch; a small dense core bared late; gone by +16. The wake is striped in the two band colours and has no knots |
| stars | stretch from -6 to +1.5, fraying into the stream; no solid pieces |

## Giant palettes

Each gas or ice giant takes a cloud class, a band count (8 to 20) and a band contrast from the seed.

| class | band colours in the scene | basis |
|---|---|---|
| gas I, ammonia clouds | cream and rust | Jupiter and Saturn as seen; class-level model |
| gas II, water clouds | white and pale grey | class-level model (high albedo); colours chosen by eye |
| gas III, cloudless | azure and deep cobalt | class-level model; the deep blue follows the reported HST albedo colour of HD 189733b (not read for these notes) |
| gas IV, alkali metals | charcoal and dark red | class-level model (very dark); colours chosen by eye |
| gas V, silicate clouds | glowing orange and magenta-red | class-level model (hot, self-luminous); colours chosen by eye |
| methane dwarf | tan and magenta | artistic, after the usual depiction of T dwarfs |
| ice: cyan, deep blue, green-teal, methane haze | four blue-green pairs | Uranus and Neptune as seen; the variants are artistic |

Not implemented: storm spots, rings, binary stars, the finer rocky sub-types, brown dwarfs and hot Jupiters as separate victims, deep against partial encounters.

Update 2026-12-22: `auto` draws the sun, red dwarf, blue giant or red giant. The other bodies are drawn by name or by `random`.
