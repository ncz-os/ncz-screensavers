# Audio reactivity: the shared layer

The audio/beat layer serves the whole engine: one shared bus, one set of
global controls, one place where a saver maps a signal onto a parameter.
The layer is inert by default: with `audio-reactive` at `off` every saver
renders exactly as it did before it was wired to the bus. Eight savers now opt
in - Black Hole, Fractasia, Neon Horizon, and the hyprsaver oscilloscope,
digitalrain, aurora, plasma and kaleidoscope - and the per-saver mapping table
below is the contract for what each one does when the layer is live.

## Global controls

| GSettings key | Values | Default |
|---|---|---|
| `audio-reactive` | `off`, `system`, `mic` | `off` |
| `audio-intensity` | 0.0 .. 1.0 | `0.5` |

`audio-reactive` is the single source setting: it selects where the beat
layer listens (`off` = nothing, `system` = the default output monitor, `mic`
= the default microphone). `audio-intensity` is the depth of every mapping:
0 is defined to be **identical to off**, and 1 is the full documented drive.

The depth is a separate key rather than a re-use of `dynamics-default`
because the two control different things: `dynamics-default` is how hard
magmasimplex's own beat adapter moves the lamp, and it is a per-saver look
knob. `audio-intensity` is the global ceiling on every audio-reactive
mapping, including magmasimplex's if it ever opts in, and it is the value the
photosensitivity floor is expressed against ("0 is off"). Folding them
together would make it impossible to keep a saver's look while lowering the
global brightness drive, and it would change magmasimplex's behaviour for
users who already set `dynamics-default`.

Nothing changes with default settings: `audio-reactive` is `off`, the layer
creates no engine, and magmasimplex keeps following `dynamics-default` exactly
as on the previous release.

## Enabling it

    gsettings set dev.ncz.screensaver audio-reactive system
    gsettings set dev.ncz.screensaver audio-intensity 0.7

From the harness, for a single saver:

    ./blackhole_gles3 --audio-reactive=system --audio-intensity=0.7

or with the environment variables the launcher sets:

    NCZ_AUDIO_REACTIVE=system NCZ_AUDIO_INTENSITY=0.7 ./blackhole_gles3

The launcher passes both keys to every saver as `NCZ_AUDIO_REACTIVE` and
`NCZ_AUDIO_INTENSITY`; `ncz-screensaver --status --json` reports both.

`mic` records the default microphone locally only. It is never sent
anywhere, and it is released when the screensaver stops. Every capture start
logs one line so the operator can see it.

## The bus

`src/ncz_audio_bus.c` / `.h` (see `docs/AUDIO-BUS.md`) publishes a plain
struct:

```
bass, mid, treble, onset_env   0..1 band energies and onset envelope
beat_phase                     0..1 virtual beat phase (wraps)
bpm                            tracked tempo
active                         nonzero while the source is live
```

The central photosensitivity limiter runs in the bus before any saver sees
the signals: every field is clamped into range, the tempo is capped at
180 BPM (3 Hz), and the rate limiter bounds how fast the drive can rise.
A build without `NCZ_AUDIO_CAPTURE`, or a host with no PipeWire, still has
the deterministic virtual beat, so previews and tests are reproducible.

## The layer

`src/ncz_audio_layer.c` owns the process-global state and hides the bus from
the savers:

| function | role |
|---|---|
| `ncz_audio_layer_configure(opts)` | resolve `audio-reactive` / `audio-intensity` from options then environment; start a source (or not) |
| `ncz_audio_layer_tick()` | advance the engine by the real elapsed time (rules below) |
| `ncz_audio_layer_signals()` | current limited signals, or NULL when off |
| `ncz_audio_layer_map(id, ...)` / `ncz_audio_map_value(...)` | one mapping, bounded to `[neutral, hi]` |
| `ncz_audio_layer_waveform(buf, n)` | mono waveform for a scope |
| `ncz_audio_layer_shutdown()` | stop the source and free it |

`src/gles3_harness.c` calls configure once at startup, tick once per frame,
and shutdown at exit. With `audio-reactive=off` (the default) the layer
creates no engine and no capture thread, and the per-frame hook is a single
flag test that returns immediately.

### The frame-time rule

The layer is clocked, not counted: each tick advances the engine by the real
time since the previous tick, read from `CLOCK_MONOTONIC`. The beat therefore
keeps its tempo at any refresh rate — 60, 120 and 144 Hz all advance the
engine by the same amount of time per second of wall time.

