# GLSL to MSL translation coverage — fractasia
Tool: bh_glsl_to_msl.py (commit f61110ed). Missing worker tools: spirv-cross, xcrun.
| path | tool exit | MSL parses | glslangValidator on 450 output | first error line |
|---|---|---|---|---|
| vendor/fractasia/glsl/attractor.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/burning_ship.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/cellular.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/escape_time.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/ifs.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/julia.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/julia_glow.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/lsystem.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/lyapunov.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/mobius.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/multibrot.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/newton.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/orbit_trap.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/plasma.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/quaternion.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/ship_glow.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/fractasia/glsl/tricorn.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
Totals: ok 0, failed 17, not checked 17
Breakdown: tool failed 17, glslangValidator failed 0, glslangValidator passed 0, glslangValidator not run 17
Most common failure causes:
- ValueError: shader must start with a #version line (17, e.g. attractor.frag)
