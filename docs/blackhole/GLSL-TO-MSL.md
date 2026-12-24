# GLSL ES to Vulkan GLSL 450 / MSL conversion (bh_glsl_to_msl)

`tools/bh_glsl_to_msl.py` converts the fully assembled fragment (and vertex)
shader source the engine hands to `glShaderSource` into Vulkan-style GLSL 450,
then optionally compiles it to SPIR-V and converts that to MSL.

The engine keeps its behaviour unchanged: the converter is a build-time tool.
The engine gained one diagnostic hook, `--dump-shaders`, which writes every
assembled source exactly as passed to `glShaderSource` into the directory in
`NCZ_BH_DUMP_SHADERS` (default `shaders-dump`). It is off by default. Each
dump is named `<stage>-<scene>-<n>.glsl` (for example `frag-0-0.glsl`,
`vert-0-0.glsl`), every missing level of the directory is created (so a
nested path such as `build/shaders-dump` works, not only a top-level one),
and the per-stage counter `n` keeps repeated dumps of the same stage and
scene (the sprite shader and the main shader in `load()`) from overwriting
each other.

## What the transform does

1. Injects the engine's `#define` set after the `#version` line and resolves
   `#if`/`#ifdef`/`#ifndef`/`#elif`/`#else`/`#endif` against it, so the
   converted source is one scene specialization, exactly like the driver sees.
   Comments are stripped before this step, so a trailing comment on a
   directive line cannot corrupt its evaluation and a directive written inside
   a `/* ... */` block is never read as live. `#define`/`#undef` directives
   join the define table in source order as the walk reaches them, so a later
   `#if` sees a top-level define and an inner `#ifndef X / #define X` still
   evaluates its own default.
2. Packs every loose non-sampler uniform into one `std140` uniform block
   (`BHUniforms`, set 0, binding 100 + sampler count). References are rewritten
   to `u_bh.<name>`. Array elements are spaced by the element's size rounded
   up to a multiple of its base alignment, so a `vec3` array strides 16 and a
   `mat3` array strides 48.
3. Gives each sampler an explicit `set`/`binding` and keeps it a loose uniform
   (Vulkan does not allow samplers in uniform buffers).
4. Adds `layout(location)` to every input and output, with a separate counter
   per direction so vertex outputs do not land on fragment inputs' locations.
5. Strips `precision` qualifiers from every position - statements, uniform and
   in/out declarations, locals, function parameters, return types and struct
   members (desktop 450 has one precision).

Two JSON maps are written next to the converted shader:

- `<stem>.uniforms.json`: block name, set, binding, total size in bytes, and
  per member `offset`, `type`, `array_size`.
- `<stem>.samplers.json`: set and the `name -> binding` map.

## Usage

```
python3 tools/bh_glsl_to_msl.py \
    --frag build/shaders-dump/frag-0-0.glsl \
    --defines BH_SCENE=0 BH_LIGHT=0 BH_KERR=1 \
    --stage frag --to-msl --out-dir build/msl
```

The stage follows the source that was given, so `--vert foo.vert` works
without also passing `--stage vert`; an explicit `--stage` wins, and a
`--stage` that contradicts the source given is an error rather than a silent
guess.

`--to-msl` compiles with `glslangValidator` to SPIR-V and runs
`spirv-cross --msl`. The MSL is checked with `xcrun metal` only when a Metal
toolchain exists; on Linux the check is skipped with a clear message.

## Which constructs in blackhole.frag fail, and the fix

The conversion of the real assembled shaders was verified for the single,
binary, TDE and Kerr-enabled variants (see
`tools/tests/test_bh_glsl_to_msl.py`). Constructs that needed attention:

- `texelFetch` on `sampler2DArray` (the trajectory and Kerr atlases): SPIR-V
  and MSL support it natively; no rewrite needed. The only issue was the
  `highp` qualifier on the sampler declaration, which the precision strip
  removes.
- `samplerCube` (`u_sky_tex`): `texture()` on a cube map converts directly to
  a `texturecube` sample in MSL. No rewrite needed.
- `sampler3D` (`u_body_vol`, TDE solid bodies): `textureLod` on a 3D texture
  converts to a `texture3d` sample with `level(0)`. Verified in the TDE
  variant; no rewrite needed.
- Derivatives (`fwidth`, `dFdx`, `dFdy` in the sky and disk paths): desktop
  450 allows them in fragment shaders without extension; they convert to
  `fwidth`/`dfx`/`dfy` in MSL. No rewrite needed.
- `out`/`inout` function parameters (`flightAberration`, `tdeFragment`,
  `traceMulti`, ...): plain GLSL, unchanged by the transform; spirv-cross
  emits them as MSL `thread` references. No rewrite needed.
- Arrays of `vec4` (`u_palette_data[18]`, `u_holes[3]`, `u_shear_phase[16]`):
  the std140 packer lays them out with the correct 16-byte stride and the
  block member map reports the array size. The packer supports plain scalar
  and vector (and matrix) uniform arrays; uniform *struct* types are not
  supported and are reported as an error rather than silently mangled. An
  array element's stride is the element's size rounded up to a multiple of its
  base alignment, so a `mat2`/`mat3`/`mat4` array strides 32/48/64 rather than
  the 16 a rounded-up *alignment* would give. The unit tests assert the
  offsets of a `float` and a `vec4[3]`, the std140 `vec3` size (12 bytes, so a
  following scalar packs at +12) and a `mat3[2]` array (stride 48, following
  scalar at +96).
- The one real failure found during development: the transform's own
  preprocessor had to handle `#if expr` chains with `!` and `&&` (for example
  `#if BH_SCENE==3 && !BH_LITE`), because a mis-evaluated chain either kept a
  branch the driver drops or dropped one it keeps. Fixed by evaluating the
  chain against the define table with undefined symbols as 0, and by keeping
  `!=` intact (the standalone-`=` rewrite must not corrupt it into ` not =`).
  `#define`/`#undef` directives inside a taken branch also join the table, so
  the shader's own `#ifndef` defaults and derived defines are visible to
  later `#ifdef`/`#if` checks.

## Tests

```
python3 -m pytest tools/tests/test_bh_glsl_to_msl.py -q
```

Unit tests run the transform on small shaders - including a matrix uniform
array, a false `#if` with a trailing comment, a directive inside a block
comment, a top-level `#define`/`#undef` seen by a later `#if`, precision
qualifiers on locals and parameters, a vertex shader, and the CLI's stage
inference. The integration test covers single, binary, TDE, Kerr and all
four primary galaxy-zoom combinations from `tools/bh_zoom_variants.py`.
It checks that `BH_ZOOM_BAKED_NOISE` removes the `u_noise_on` uniform and
`BH_ZOOM_NO_JET` removes the outflow call. Both flags are presence tests,
so omit each inactive flag. The test converts each variant through SPIR-V
when glslangValidator is installed, and through MSL when
spirv-cross is installed. glslang/spirv-tools/spirv-cross come from the
distro; when they are absent the integration tests skip with a clear message.
The engine's `--dump-shaders` directory creation is covered by
`tests/test_blackhole_bake_paths.py`.
