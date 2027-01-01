# GLSL to MSL translation coverage: xshadertoy
Tool: tools/bh_glsl_to_msl.py (commit f61110ed); missing worker tools: spirv-cross, xcrun

| path | tool exit | MSL parses | glslangValidator on 450 output | first error line |
| --- | --- | --- | --- | --- |
| vendor/xshadertoy/glsl/alienbeacon.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/attractor.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/aurora.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/batteredplanet.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/bestill0-0.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/bestill1-0.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/bestill2-0.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/bestill3-0.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/bestill4-0.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/bestill5-0.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/caustics.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/caustictidepool.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/cellmosaic.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/chitin.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/darktransit.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/downfall.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/elementalring.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/fluxcore.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/gimbalharmonics.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/goldenapollian.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/hexlattice.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/hexplasma.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/iridescence.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/leviathan.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/logarithmiccircles.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/marble.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/neongravity-0.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/neongravity-1.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/neongravity.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/neonhorizon.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/neontriangulator.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/noxfire.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/physarum.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/polarnight.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/prococean.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/protophore.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/ridgeline.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/rigrekt.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/selfreflect.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/skyline.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/stardome.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/starnest.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/stratus.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/stripeytorus.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/topologica.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/trainmandala.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/trizm.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/truchetzoom.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/universeball.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/wellcurve.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
| vendor/xshadertoy/glsl/xst_common.glsl | 1 | not checked | no 450 output | ValueError: shader must start with a #version line |
Totals: ok 0, failed 51, not checked 51
Breakdown: tool failed 51, glslangValidator failed 0, glslangValidator passed 0, glslangValidator not run 51
Most common failure causes:
- ValueError: shader must start with a #version line: 51 (example: vendor/xshadertoy/glsl/alienbeacon.glsl)
