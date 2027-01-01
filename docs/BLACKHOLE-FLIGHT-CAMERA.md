# Flight camera (PASS 4)

This is a powered cinematic camera, not an ephemeris replay or a certified
Schwarzschild geodesic solver. Numerical bounds and framebuffer evidence do
not measure beauty, fear, or the impression of flight. Judge the clips on the
Mali-G720 before accepting the new default.

## Inventory and reuse

The original director and probe remain in `src/blackhole_director.h`.
`bhp_solve_H` and `bhp_orbit_point` solve the hyperbolic Kepler equation and
rotate the orbital plane. Flight reuses those functions, `bhs_u` seed hashing,
and `bhd_ease`. The old probe's narrow framing and six-second black transition
remain accessible with `flyby=probe`; they are not used by the new camera.

The original zoom-whirl family survived in `blackhole.frag`, selected by
`u_camera_family < .5`, with `u_orbit_q`, `u_orbit_e`, and `u_periapsis`.
It remains accessible with `flightcam=off,flyby=legacy`. The new bound guiding
conic uses seeded angular/radial ratio q in [1.15,2.8]; neither implementation
is a validated timelike zoom-whirl geodesic. The historical trajectory-family
spec and per-launch capture report describe intent and older visual evidence,
not a numerical certification of the present orbit.

`tools/bh-templates/flight-plans.json` remains the catalogue source.
`tools/bh-flight/plans.py` compiles it into `src/blackhole_flight_plans.h` so the
saver needs neither a JSON parser nor a runtime file lookup. A test rejects a
stale generated header. The rotate tool now pins `flightplan` as well as its
existing options. `gen.py` and `bh-templates.json` continue to supply the ten
archetypes and palette combinations. No palette is reserved for flight.

## Options and precedence

`flightcam=on` is the default for single-hole classic/enhanced auto/director.
Explicit old flyby values keep selecting their old camera unless a flight plan
or shot is explicitly pinned. `flightcam=off` or `flightplan=off` selects the
unchanged legacy path. Other scene types keep their own cameras.

| Option | Default | Meaning / off switch |
|---|---|---|
| flightcam | on | off restores the old camera |
| flightplan | auto | auto, off, or a catalogue id; unknown ids fail |
| flight-shot | auto | auto, dread, edge, wall, look-up, plunge, reveal, flyby |
| orbit-e | 0 | 0 chooses catalogue/seed; positive overrides guiding eccentricity |
| periapsis | 0 | 0 chooses catalogue; positive overrides guiding periapsis in rs |
| flight-aberration | on | off bypasses the observer Lorentz transform |
| flight-dust | on | off removes all three particle slabs |
| auto-exposure | on | off restores manual exposure |
| flight-glare | 0.12 | 0 disables bright-source diffusion |
| anamorphic | 0.03 | 0 disables horizontal bright-source streaks |
| edge-ca | 0.35 | 0 disables subpixel edge colour separation |
| vignette | 0.12 | 0 disables edge attenuation |
| film-grain | 0.001 | 0 disables multiplicative grain |

`distance-min/max` bound the vehicle; the minimum is raised to 3.4 rs, and
max is raised to at least min+1. Explicit `lens` fixes the focal length.
`inclination` overrides the guiding encounter plane. `speed` still scales the
scene clock; flight comfort bounds use presentation seconds, including capture
(time/speed), so speed cannot multiply angular rates beyond their limits.
The movie generator uses speed=1. The legacy motion options remain unchanged.

## Model and units

Length is in Schwarzschild radii. The integrated state is spherical vehicle
position (r, azimuth, elevation), its three rates, yaw/pitch/roll and their
rates, vertical FOV and its rate, and exposure. Cartesian velocity is obtained
by differentiating the spherical position, including tangential terms.

Every 1/60 presentation second, a critically damped actuator computes
`v_goal = clamp(0.3*(goal-x), -vmax, vmax)`, then a braking envelope limits it
to `0.8*sqrt(2*amax*distance_to_bound)`. Acceleration is
`clamp(2*(v_goal-v), -amax, amax)`. Velocity is integrated, and position uses
the trapezoidal mean of old/new velocity. Neither position nor velocity is
reset at chapter boundaries. Render frame rate and supersample count cannot
change the fixed-step result. The sub-step sample is held until the next tick.

