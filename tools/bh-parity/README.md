# Black-hole visual comparison

From the repository root, after `meson setup build` and `meson compile -C build`:

```
python3 tools/bh-parity/render.py
python3 tools/bh-parity/gpu_eval.py
```

Requires Python 3, NumPy, Pillow and a surfaceless GLES 3 context. Outputs are
under `evidence/parity/`, deliberately uncommitted. `--reference` selects a
read-only reference PNG; `--out` selects an output directory. All renderer
arguments and software-renderer identity are recorded in per-frame logs.
`--flybys-only` is the registered Meson black-capture regression; it checks
all 13 supported values at t=0. `--skip-flybys` just rebuilds the nine-frame
comparison. `--samples=5` increases each capture to 25 linear-light samples.
Classic means style classic / palette stylized; the other two rows change
only the palette, leaving the camera and physical model fixed.

The sheet is for human judgement, with no cross-engine error metric. Numeric
thresholds apply to isolated NCZ fixtures and fixed-seed reproducibility;
NaN/Inf checks run on raw float radiance inside capture. The sparse-star floor
counts lit pixels, not catalogued unique stars (lensing can duplicate images).
See `docs/BLACKHOLE-PASS2-SPEC.md` for costs, physical conventions and limits.
The GPU experiment compares a 1024-knot colour LUT against the actual GLSL
analytic proxy. It also tests production TAA rejection and the thermal law.
