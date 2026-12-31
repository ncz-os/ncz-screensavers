# Black-hole shader port

`blackhole_gles3` ports photon-path and disk logic from Adriwin06/black-hole
revision `b62f3cbd680b905e9fe4c36d6bdc0db423c6bb7c` (MIT). The exact upstream
license is in `blackhole-LICENSE.txt`.

The port retains the Schwarzschild Binet equation `u'' = -u + 1.5 u^2`,
leapfrog geodesic integration, disk-plane intersections, radial temperature,
Doppler brightening, and time-advected turbulence. It is rewritten as one
GLES 3.0 fullscreen shader. Launch randomization varies Schwarzschild scale,
disk temperature/density/rotation, inclination, orbit, optional jet, and
procedural stars; camera orbit and turbulence evolve continuously.

No upstream assets are included. The CC-BY-NC Milky Way texture named in
upstream `COPYRIGHT.md` is replaced by a procedural sky. The secondary
hydrogendeuteride implementation was inspected but no code was copied.

As of 2026-11-08, the single-hole tier retains the upstream Binet equation but
moves propagation to startup-generated double-precision forward/inverse
trajectory atlases (`src/bh_trajectory.h`). The shader uses static-observer
initialization, analytic plane-crossing angles, opaque disk intersections,
signed local Keplerian velocity and shared bolometric g^4 transport. The
Schwarzschild ISCO is 3 rs for all palette and spin-option values. Disk, shadow,
ring images and lensed sky use that one trajectory representation.

Deleted additions: analytic photon outline, synthetic far-disk ridge,
impact-space halo, Kerr capture outline/generator and duplicated higher-order
disk emission. Single-hole jets, torus, companion and volume extras are
excluded; optional other scenes retain explicitly approximate propagation.
The earlier leapfrog description above now applies only to legacy scene paths.
No new upstream assets or dependencies were introduced. Table limits, option
mappings and measured numerical errors are in `docs/BLACKHOLE-OPTIONS.md`.


PASS 2 adds our own seeded spectral sky cells along the atlas escape direction,
Schwarzschild Page–Thorne flux, anisotropic disk-noise coordinates, a closer
shader camera, and image-motion temporal filtering. The temperature expression
is derived from the published conservation integral, not copied from a shader.
The TAA implementation estimates image motion; it does not copy a projection
matrix implementation from either reference. The blackbody LUT was evaluated
but rejected; the analytic proxy remains.

Read-only visual references: Adriwin06/black-hole at the revision above,
`shaders/raytracer/physics/{accretion,background}.glsl` and the supplied upstream
frame; and steeltroops-ai/blackhole-simulation (MIT, Copyright 2026 Mayank),
`src/shaders/blackhole/chunks/background.ts`, `blackbody.ts`,
`src/shaders/postprocess/reprojection.glsl.ts` and README. The latter inspired
the two-tier spectral-star and variance-clipping requirements; no code or
assets from it are redistributed. Standard YCoCg and least-squares expressions
are implemented independently. See `docs/BLACKHOLE-PASS2-SPEC.md` for costs,
model limits and the measured lookup experiment.