Two bounds only:

| case | advance |
|---|---|
| `dt <= 0` or below `NCZ_AUDIO_DT_MIN` (1 ms) — a coarse clock, two ticks in one loop | `NCZ_AUDIO_DT_MIN`, so the virtual clock never stalls at t=0 |
| `dt > NCZ_AUDIO_DT_MAX` (0.25 s) — a slow EGL init, a suspend, a debugger stop | `NCZ_AUDIO_DT_MAX`, so the engine does not jump |

Every real frame (down to a 240 Hz display) passes through unchanged. There
is no minimum of a whole frame: an earlier version floored every delta at
1/60 s, which made the beat run 2.4x too fast on a 144 Hz display.

For tests `ncz_audio_layer_tick_dt(dt)` takes the delta directly and
`ncz_audio_layer_set_test_clock(fn)` replaces the clock, so a refresh rate can be
simulated without sleeping; both are no-ops off / restored by shutdown.

Mappings live in `src/ncz_audio_map.c`. Every mapping is monotone from a
`neutral` value (audio off, silence, or intensity 0) to `hi` at full drive
and intensity 1, so a shader can write `mix(neutral, hi, s)` and never leave
the documented range. `tests/test_audio_map.c` enumerates the whole signal x
intensity space to prove it, and includes the 120 BPM motion gate: a
synthetic half-second of kicks moves every mapping, while the same mapping
is constant with the layer off.

## Uniforms for shader savers

A saver calls `ncz_audio_uniforms_upload(prog)` right after
`glUseProgram(prog)`. When its shader declares them it receives:

```glsl
uniform vec4  u_ncz_audio;       // (bass, mid, treble, onset_env), pre-scaled by audio-intensity
uniform vec2  u_ncz_beat;        // (beat_phase, bpm)
uniform int   u_ncz_audio_on;    // 1 while the layer reacts, else 0
uniform float u_ncz_wave[64];    // mono waveform, oscilloscope only
uniform vec4  u_ncz_audio_phase; // integrated audio phase, seconds:
                                 // (speed-bass, speed-bright, speed-env, elapsed)
```

Locations are looked up once per program and cached in a small fixed table;
when the table is full the oldest entry is evicted and re-labelled for the
new program, so an upload never uses another program's locations. A shader
that never references a name gets -1 and the upload for that name is
skipped, so only declared uniforms are set. The four band signals are
pre-multiplied by the global intensity, so `neutral + k*s` respects the
global control, and `u_ncz_audio_on` is 0 when the layer is off, so an
audio-off frame uploads nothing that reacts.

### Speed mappings advance a phase

A mapping that changes a *speed* must never be applied by multiplying
absolute time by its factor. Writing `iTime * factor` makes every change of
the factor move the picture by `(factor change) * elapsed time`, so at
`t = 1000 s` a single `1.0 -> 1.45` beat on neonhorizon's striped sun throws
it ~18 stripe periods in one frame, and the jumps grow for as long as the
saver runs (a photosensitivity problem, not just a cosmetic one).

The layer therefore *integrates* the extra time and hands it over as a time
offset. Once per frame, with the same clamped delta the bus gets
(`NCZ_AUDIO_DT_MIN`/`NCZ_AUDIO_DT_MAX`):

    phase = INT (factor(t) - 1) dt

and a saver animates at `master_time + phase`. With the layer off, at
intensity 0, or in a saver that did not opt in, `phase` stays exactly `0.0`,
and `x + 0.0 == x`, so the default frame is bit-identical to the pre-audio
one. The phase never exceeds `(hi - 1) * elapsed`, so no frame can move the
picture faster than the mapping's own upper bound.

| saver | mapping | factor | slot | how it is applied |
|---|---|---|---|---|
| `xshadertoy_neonhorizon_gles3` | bass (neon-pulse) | 1 + 0.45*bass | `phase.x` | `iTime + phase.x*aon` in the sun bands and the grid scroll |
| `hyprsaver_digitalrain_gles3` | bass (rain-speed) | 1 + 0.80*bass | `phase.y` | `u_time + phase.y*aon` before `u_speed_scale` |
| `fractasia_gles3` | 0.5*mid + 0.5*treble (fract-speed) | 1 + 0.25*s | `phase.z` | added to the `u_time` the driver uploads; `u_speed` stays the master value |

