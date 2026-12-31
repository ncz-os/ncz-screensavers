# MSL translation coverage — hyprsaver
Tool: tools/bh_glsl_to_msl.py at commit f61110ed. Missing worker tools: spirv-cross, xcrun.

| path | tool exit | MSL parses | glslangValidator on 450 output | first error line |
| --- | --- | --- | --- | --- |
| vendor/hyprsaver/shaders/attitude.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/aurora.frag | 0 | not checked | fail | 'palette' : no matching overloaded function found |
| vendor/hyprsaver/shaders/bezier.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/blob.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/caustics.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/circuit.frag | 0 | not checked | fail | 'palette' : no matching overloaded function found |
| vendor/hyprsaver/shaders/clouds.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/donut.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/fireflies.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/flames.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/fractaltrap.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/geometry.frag | 0 | not checked | fail | 'u_zoom_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/gridwave.frag | 0 | not checked | fail | 'palette' : no matching overloaded function found |
| vendor/hyprsaver/shaders/hypercube.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/julia.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/kaleidoscope.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/lissajous.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/marble.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/matrix.frag | 0 | not checked | fail | 'u_ncz_audio_on' : undeclared identifier |
| vendor/hyprsaver/shaders/mobius.frag | 0 | not checked | fail | 'palette' : no matching overloaded function found |
| vendor/hyprsaver/shaders/oscilloscope.frag | 0 | not checked | fail | 'u_ncz_wave' : undeclared identifier |
| vendor/hyprsaver/shaders/planet.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/plasma.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/shipburn.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/snowfall.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/sonar.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/starfield.frag | 0 | not checked | fail | 'palette' : no matching overloaded function found |
| vendor/hyprsaver/shaders/stonks.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/temple.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/terminal.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/tesla.frag | 0 | not checked | fail | 'u_zoom_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/tunnel.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/voronoi.frag | 0 | not checked | fail | 'u_speed_scale' : undeclared identifier |
| vendor/hyprsaver/shaders/waterfall.frag | 0 | not checked | fail | 'palette' : no matching overloaded function found |
| vendor/hyprsaver/shaders/wormhole.frag | 0 | not checked | fail | 'palette' : no matching overloaded function found |
Totals: ok 0, failed 35, not checked 35
Breakdown: tool failed 0, glslangValidator failed 35, glslangValidator passed 0, glslangValidator not run 0
Most common failure causes:
- undeclared identifier: 28 (example: u_speed_scale)
- no matching overloaded function found: 7 (example: palette)
Note: vendor/hyprsaver/CHANGELOG.md says the host injects u_speed_scale and u_zoom_scale into every shader at runtime, so these shaders are not self-contained when compiled alone; glslangValidator failures that name those symbols are expected for that reason.
