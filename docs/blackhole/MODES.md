# Black Hole color modes

Select a palette with `--palette` or `NCZ_BLACKHOLE_COLORS`.

- `kipthorne` is the public default. It uses amber, gold and warm white and retains the shared bolometric g⁴ transport.
- `cygnus` is the NCZ launcher default. The shipped sequence starts on Cygnus, then rotates through Ember, Frost, Synthwave, Thermal, Lilac and EHT every 36 seconds, fading over 8 seconds. The cycle returns to Cygnus before scene rotation at 300 seconds.
- `eht` maps simulated brightness to false color for radio brightness with a sampled [ehtplot afmhot_10us ramp](https://github.com/liamedeiros/ehtplot/blob/master/ehtplot/color/ctabs/afmhot_10us.ctab). Selecting a palette alone does not simulate a radio telescope.
- `stylized` retains the original art-directed palette.
- `faithful` evaluates the visible Planck spectrum at `T_obs = g × T_em` with default Doppler settings. It uses one disk-based gain for display exposure. See the [physics status](../BLACKHOLE-PHYSICS-STATUS.md).

The local photon direction sets the orbital Doppler factor. Gravitational redshift includes the static observer lapse. The engine accepts 25 palette names including seasonal looks. Palette transitions use OKLab blending and the `cycle-palettes`, `cycle-interval`, and `palette-transition` options.

The captures and chroma measurements in this directory describe earlier palette implementations.