The flyby guide reuses `a=rp/(e-1)`, `M=e*sinh(H)-H`,
`x=a*(e-cosh(H))`, `y=a*sqrt(e*e-1)*sinh(H)` and the existing orbital rotation.
The bound guide uses `r=rp*(1+e)/(1+e*cos(chi))` and seeded precession ratio q.
Guidance is followed with bounded thrust and therefore does **not** reproduce
an exact unpowered conic. Other shots use radial targets and a capped
Kepler angular-momentum scaling `sqrt(0.5*rp*(1+e))/r²`, where GM=0.5 for
rs=c=1. Presentation time is deliberately slow; for observer rendering the
conversion is c=4 rs per presentation second. Measured beta stays below one.
This does not model proper time or spacecraft mass.

## Shot language and safe distances

The first shot is seeded. Auto never repeats the same shot consecutively;
edge and wall have additional selection weight. Dread lasts 100 s, reveal
85 s, dramatic shots 65 s, and mission passes 65/sqrt(plan speed) s.
Handoffs are continuous powered moves, not cuts or dissolves. There is no
fade through a wholly black frame. The plunge brakes above the floor and
transitions onward: the requested fade-to-black and exact free-fall speed
are **not implemented**.

| Shot | Start → action → end | Pinned distance range rs | Lens target |
|---|---|---|---|
| dread | 36 → minute-long inward approach → 6 | 6–36 | 30° |
| edge | 6 → low grazing pass → hold 4.2 | 4.2–6 | 80° |
| wall | 6 → sink just above disk plane → skim at 5 | 5–6 | 95° |
| look-up | 6 → descend under disk → upward-looking hold at 5.5 | 5.5–6 | 85° |
| plunge | 18 → radial closing move → brake at 3.4 | 3.4–18 | 95° |
| reveal | 20 → held wide angle → pull back to 36 | 20–36 | 38° |
| flyby | far → conic-guided approach → departure | mapped rp–48 target | 70° |

During auto handoffs each shot inherits the preceding state: its **actual**
distance may occupy the whole configured interval [3.4,48] before settling.
Explicit bounds override the table. The floor is above the Schwarzschild
ISCO (3 rs), well above the photon sphere (1.5 rs) and horizon (1 rs).
We deliberately do not lower it to 1.8 rs: PASS 1's tighter atlas error
certification remains unresolved. Existing finite-observer tetrad and shared
trajectory tables render the close shots; no synthetic ring is drawn.

## Comfort limits and composition

| State rate | Hard component bound | Acceleration bound |
|---|---:|---:|
| radial | 0.65 rs/s | 0.10 rs/s² |
| vehicle azimuth | 0.028 rad/s | 0.004 rad/s² |
| vehicle elevation | 0.012 rad/s | 0.003 rad/s² |
| gaze yaw | 0.045 rad/s | 0.012 rad/s² |
| gaze pitch | 0.025 rad/s | 0.006 rad/s² |
| bank | 0.015 rad/s | 0.006 rad/s² |
| vertical FOV | 0.5 degree/s | 0.12 degree/s² |

A conservative orientation-speed bound is hypot(.045,.025)+.015 = .06648
rad/s. The test also differentiates the world-space angular velocity vector and
checks a 0.03 rad/s² acceleration bound; the total rate gate is 0.067 rad/s.
Explicit framing offsets and the retained slow shader drift are additional
optical composition terms, not part of that rigid-orientation metric.
Roll stays within ±0.22 rad; FOV stays within 25–100 degrees.

Gaze tracks the moving target with inertia, a small turn lead, seeded slow
azimuth offset, upward/downward composition, and bank proportional to turning.
Edge/plunge suppress horizontal composition offsets. The flight branch bypasses
the shader's old forced size band, centre clamp, and position epicycle. The
low-frequency gaze motion retains anti-burn-in movement. No audio drives flight
exposure; audio/photosensitivity limits elsewhere remain unchanged.

## Observer, dust, and optics

For observer-frame sightline n and beta vector b, gamma=1/sqrt(1-b²):

`n_static = (n + (((gamma-1)*dot(b,n)/b²)-gamma)*b) / (gamma*(1-dot(b,n)))`

`D = 1/(gamma*(1-dot(b,n)))`.

The zero-speed limit is explicitly finite. This inverse aberration is applied
before tracing, in the static-observer tetrad. Sky bolometric brightness uses
D⁴. RGB colour shift is a modest channel power approximation, not a resampled
stellar spectrum. It is applied consistently to the critical-strip samples.

Three local hashed depth slabs supply sparse particles. Points are fixed in
world cells; camera motion produces parallax. Streak half-length is
`.035*min(speed,2)` rs, with zero intensity at rest and distance attenuation.
This is a bounded three-cell-per-ray approximation, not a general particle
simulation. Temporal popping and star readability still need maintainer review.

