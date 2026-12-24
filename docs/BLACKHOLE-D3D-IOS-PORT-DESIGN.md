# Black Hole on Direct3D and iOS via the shared `bh_gfx` interface

The [Metal port design](BLACKHOLE-METAL-PORT-DESIGN.md) defines the shared
renderer interface, shader assembly, and capture parity.

- [Phases P7 and P8](BLACKHOLE-METAL-PORT-DESIGN.md#4-phases-each-a-separate-hive-job)
  define the Windows GPU and physical iOS device acceptance gates.
- [Native Direct3D backend](BLACKHOLE-METAL-PORT-DESIGN.md#7-native-direct3d-backend-srcbh_gfx_d3d11c)
  defines the D3D11 layout, readback, and sampling checks.
