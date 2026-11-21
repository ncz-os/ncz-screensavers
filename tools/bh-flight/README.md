# Flight evidence

Build `build/blackhole_gles3`, then run:

```
python3 tools/bh-flight/render.py --fps=24 --seconds=8 --size=640x360
```

This uses the production `--capture` path, TAA off, a fixed scene clock, and
separate processes for legacy orbit, three seeds, and each of seven shots.
It creates numbered PNG frames, a six-frame contact sheet, motion CSV and
bound summaries, and an MP4 when ffmpeg is installed. Motion CSV includes the
preroll from launch to the clip start. Legacy orbit has image evidence but
currently no CPU motion CSV; the tool explicitly records that limitation.
The default single sample is for clips, not a convergence assertion. Increase
`--samples` for still-image convergence. `--at=0` covers launch; a sparse
whole-shot sheet can use `--fps=.05 --seconds=120 --at=0` (six frames over 100 s).

`plans.py` rebuilds the C catalogue from the historical JSON. Its explicit
cinematic elements must not be presented as measured mission eccentricities.
See `docs/BLACKHOLE-FLIGHT-CAMERA.md` for physics scope, bounds, and opt-outs.
