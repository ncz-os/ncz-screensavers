# Shader cross-compile gate (F2)

Black Hole assembles its GLSL ES 300 sources at runtime per scene and option
set.  On macOS App Store and on iOS the renderer is Metal, so the assembled
ES 300 sources must survive a GLSL -> SPIR-V -> MSL translation on every
variant that ships.

This directory holds the gate that proves that:

| file | purpose |
|---|---|
| `xc_gate.py` | enumerates the variant space, dumps every assembled stage through the engine's own dump path, cross-compiles each distinct stage to SPIR-V then to MSL for macOS and iOS, writes the reports, fails on any untranslatable variant. |
| `allowlist.json` | reviewed allowlist of tolerated translation failures, each with a reason.  Empty by default. |
| `report.md` | human summary table produced by a real run. |
| `report.json` | machine-readable record produced by the same run. |

## Pipeline

For each variant in the shipped option space the gate runs the engine headless
(`NCZ_HARNESS_HEADLESS`, `--capture`, no compositor) with
`NCZ_BH_DUMP_SHADERS=<dir>` so the engine writes each assembled stage exactly
as it hands it to `glShaderSource`.  Then for each dumped stage:

1. `glslangValidator -V --target-env vulkan1.3 -R --aml --amb
   --auto-sampled-textures --glsl-version 310es -S <stage>` -> SPIR-V
2. `spirv-cross <spv> --msl --msl-version 2.4`   -> MSL for macOS
3. `spirv-cross <spv> --msl-ios --msl-version 2.4` -> MSL for iOS

### Vulkan semantics, not OpenGL

SPIR-V for the Metal port is Vulkan SPIR-V: it carries explicit descriptor
bindings and locations, which is what `spirv-cross` translates to MSL.  The
gate therefore uses `-V` (Vulkan SPIR-V) and `--target-env vulkan1.3`; it
does **not** use `-G` (OpenGL SPIR-V).  The ES 300 sources leave construct
details implicit, so glslang needs the flags that map them the way a real
port would:

- `--aml` / `--auto-map-locations` and `--amb` / `--auto-map-bindings`:
  assign input/output locations and uniform bindings automatically.  The
  shipped ES 300 sources declare neither explicitly, and glslang's
  Vulkan/SPIR-V front end otherwise requires `layout(location=N)` and
  `layout(binding=X)`.  This is a front-end configuration requirement, not a
  shader defect.
- `--auto-sampled-textures`: the shaders declare bare `uniform sampler2D`
  (default-block opaque uniforms); this converts them to sampled textures for
  SPIR-V.
- `-R` (relaxed Vulkan rules): the shaders use default-block non-opaque
  uniforms (`uniform float u_scale;` etc. outside a block) and
  `gl_VertexID`; `-R` allows those under Vulkan semantics.

`--target-env opengl` with `-G` cannot work: glslang then requires
`layout(location=L)` on default-block uniform variables and still rejects
ES 300 for SPIR-V, so Vulkan semantics are the path that matches how a real
Metal port would consume SPIR-V.

### `#version 300 es`

The engine emits `#version 300 es`; glslang's SPIR-V front end rejects that
outright:

    ERROR: #version: ES shaders for SPIR-V require version 310 or higher

No flag combination lets glslang emit SPIR-V from a `#version 300 es`
source: `--glsl-version 300es` reproduces the error, and `--target-env
opengl`/`-G` reproduces it too.  The gate passes `--glsl-version 310es`,
which **overrides the parsed version in place**; the dumped source file is
never modified and stays byte-identical to what the engine hands
`glShaderSource`.  This is a glslang engine constraint, not a shader defect.

The MSL is **not** compiled to metallib here: there is no `xcrun metal` on
Linux.  The orchestrator runs that step on a Mac.  This gate stops at
translation and records the MSL size per stage.

`screen-role/data` is a **non-shader variant**: the data role builds no scene
shaders at all (it draws a CPU panel; see `bh_data_role` / `init_data_role` in
`src/gles3_blackhole.c`).  The gate records it as `N/A`, not as a failure.

## Stage identity and de-duplication

The engine's dump name (`frag-0-0.glsl`, `vert-0-2.glsl`) is only unique
within one variant: two variants can both dump `frag-0-0.glsl`.  The gate
gives every dumped stage a globally unique id `<variant>#<stage-file>`
(e.g. `scene/merger#frag-0-0.glsl`), and de-duplicates identical sources by
content hash: the same bytes are translated once and every row that maps to
it carries the shared result (with a `dedup_of` reference).  `report.json`
records the distinct source count alongside the stage row count, and every
count is computed from the same rows that are written out.

## Variant space

All enumerable values are read from the shipped binary's `--help`, so the
gate tracks the real option space:

- scenes: `--scene=single,binary,merger,tidal-disruption,galaxy-zoom,three-body,quasar,pulsar,magnetar,random`
- palettes: `--palette=<24 named palettes>`
- quality: `--quality=auto,low,medium,high,ultra`
- data role: `--screen-role=scene,data`
- flows: `--flow=disk,torus,riaf,spherical`
- styles: `--style=classic,enhanced`
- noise mode: `--disk-noise-mode=single,dual`

`classics_shader` and `xshadertoy` programmes are **excluded**: they are
separate binaries (`classics_*`, `xshadertoy_*`), not assembled by
`gles3_blackhole`, so they are not part of the Black Hole binary's runtime
GLSL variant space.  The exclusion is recorded in `report.json`.

## Running

```sh
meson test -C build shader-xc            # via the meson test wired below
meson test -C build shader-xc-gate       # the stub-tool behaviour tests
python3 tools/shader-xc/xc_gate.py --selftest   # pure-policy checks, no tools needed
python3 tools/shader-xc/xc_gate.py       # directly
```

Environment:

- `MESON_BUILD_DIR` — build dir holding `blackhole_gles3` (defaults to
  `build-xc/` or `build/` under the repo root).

Generated files (GLSL dumps, SPIR-V, MSL, capture PNG) go to a fresh temp
directory created by the gate.  Nothing generated is written into the source
tree.

## Missing tools

The gate skips with exit code 77 (meson SKIP) when `glslangValidator` or
`spirv-cross` is absent, and names the missing package:

- Debian/Ubuntu: `glslang-tools` `spirv-cross`
- Fedora: `glslang` `spirv-cross`

## Failure policy

A translation failure fails the run (nonzero, usually exit 1) unless
`allowlist.json` has an entry naming the **exact** variant, stage and
category, with a `reason`.  Wildcard entries (`*`, `?` in variant or stage)
are rejected before any translation runs, and that rejection is itself a
failure (exit 1).  The category in the allowlist is the short key before
` ->` in the report's failure category.  Each failure also carries the real
first log line and a short verbatim excerpt (`log`, `excerpt`) in
`report.json`; do not add an entry until you have read that line and the
construct it names.

Do not add an entry until you have read the construct that caused the
failure; record the category (e.g. `gl_VertexID` use, precision qualifiers,
loops, dynamic indexing) and a suggested fix.

## This job

F2 is a gate only: no shader code was changed.  The current run translates
every enumerated variant on both MSL targets; `allowlist.json` is empty.