The iris uses a distance brightness proxy `clamp((r/18)^.8,.24,1.15)` with
`E_new=target+(E_old-target)*exp(-dt/tau)`: tau=1.5 s darkening, 7 s recovery.
It does not measure the disk's actual framebuffer luminance.
Optical diffusion uses 16 neighbouring bright-source texture taps; optional
horizontal streaks add eight, and edge chromatic separation uses two.
They run in one display-space pass after tone mapping, on screen and in
captures. No extra geodesic rays are traced. This is a small optical filter,
not a physical HDR lens PSF. Vignette and deterministic multiplicative grain
are applied to radiance; neither adds light to a black pixel.

For the no-post numeric shadow gate disable flight-dust, flight-glare,
anamorphic, edge-ca, vignette, film-grain, and auto-exposure. Existing raw
trajectory/framebuffer fixtures leave new uniforms at zero, bypassing them.
The legacy regression uses flightcam=off. Optical bloom may legitimately
spread foreground light into a black shadow in display output.

## Mission-inspired mapping: limitation is explicit

The supplied JSON has no eccentricities or state vectors, and mixes altitude
and centre-distance conventions. Exact real mission replay is therefore not
claimed. Existing catalogue values are preserved. The generated cinematic
scale is `rp=clamp(3.4*periapsis_body_radii,3.4,40)` rs; it is an artistic scale,
not equality between a planetary radius and a black-hole horizon.
Eccentricity is 0.8 for the bound guide (Sun Diver) and `1.2+.4*speed` otherwise.
These are **cinematic eccentricities**, not measured mission elements.

| Plan id | Name | What you see | Shape borrowed from | Guide e (artistic) | Mapped rp rs | Inclination ° | Speed |
|---|---|---|---|---:|---:|---:|---:|
| long-swing | Long Swing | A wide, nearly flat sweep that keeps its distance. | Voyager 2 at Jupiter | 1.700 | 27.098 | 9 | 1.25 |
| ring-crossing | Ring Crossing | A close pass, tilted across the disk. | Voyager 2 at Saturn | 1.640 | 5.712 | 22 | 1.1 |
| over-the-pole | Over the Pole | A steep climb high above the disk. | Voyager 2 at Uranus | 1.660 | 10.846 | 72 | 1.15 |
| deep-dive | Deep Dive | Fast and very close, on a steep tilt. | Voyager 2 at Neptune | 1.800 | 4.080 | 58 | 1.5 |
| grand-arrival | Grand Arrival | A broad, steady approach and departure. | Voyager 1 at Jupiter | 1.600 | 16.592 | 12 | 1.0 |
| high-pass | High Pass | A close pass that rises well above the disk. | Voyager 1 at Saturn | 1.680 | 7.004 | 34 | 1.2 |
| fast-and-far | Fast and Far | A quick flyby seen from a distance. | New Horizons at Pluto | 1.880 | 39.170 | 26 | 1.7 |
| slow-capture | Slow Capture | A slow, close orbit-like pass. | Cassini at Saturn | 1.520 | 4.522 | 16 | 0.8 |
| polar-skim | Polar Skim | Very close and nearly over the poles. | Juno at Jupiter | 1.960 | 3.600 | 84 | 1.9 |
| sun-diver | Sun Diver | A fast, flat looping run. | Parker Solar Probe at Sun | 0.800 | 29.784 | 6 | 2.2 |

The ids of earlier releases (for example `voyager2-neptune`) are still accepted in settings, presets and on the command line.

## Reproduction and hardware limits

`python3 tools/bh-flight/render.py` renders eleven clips from the production
binary: legacy orbit, three seeds, seven shots. Defaults: 24 fps, eight seconds,
640×360, TAA off, one sample. Use `--samples=3` for convergence work.
Every clip has numbered PNGs, a six-frame contact sheet, and (if ffmpeg is
installed) clip.mp4. Flight clips include motion.csv and bounds.txt. The
legacy clip currently lacks a CPU motion series.

`build/test_blackhole_flight` runs three six-hour seeded sequences and all ten
plans for 30 minutes each, plus all seven pinned shots for 200 seconds each. It checks finite state, determinism, C1 finite
differences, distance and rate bounds, analytic aberration, stationary streaks,
and exponential iris convergence. This is not a framebuffer test of all six
hours. Short clips reject black/empty frames and the capture path rejects
nonfinite radiance before PNG conversion.

Flight retains the critical-ray budget and lets the shared harness reduce
render scale first. Actual Mali-G720 1080p/30-fps throughput, energy use, live
TAA, and worst-case sustained critical-strip load are not certified here.
