# Black Hole colour modes

Select a palette with `--palette` or `NCZ_BLACKHOLE_COLORS`.

- `stylized` is the default art-directed palette.
- `kipthorne` uses an amber-to-gold temperature ramp and the shared bolometric g⁴ transport.
- `faithful` evaluates the visible Planck spectrum at `T_obs = g × T_em` with default Doppler settings. It uses one disk-based gain for display exposure. See the [physics status](../BLACKHOLE-PHYSICS-STATUS.md).

The local photon direction sets the orbital Doppler factor. Gravitational redshift includes the static observer lapse. Ten palettes are available, including Cygnus. Palette transitions use OKLab blending and the `cycle-palettes`, `cycle-interval`, and `palette-transition` options.

The captures and chroma measurements in this directory describe earlier palette implementations.
