# MSL translation coverage: magmasimplex
Tool: tools/bh_glsl_to_msl.py (commit f61110ed); missing worker tools: spirv-cross, xcrun

| path | tool exit | MSL parses | glslangValidator on 450 output | first error line |
| --- | --- | --- | --- | --- |
| vendor/magmasimplex/goo.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/magmasimplex.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/render.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim3d_advect_h.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim3d_advect_p.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim3d_advect_t.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim3d_advect_v.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim3d_atlas.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim3d_buoyancy.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim3d_heat.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim3d_init_seed.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim3d_phase.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim3d_project.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim_advect_h.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim_advect_p.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim_advect_t.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim_advect_v.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim_buoyancy.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim_heat.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim_init_seed.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim_phase.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim_project.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/magmasimplex/sim_zero.frag | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
Totals: ok 0, failed 23, not checked 23
Breakdown: tool failed 23, glslangValidator failed 0, glslangValidator passed 0, glslangValidator not run 23
Most common failure causes:
- ValueError: shader must start with a #version line (23, e.g. vendor/magmasimplex/goo.frag)