`phase.w` is the plain integral of `dt` while the layer reacts. Brightness,
amplitude and zoom mappings are unaffected: they scale a value, they do not
move a clock. `tests/test_audio_phase.c` drives the layer for ten simulated
minutes at 60 Hz and at 144 Hz and checks, frame by frame, that every speed
slot is monotone, bounded by its own `(hi - 1) * dt`, and keeps the effective
animation time inside `[dt, hi*dt]` -- and that the removed product form
violates that bound at `t = 600 s`.

## Tests

- `tests/test_audio_map.c` (`audio-map`): bounds over the whole signal x
  intensity space, neutral at intensity 0 and with the layer off,
  monotonicity, and the 120 BPM motion gate.
- `tests/test_audio_layer.c` (`audio-layer`): `audio-reactive=off` creates no
  engine and no capture and the snapshot is neutral; intensity 0 equals off;
  `system` without capture falls back quietly (one log line) and follows the
  virtual beat; the option names, defaults, ranges and choices agree across
  the GSettings schema, the harness options and the launcher.
- `tests/test_audio_uniforms.c` (`audio-uniforms`): the per-program location
  cache, including overflow, never routes an upload to another program.
- `tests/test_audio_neutral.c` (`audio-neutral`): the audio-off proof per
  saver. Through the same `ncz_audio_map_value()` path the savers use, with
  the layer driven by a simulated 60 Hz clock, every mapped factor is exactly
  its neutral value with `audio-reactive=off`, and with `system` or `mic` at
  intensity 0; at full depth it leaves neutral and stays inside its bound. The
  same test reads the shaders and drivers from the source tree and fails an
  audio term that is applied without `u_ncz_audio_on`, or a driver that
  reaches the bus outside the mapping.
- `tools/tests/test_audio_options.py` (`audio-options`): the catalog `audio`
  column, the GSettings keys, the launcher defaults and the harness option
  names, and the audio=1 set against the meson lists.

## Savers

Eight savers consume the layer:

| group | saver | how it reacts |
|---|---|---|
| in-house | `blackhole_gles3` | disk and glow exposure, jet envelope (`src/gles3_blackhole.c`) |
| in-house | `fractasia_gles3` | palette pulse, zoom breathing (`src/fractasia/gles3_fractasia.c`) |
| xshadertoy | `xshadertoy_neonhorizon_gles3` | sun/grid pulse, zoom breathing, iChannel0 audio texture |
| hyprsaver | `hyprsaver_oscilloscope_gles3` | trace amplitude, real waveform on channel 3 |
| hyprsaver | `hyprsaver_digitalrain_gles3` | stream speed and head brightness |
| hyprsaver | `hyprsaver_aurora_gles3` | band intensity |
| hyprsaver | `hyprsaver_plasma_gles3` | brightness |
| hyprsaver | `hyprsaver_kaleidoscope_gles3` | warp magnitude |

Every other saver, including magmasimplex (which has its own beat engine),
is untouched and never creates a bus.

### One engine per process

A capture child captures for the whole process, so a process must run at
most one beat engine with a real source. Two independent buses fed by system
or mic would start two `parec`/`pw-record` children for the same sound and
drive two different beat timelines from them.

The layer therefore creates a bus **only for a saver that opts in**, and a
saver with its own beat engine never opts in. A binary that does not opt in
runs exactly as before: the layer is inert for it whatever `audio-reactive`
says. `audio-reactive=off` (the default) also creates nothing, opted in or
not.

### How a saver opts in

Define the weak hook in the saver's GLES3 source and add the capture flags:

```c
/* In the saver's own .c file (not in any header): */
int ncz_hack_audio_optin(void) { return 1; }
```

```meson
c_args: gles3_native_c_args + [
    '-DHACK_TABLE=myhack_xscreensaver_function_table',
] + ncz_audio_capture_c_args,
```

`ncz_hack_audio_optin()` is declared weak in `src/ncz_harness_cfg.h`; the
harness calls it once, before any EGL work, and passes the result to
`ncz_audio_layer_configure_optin(opts, opt_in)`. A binary that does not
define it resolves to NULL and never gets a bus. The old one-argument
`ncz_audio_layer_configure(opts)` still exists and means "no opt-in".

A saver that drives the layer from its own frame loop calls
`ncz_audio_layer_set_owned(1)` after its opted-in configure, so the harness
does not advance the same bus a second time per frame.

A driver shared by many binaries (the hyprsaver and xshadertoy drivers build
one executable per hack) cannot define the hook per hack, so it reads a
per-executable define instead:

