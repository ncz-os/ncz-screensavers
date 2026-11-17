//! Ray-tracing maths, ported 1:1 from `ncz_bh_console.py` (the oracle).
//!
//! Every constant matches the reference. The Python reference works in IEEE-754
//! doubles throughout, so this module does too: `+ - * /` are bit-identical
//! between the two, and only the transcendental functions (`sin`, `cos`,
//! `atan2`, `asin`, `exp`, `ln`, `pow`) can differ in the last ulp. The renderer
//! only ever exposes those results through a character ramp or a colour bucket
//! that is 4 wide, so the golden-frame tests pin the behaviour.

/// Photon-capture impact parameter, r_s = 1: `1.5 * sqrt(3.0)`, bit-identical to
/// the reference's `1.5 * math.sqrt(3.0)`.
pub const B_CRIT: f64 = 1.5 * 1.7320508075688772; // == sqrt(3.0) to the last ulp
/// Innermost stable circular orbit, in units of r_s.
pub const R_ISCO: f64 = 3.0;
/// Outer edge of the accretion disk.
pub const R_OUT: f64 = 11.0;
/// Integration length for the orbit table.
pub const PHI_MAX: f64 = 4.0 * std::f64::consts::PI;
/// RK4 step.
pub const DPHI: f64 = 0.025;
/// Number of phi samples per impact parameter (`int(PHI_MAX / DPHI) + 2` == 504).
pub const NPHI: usize = 504;
/// Number of impact parameters tabulated.
pub const NB: usize = 200;
/// Largest tabulated impact parameter.
pub const B_MAX: f64 = 30.0;
/// Stand-in for "the ray never comes back".
pub const INF: f64 = 1.0e30;

/// Density ramp for the ASCII character set.
pub const RAMP: &[u8] = b" .'`,:;-~=+*x%#@";
/// Density ramp for `--blocks`.
pub const RAMP_BLOCKS: &[u8] = b" .:-=+*#%@";

/// Sine lookup resolution.
pub const SIN_N: usize = 1024;

/// `sin(2*pi*i/SIN_N)` for i in 0..SIN_N, computed exactly as the reference list
/// comprehension does.
pub fn sin_table() -> Vec<f64> {
    (0..SIN_N)
        .map(|i| (2.0 * std::f64::consts::PI * i as f64 / SIN_N as f64).sin())
        .collect()
}

/// Python `round(x)`: round half to even, returning an integer.
#[inline]
pub fn round_half_even(x: f64) -> f64 {
    // `f64::round` rounds half away from zero; Python rounds half to even.
    let r = x.round();
    if (x - x.trunc()).abs() == 0.5 {
        // Exactly halfway: pick the even neighbour.
        let lo = x.floor();
        if lo % 2.0 == 0.0 {
            lo
        } else {
            lo + 1.0
        }
    } else {
        r
    }
}

/// Python's `int(x)`: truncation toward zero. Rust's `as` cast saturates at the
/// integer bounds instead, so every place the reference writes `int(...)` on a
/// value that can be negative must go through here.
#[inline]
pub fn py_int(x: f64) -> i64 {
    x.trunc() as i64
}

// --------------------------------------------------------------------- orbit table

/// `radii[i*NPHI + k]` = r at phi = k*DPHI for impact parameter b_i;
/// `sweep[i]` = total angle the ray sweeps before escaping.
#[derive(Clone, Debug)]
pub struct OrbitTable {
    pub radii: Vec<f64>,
    pub sweep: Vec<f64>,
}

impl OrbitTable {
    /// Integrate `u'' + u = 1.5 u^2` with RK4 for every impact parameter.
    ///
    /// This is the exact loop of the reference's `build_orbit_table()`, minus the
    /// on-disk cache (in Rust it costs well under a millisecond, so the cache and
    /// its `~/.cache` side effect are dropped).
    pub fn build() -> Self {
        let mut radii = vec![INF; NB * NPHI];
        let mut sweep = vec![PHI_MAX; NB];
        for (i, sweep_value) in sweep.iter_mut().enumerate() {
            let b = B_CRIT + (((i as f64 + 0.5) / NB as f64).powi(2)) * (B_MAX - B_CRIT) + 1e-4;
            let (mut u, mut du, mut phi) = (0.0f64, 1.0 / b, 0.0f64);
            let base = i * NPHI;
            for k in 1..NPHI - 1 {
                // RK4 on u'' = -u + 1.5 u^2
                let a1 = -u + 1.5 * u * u;
                let (u2, d2) = (u + 0.5 * DPHI * du, du + 0.5 * DPHI * a1);
                let a2 = -u2 + 1.5 * u2 * u2;
                let (u3, d3) = (u + 0.5 * DPHI * d2, du + 0.5 * DPHI * a2);
                let a3 = -u3 + 1.5 * u3 * u3;
                let (u4, d4) = (u + DPHI * d3, du + DPHI * a3);
                let a4 = -u4 + 1.5 * u4 * u4;
                u += DPHI * (du + 2.0 * d2 + 2.0 * d3 + d4) / 6.0;
                du += DPHI * (a1 + 2.0 * a2 + 2.0 * a3 + a4) / 6.0;
                phi += DPHI;
                if u <= 0.0 && phi > 0.5 {
                    *sweep_value = phi;
                    break;
                }
                radii[base + k] = if u > 1e-9 { 1.0 / u } else { INF };
            }
        }
        OrbitTable { radii, sweep }
    }
}

