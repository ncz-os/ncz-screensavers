# NCZ Black Hole: which engine runs

Black Hole has two engines. The ray marcher traces bent light and is costly. The
voxel engine draws lensed cells and is light. This page says which one runs. It
must match the code: `src/bh_engine.h` (rules), `src/bh_gpu_class.h` (GPUs) and
`bh_engine_setup` in `src/gles3_blackhole.c`.

## Step 1: rules, in order (first match wins)

| # | If | Then |
|---|----|------|
| 1 | The scene can only be drawn one way | That engine. In 0.8.41 both engines draw all seven scenes. The one exception is `render=voxel-lensed` in the tidal disruption, which is a ray-marched view |
| 2 | The machine stays hot for 15 seconds, or is a model known to run hot | Voxel, also when the user picked `raymarch` or `alternate`. `thermal-control` or `thermal-voxel` off turns this rule off. Where ray marching was asked for, by name or by `kerr=on`, the saver starts on it and then moves |
| 3 | The user picked an engine (`raymarch`, `voxel`, `alternate`) | The user's choice |
| 4 | The user turned on ray-traced spin (`kerr=on`) | Ray march |
| 5 | Otherwise | The default for the GPU (step 2) |

When the voxel engine cannot draw on a machine, the ray marcher takes over. If
the user picked `voxel` by name, the older cube view is shown instead.

When the ray marcher cannot be built, the voxel engine draws for the rest of the
session, also when the user picked `raymarch`. The setting is kept, and the next
start tries again. The saver ends only when neither engine works.

On Windows the ray marcher can take minutes to build the first time. The saver
shows its progress for 30 seconds and then draws with the voxel engine. The
build goes on in the background, and a later start uses the result at once.
Dismissing the saver stops the build. `NCZ_BLACKHOLE_BUILD_LIMIT` sets another
number of seconds, 0 for no limit.

Windows does not change scenes while the saver runs: each start picks one.

A still picture (`capture`) uses the ray marcher unless `render=voxel` is given.

Scenes planned for later will use rule 1: wormhole (ray march); SS 433,
colliding winds, pulsar, magnetar and supernovae (voxel).

## Step 2: default by GPU

The GPU is known by the name its driver reports to the context that draws. It is
read before any shader is built, the same way on Windows, macOS and Linux.

| GPU | Which ones | Default | Evidence |
|-----|----------|---------|----------|
| Software or virtual | llvmpipe, SwiftShader, Microsoft Basic Render, virgl, VMware | Voxel | assumed |
| Weak integrated, Intel | HD, UHD, Iris, Iris Plus, Iris Xe, "Intel Graphics" without a name | Voxel | Iris Xe measured (voxel 60 fps at 2880x1920; ray march no picture after about 1 minute). UHD 630: ray march 12 to 15 fps at 1080p. Others assumed |
| Weak integrated, AMD | Vega 3 to 11 in processors, "Radeon Graphics" of Ryzen 4000, 5000 and 7000 desktop, 610M, 660M, 740M, 820M, 840M, R2 to R7 | Voxel | assumed |
| Weak integrated, Arm and others | Mali except the next row, Adreno (also in laptops), PowerVR, VideoCore | Voxel | assumed |
| Large Mali | Immortalis, G71x, G72x | Ray march | measured: 59 fps at 1080p for one hole; 27 fps at 1040x584 in the tidal disruption |
| Apple A-series | MacBook Neo, iPhones, Apple TV, A-series iPads | Voxel | not measured |
| Strong integrated | Apple M-series, AMD 680M, 760M, 780M, 860M, 880M, 890M, Strix Halo, Intel Arc | Fast ones alternate, the others ray march | M1 Max and 780M measured |
| Discrete | NVIDIA, AMD Radeon, Intel Arc cards | Fast ones alternate, the others ray march | partly measured |
| Unknown | anything not listed | Fast ones alternate, the others ray march | n/a |

"Alternate" as a default means: one scene per engine, in turns. It needs a GPU
rated at 0.45 or more of an M1 Max (`BH_GPU_SCORES`; a GPU without a rating
counts unless it is Intel or software) and a ray-marched scene that held 36 ms a
frame. So the plain M1 to M4, the 680M, the 760M and Intel Arc graphics in
processors ray march only. The user setting `alternate` takes turns on any GPU.

"Ray march" as a default moves to voxel when it stays under 20 frames a second
(27 on a Mac) for 8 seconds at its lowest quality.

## Notes

- One table in the code serves Windows, macOS and Linux, and later iOS.
- The names of Intel Macs are in the table too, but the Mac download runs on
  Apple silicon only.
- Some drivers say only "Radeon Graphics". The chip or device number in the name
  then decides; a chip sold in small and large sizes keeps the old behavior. With
  neither, it counts as small, because the large ones carry a model number.
- "Assumed" and "not measured" rows change only after a real measurement.
- A measurement is: voxel and ray march frames per second, time to first
  picture, and heat after 10 minutes.
- To measure next: a UHD PC, MacBook Neo, iPhone 18 Pro Max,
  iPhone 17, Apple TV 4K, an AMD low-end processor, an Adreno laptop.