```c
#ifdef NCZ_AUDIO_OPTIN
int ncz_hack_audio_optin(void) { return 1; }
#endif
```

and `meson.build` adds `-DNCZ_AUDIO_OPTIN=1` plus `ncz_audio_capture_c_args`
only for the hacks in the `hyprsaver_audio_hacks` / `xshadertoy_audio_hacks`
lists. The xshadertoy audio hacks also get `-DNCZ_AUDIO_CHANNEL`, which binds
the 512x2 audio texture to iChannel0. Both lists are the source of the
catalog's `audio` column.

Rules:

- Opt in only if the saver has no beat engine of its own. magmasimplex does
  (`src/magmasimplex_beat.c`, fed by its per-saver `audio` option), so it
  must not define the hook; its bus and capture are its own, unchanged.
- Add `ncz_audio_capture_c_args` to the executable's `c_args`, or system/mic
  gives that saver only the virtual beat: `src/ncz_audio_bus.c` is linked
  into every GLES3 saver, but capture is compiled only with
  `-DNCZ_AUDIO_CAPTURE`, which the `magma-audio` build option controls. The
  variable is `[]` when that option is off, so the saver still builds and
  runs on the virtual beat.
- Do not add the bus or the capture flag to a saver that has not opted in:
  an unopted saver would pay for a bus it never reads.

### Which binaries can capture

| binary | bus | capture (`magma-audio=true`) |
|---|---|---|
| `magmasimplex_gles3` | its own (`src/magmasimplex_beat.c`) | yes, always was |
| any other saver today | none | n/a — nothing to feed |
| a saver that opts in | the layer's | yes, with `ncz_audio_capture_c_args` |
| any saver, `magma-audio=false` | none / virtual beat only | no |
| anything, `audio-reactive=off` | none | no |

Wiring the remaining savers — the hook, the mapping, and the capture flag —
is a separate change.

## Per-saver mapping (documented bounds)

Mappings live in `src/ncz_audio_map.c`; each is monotone from `neutral`
(the layer off, silence, or intensity 0) to `hi` at full drive and intensity
1, so the value is always inside `[neutral, hi]`. The property test
`tests/test_audio_map.c` enumerates the whole signal/intensity space, and
`tests/test_audio_neutral.c` checks the neutral end per saver.

| saver | input blend | output uniform | neutral | hi |
|---|---|---|---|---|
| `blackhole_gles3` | 0.5*onset + 0.5*bass | `u_exposure` (disk + glow) | 1.00 | 1.45 |
| `blackhole_gles3` | onset_env | `u_jet_duty` (jet envelope) | 1.00 | 1.60 |
| `fractasia_gles3` | bass | `u_exposure` (palette pulse) | 1.00 | 1.35 |
| `fractasia_gles3` | 0.5*mid + 0.5*treble | speed (zoom breathing, integrated) | 1.00 | 1.25 |
| `xshadertoy_neonhorizon_gles3` | bass | sun/grid pulse rate (integrated) | 1.00 | 1.45 |
| `xshadertoy_neonhorizon_gles3` | onset_env | camera zoom breathing | 1.00 | 1.12 |
| `hyprsaver_oscilloscope_gles3` | 0.5*onset + 0.5*bass | trace amplitude; real waveform on ch3 | 1.00 | 1.60 |
| `hyprsaver_digitalrain_gles3` | bass | stream speed (integrated) | 1.00 | 1.80 |
| `hyprsaver_digitalrain_gles3` | 0.5*bass + 0.5*onset | head brightness | 1.00 | 1.50 |
| `hyprsaver_aurora_gles3` | 0.5*treble + 0.5*bass | band intensity | 1.00 | 1.50 |
| `hyprsaver_plasma_gles3` | bass | brightness | 1.00 | 1.45 |
| `hyprsaver_kaleidoscope_gles3` | onset_env | warp magnitude | 1.00 | 1.70 |

The in-house savers apply the factor on the CPU, by scaling the uniform they
already set (`u_exposure`, `u_jet_duty`), so a fragment shader can be
untouched. Speed mappings are the exception: `factor` is not a scale on any
uniform, it is a *rate*, so it goes through the integrated phase above
(`u_speed` and `iTime` keep their master values). The vendored shaders apply
their mappings themselves and mix every audio term in under `u_ncz_audio_on`:
at 0 the expression is the pre-audio one exactly.

Vendored shader files are MIT (blackhole, hyprsaver) or original work
(neonhorizon, fractasia); none forbids modification.