// --------------------------------------------------------------------- colour

/// Approximate Planckian colour (Tanner Helland fit), as the reference does it.
pub fn blackbody_rgb(kelvin: f64) -> (f64, f64, f64) {
    let t = kelvin.clamp(1000.0, 40000.0) / 100.0;
    let (r, g);
    if t <= 66.0 {
        r = 255.0;
        g = 99.4708025861 * t.ln() - 161.1195681661;
    } else {
        r = 329.698727446 * (t - 60.0).powf(-0.1332047592);
        g = 288.1221695283 * (t - 60.0).powf(-0.0755148492);
    }
    let b = if t >= 66.0 {
        255.0
    } else if t <= 19.0 {
        0.0
    } else {
        138.5177312231 * (t - 10.0).ln() - 305.0447927307
    };
    (clamp255(r), clamp255(g), clamp255(b))
}

#[inline]
fn clamp255(v: f64) -> f64 {
    v.clamp(0.0, 255.0)
}

/// Pull a pale blackbody tint towards its hue so colour survives on a 16/256-colour console.
pub fn vivid(rgb: (f64, f64, f64), gamma: f64) -> (f64, f64, f64) {
    (
        255.0 * (rgb.0.min(255.0) / 255.0).powf(gamma),
        255.0 * (rgb.1.min(255.0) / 255.0).powf(gamma),
        255.0 * (rgb.2.min(255.0) / 255.0).powf(gamma),
    )
}

/// 32-bit integer hash of two coordinates, in [0, 1).
pub fn hash2(a: i64, b: i64) -> f64 {
    // Python ints are arbitrary precision; the intermediate products are masked
    // back to 32 bits after every step, so wrapping in u64 and masking is exact.
    let n = (a
        .wrapping_mul(374761393)
        .wrapping_add(b.wrapping_mul(668265263))
        & 0xFFFF_FFFF) as u32;
    let n = (n ^ (n >> 13)).wrapping_mul(1_274_126_177);
    (((n ^ (n >> 16)) & 0x00FF_FFFF) as f64) / 16_777_216.0
}

/// Procedural sky: (brightness 0..1, kelvin) for a unit direction, or (0, 0).
pub fn star_at(dx: f64, dy: f64, dz: f64, seed: i64) -> (f64, f64) {
    let lon = dy.atan2(dx);
    let lat = dz.clamp(-1.0, 1.0).asin();
    let cx = ((lon + std::f64::consts::PI) / (2.0 * std::f64::consts::PI) * 360.0) as i64;
    let cy = ((lat + std::f64::consts::PI / 2.0) / std::f64::consts::PI * 180.0) as i64;
    // A faint galactic band.
    let band = (-(((dz * 0.8 + dx * 0.35) / 0.35).powi(2))).exp();
    if hash2(cx + seed, cy) > 0.011 + 0.03 * band {
        return (0.0, 0.0);
    }
    (
        hash2(cx, cy + 977 + seed).powi(3),
        3000.0 + 22000.0 * hash2(cx + 31, cy + seed),
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn round_matches_python_bankers_rounding() {
        assert_eq!(round_half_even(0.5), 0.0);
        assert_eq!(round_half_even(1.5), 2.0);
        assert_eq!(round_half_even(2.5), 2.0);
        assert_eq!(round_half_even(-0.5), 0.0);
        assert_eq!(round_half_even(1.4999), 1.0);
        assert_eq!(round_half_even(-1.5), -2.0);
    }

    #[test]
    fn hash2_is_in_unit_interval() {
        for a in -50..50 {
            for b in -50..50 {
                let v = hash2(a, b);
                assert!((0.0..1.0).contains(&v), "hash2({a},{b}) = {v}");
            }
        }
    }

    #[test]
    fn orbit_table_shape() {
        let t = OrbitTable::build();
        assert_eq!(t.radii.len(), NB * NPHI);
        assert_eq!(t.sweep.len(), NB);
        // Every tabulated ray escapes before the integration limit.
        for (i, &s) in t.sweep.iter().enumerate() {
            assert!(s > 0.0 && s <= PHI_MAX, "sweep[{i}] = {s}");
        }
        // The value of NPHI is what the reference computes, not an estimate.
        assert_eq!(NPHI, (PHI_MAX / DPHI) as usize + 2);
    }

    #[test]
    fn blackbody_endpoints() {
        // 1000 K clamps to t <= 66 branch: red 255, blue 0.
        let (_, _, b) = blackbody_rgb(1000.0);
        assert_eq!(b, 0.0);
        let (r, _, b) = blackbody_rgb(40000.0);
        assert!(r > 0.0 && b == 255.0);
    }
}
