# Black-hole template library

The engine exposes **57 options** (see `engine-options.txt`). Random rolls explore
that space badly — a roll can put a thick torus edge-on with no beaming and no
jet, which reads as a smudge. A *template* here is a hand-designed **archetype**
(a coherent group of geometry, flow, beaming and camera) crossed with a colour
model and a seeded jitter, so every entry is a look someone would ship.

## What is here

| file | what it does |
|---|---|
| `gen.py` | generates the library: `--count N` (any number), `--seed S` (reproducible), `--archetypes interstellar,blazar,...` |
| `bh-templates.json` | the seed set: **100 templates** = 10 archetypes × 10 palettes |
| `render.sh` | renders one still per template through the installed engine (`render.sh <json> <outdir> [ids...]`) — 480×270, 140 steps, ~1 s each |
| `apply.sh` | makes a template the live look: `apply.sh bh-templates.json t0042` → writes every option into `dev.ncz.screensaver hack-options` and restarts the saver |
| `engine-options.txt` | the engine's own `--help`, i.e. the full variable surface |

## Archetypes

`interstellar` (near edge-on, strong beaming, thin bright disc) · `faceon` ·
`blazar` (jet-dominated) · `tde` (star consumer) · `binary` · `merger` ·
`threebody` · `galaxy` (zoom-out over a spiral) · `riaf` (dim, thick, hot inner
flow) · `torus` (dusty torus, plunging camera).

Each archetype samples its ranges per template, so the ten entries that share an
archetype differ in spin, temperature, inclination, turbulence and turbulence
scale, ring weight and camera speed — they are variations of a look, not copies.

## The space is much bigger than 100

`gen.py --count 400` produces 400; different `--seed` gives a different library;
`--archetypes` restricts the mix. 10 archetypes × 10 palettes × continuous ranges
(spin 0–1, inclination 0–90, temperature 2500–11000 K, turbulence, beaming,
jet length/opening/duty, disc outer 24–48, …) is effectively unbounded.

## Previewing

```
bash render.sh bh-templates.json /tmp/tpl              # all
bash render.sh bh-templates.json /tmp/tpl t0001 t0042  # two
```
Then tile the PNGs into a contact sheet (the 100-entry grid is in
`../bh-evidence/templates-grid.png`).

## Shortlist (matched to real reference frames)

`shortlist.json` ranks the library against the MiniMax-H3 reference video
(`bh-evidence/h3/h3-sheet.png`: near edge-on disc, strong beaming, thin photon
ring on a black shadow, no jets, warm/neutral colour, modest nebula, crisp
sparse stars). The top 12, by score:

| id | template | score |
|---|---|---|
| t0011 | interstellar-kipthorne | 11.85 |
| t0061 | interstellar-eht | 11.81 |
| t0021 | interstellar-faithful | 11.33 |
| t0030 | torus-faithful | 10.60 |
| t0001 | interstellar-stylized | 10.47 |
| t0041 | interstellar-slingshot | 10.26 |
| t0091 | interstellar-cygnus | 9.91 |
| t0029 | riaf-faithful | 9.88 |
| t0051 | interstellar-whitehole | 9.80 |
| t0020 | torus-kipthorne | 9.57 |
| t0015 | binary-kipthorne | 9.51 |
| t0081 | interstellar-synthwave | 9.50 |

Render: `bh-evidence/shortlist-sheet.png`.
