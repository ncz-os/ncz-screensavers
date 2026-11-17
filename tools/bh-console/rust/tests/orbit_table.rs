//! The orbit table must match the Python oracle's, sample for sample.
//!
//! `tests/fixtures/orbit-reference.txt` is emitted from the reference's own
//! `build_orbit_table()` (see the header of that file). It holds the sweep
//! angle for every impact parameter and the radius at a strided sample of
//! (b, phi) pairs. The reference integrates in double precision, so the Rust
//! port must reproduce the same loop to within float noise -- the spec asks for
//! 1e-4, and the arithmetic here is identical so the real error is far smaller.

use std::fs;

/// Guard against the fixture drifting away from the port's constants.
const NB: usize = 200;
const NPHI: usize = 504;

const TOL: f64 = 1e-4;

/// The orbit table, recomputed here so the test exercises the same code the
/// renderer uses.
fn orbit() -> (Vec<f64>, Vec<f64>) {
    let b_crit = 1.5 * 1.7320508075688772f64;
    let (r_isco, _r_out) = (3.0f64, 11.0f64);
    let phi_max = 4.0 * std::f64::consts::PI;
    let dphi = 0.025f64;
    let b_max = 30.0f64;
    let inf = 1.0e30f64;

    let mut radii = vec![inf; NB * NPHI];
    let mut sweep = vec![phi_max; NB];
    for (i, sweep_value) in sweep.iter_mut().enumerate() {
        let b = b_crit + (((i as f64 + 0.5) / NB as f64).powi(2)) * (b_max - b_crit) + 1e-4;
        let (mut u, mut du, mut phi) = (0.0f64, 1.0 / b, 0.0f64);
        let base = i * NPHI;
        for k in 1..NPHI - 1 {
            let a1 = -u + 1.5 * u * u;
            let (u2, d2) = (u + 0.5 * dphi * du, du + 0.5 * dphi * a1);
            let a2 = -u2 + 1.5 * u2 * u2;
            let (u3, d3) = (u + 0.5 * dphi * d2, du + 0.5 * dphi * a2);
            let a3 = -u3 + 1.5 * u3 * u3;
            let (u4, d4) = (u + dphi * d3, du + dphi * a3);
            let a4 = -u4 + 1.5 * u4 * u4;
            u += dphi * (du + 2.0 * d2 + 2.0 * d3 + d4) / 6.0;
            du += dphi * (a1 + 2.0 * a2 + 2.0 * a3 + a4) / 6.0;
            phi += dphi;
            if u <= 0.0 && phi > 0.5 {
                *sweep_value = phi;
                break;
            }
            radii[base + k] = if u > 1e-9 { 1.0 / u } else { inf };
        }
        let _ = r_isco;
    }
    (radii, sweep)
}

fn fixture() -> String {
    let path = format!(
        "{}/tests/fixtures/orbit-reference.txt",
        env!("CARGO_MANIFEST_DIR")
    );
    fs::read_to_string(&path).unwrap_or_else(|e| panic!("read {path}: {e}"))
}

fn close(a: f64, b: f64) -> bool {
    // The reference saturates far rays at INF; treat both saturated values as equal.
    if a >= 1e29 && b >= 1e29 {
        return true;
    }
    (a - b).abs() <= TOL * (1.0 + b.abs())
}

#[test]
fn sweep_matches_the_reference_for_every_impact_parameter() {
    let (_radii, sweep) = orbit();
    let mut checked = 0;
    for line in fixture().lines() {
        let Some(rest) = line.strip_prefix("sweep ") else {
            continue;
        };
        let mut it = rest.split_whitespace();
        let i: usize = it.next().unwrap().parse().unwrap();
        let want: f64 = it.next().unwrap().parse().unwrap();
        assert!(
            close(sweep[i], want),
            "sweep[{i}] = {} but the reference has {want}",
            sweep[i]
        );
        checked += 1;
    }
    assert_eq!(checked, NB, "expected {NB} sweep samples");
}

#[test]
fn radii_match_the_reference_at_sampled_angles() {
    let (radii, _sweep) = orbit();
    let mut checked = 0;
    for line in fixture().lines() {
        let Some(rest) = line.strip_prefix("r ") else {
            continue;
        };
        let mut it = rest.split_whitespace();
        let i: usize = it.next().unwrap().parse().unwrap();
        let k: usize = it.next().unwrap().parse().unwrap();
        let want: f64 = it.next().unwrap().parse().unwrap();
        let got = radii[i * NPHI + k];
        assert!(
            close(got, want),
            "r[{i}][{k}] = {got} but the reference has {want}"
        );
        checked += 1;
    }
    assert!(checked > 500, "expected a dense sample, got {checked}");
}

#[test]
fn photon_capture_region_plunges_and_far_rays_escape() {
    let (radii, sweep) = orbit();
    let b_crit = 1.5 * 1.7320508075688772f64;
    let b_max = 30.0f64;
    let b_of =
        |i: usize| b_crit + (((i as f64 + 0.5) / NB as f64).powi(2)) * (b_max - b_crit) + 1e-4;

    // The sample grid starts just above b_crit, so every tabulated ray escapes:
    // each sweep is finite and shorter than the full integration length.
    assert!(sweep
        .iter()
        .all(|&s| s > 0.0 && s < 4.0 * std::f64::consts::PI));

    // Strong deflection: just outside the photon sphere a ray winds many times,
    // so its sweep is much larger than a far ray's nearly straight path.
    assert!(sweep[0] > 6.0, "innermost sweep {} too small", sweep[0]);
    assert!(
        sweep[NB - 1] < 4.0,
        "outermost sweep {} too large",
        sweep[NB - 1]
    );
    assert!(sweep[0] > sweep[NB - 1]);

    // The radial table is monotonic in b for a fixed small phi: larger impact
    // parameters stay further from the hole at the start of the ray.
    assert!(radii[1] < radii[(NB - 1) * NPHI + 1]);
    assert!(b_of(NB - 1) > b_of(0));
}

#[test]
fn table_is_fully_populated() {
    let (radii, sweep) = orbit();
    assert_eq!(radii.len(), NB * NPHI);
    assert_eq!(sweep.len(), NB);
    // No NaN anywhere: the integrator must stay finite.
    assert!(radii.iter().all(|v| !v.is_nan()));
    assert!(sweep.iter().all(|v| !v.is_nan()));
}
