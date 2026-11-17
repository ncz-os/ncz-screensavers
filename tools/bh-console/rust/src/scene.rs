//! The scene: static geometry for one camera pose plus the cheap per-frame disk
//! update. Ported from `Scene`, `pose()` and `overlay_info()` in the reference.
//!
//! Cell equality matters: the reference decides which cells to redraw with
//! `prev[c] is cell or prev[c] == cell`, i.e. structural equality of
//! `(char, colour-or-None)`. [`Cell`] derives `PartialEq` for exactly that, and
//! the colour is carried as the same `f64` triple so the comparison is the same.

use crate::color;
use crate::info;
use crate::math::*;

/// One character cell: a glyph and an optional colour.
///
/// `rgb` is `None` for a blank cell drawn with no SGR, exactly like the
/// reference's `(" ", None)`.
#[derive(Clone, PartialEq, Debug)]
pub struct Cell {
    pub ch: u8,
    pub rgb: Option<(f64, f64, f64)>,
}

impl Cell {
    /// The reference's `(" ", None)`.
    pub const BLANK: Cell = Cell {
        ch: b' ',
        rgb: None,
    };

    #[inline]
    fn blank() -> Cell {
        Cell::BLANK
    }

    #[inline]
    fn new(ch: u8, rgb: (f64, f64, f64)) -> Cell {
        Cell { ch, rgb: Some(rgb) }
    }
}

/// A disk cell: needs two sine lookups per frame and nothing else.
#[derive(Clone, Copy, Debug)]
struct DiskCell {
    r: usize,
    c: usize,
    a1: f64,
    w1: f64,
    a2: f64,
    w2: f64,
    base: f64,
    rgb: (f64, f64, f64),
}

/// Static geometry for one camera pose, plus the cheap per-frame disk update.
pub struct Scene {
    pub cols: usize,
    /// The painted grid height (`view_rows` in the reference's `Scene`).
    view_rows: usize,
    ramp: &'static [u8],
    seed: i64,
    scale: f64,
    radii: Vec<f64>,
    sweep: Vec<f64>,
    static_grid: Vec<Vec<Cell>>,
    disk: Vec<DiskCell>,
    sin_lut: Vec<f64>,
}

impl Scene {
    pub fn new(cols: usize, rows: usize, ramp: &'static [u8], orbit: &OrbitTable) -> Self {
        let view_rows = rows;
        let scale = 7.2 / (view_rows as f64 / 2.0);
        Scene {
            cols,
            view_rows,
            ramp,
            seed: 7,
            scale,
            radii: orbit.radii.clone(),
            sweep: orbit.sweep.clone(),
            static_grid: Vec::new(),
            disk: Vec::new(),
            sin_lut: sin_table(),
        }
    }

    /// Build the heavy per-pose layer: shadow, photon ring, lensed disk cells, sky.
    pub fn build(&mut self, theta_deg: f64, off_c: f64, off_r: f64) {
        let th = theta_deg.to_radians();
        let (ct, st) = (th.cos(), th.sin());
        let cols = self.cols;
        let vr = self.view_rows;
        let sc = self.scale;
        let cx = (cols as f64 - 1.0) / 2.0 + off_c;
        let cy = (vr as f64 - 1.0) / 2.0 + off_r;

        let mut static_grid = vec![vec![Cell::blank(); cols]; vr];
        let mut disk: Vec<DiskCell> = Vec::new();
        let radii = &self.radii;
        let sweep = &self.sweep;

        for (r, row) in static_grid.iter_mut().enumerate() {
            let y = (cy - r as f64) * sc;
            for (c, cell) in row.iter_mut().enumerate() {
                let x = (c as f64 - cx) * sc * 0.5;
                let b = x.hypot(y);
                if b <= B_CRIT {
                    *cell = Cell::blank();
                    continue;
                }
                let q = y / b;
                if b >= B_MAX {
                    *cell = self.sky(x, y, b, ct, st, std::f64::consts::PI);
                    continue;
                }
                let t = ((b - B_CRIT) / (B_MAX - B_CRIT)).sqrt();
                let i = (py_int(t * NB as f64).max(0) as usize).min(NB - 1);
                let sw = sweep[i];
                let base_i = i * NPHI;
                let phi1 = ct.atan2(-q * st);
                let mut hit: Option<(f64, f64, usize)> = None;
                for k in 0..2usize {
                    let phi = phi1 + k as f64 * std::f64::consts::PI;
                    if phi >= sw {
                        break;
                    }
                    let kk = phi / DPHI;
                    let k0 = py_int(kk).max(0) as usize;
                    let ra = radii[base_i + k0];
                    let rb = radii[base_i + k0 + 1];
                    if ra >= INF || rb >= INF {
                        break;
                    }
                    let rr = ra + (rb - ra) * (kk - k0 as f64);
                    if (R_ISCO..=R_OUT).contains(&rr) {
                        hit = Some((rr, phi, k));
                        break;
                    }
                }
                if let Some((rr, phi, k)) = hit {
                    let p_x = -ct * q;
                    let p_y = x / b;
                    let big_x = rr * (phi.cos() * st + phi.sin() * p_x);
                    let big_y = rr * (phi.sin() * p_y);
                    let ang = big_y.atan2(big_x);
                    let v = (0.5 / rr).sqrt();
                    let beta = -v * ang.sin() * st; // velocity component towards us
                    let g = 1.0 / ((1.0 / (1.0 - v * v).sqrt()) * (1.0 - beta));
                    let shift = g * (1.0 - 1.0 / rr).max(0.05).sqrt();
                    let t_eff = 16500.0
                        * (R_ISCO / rr).powf(0.75)
                        * (1.0 - (R_ISCO / rr).sqrt()).powf(0.25);
                    let t_obs = t_eff * shift;
                    let om = 0.09 * rr.powf(-1.5) * 6.0;
                    let base = (t_obs / 7200.0).powf(2.2).min(1.3) * if k != 0 { 0.9 } else { 1.0 };
                    let a1 = 7.0 * ang + 9.0 * rr.ln();
                    let a2 = 19.0 * ang - 5.0 * rr;
                    disk.push(DiskCell {
                        r,
                        c,
                        a1,
                        w1: 7.0 * om,
                        a2,
                        w2: 19.0 * om,
                        base,
                        rgb: vivid(blackbody_rgb(t_obs), 1.55),
                    });
                    *cell = Cell::blank();
                } else {
                    let ring = (-(((b - B_CRIT * 1.012) / (0.07 * B_CRIT)).powi(2))).exp();
                    if ring > 0.14 {
                        let rgb = blackbody_rgb(5200.0 + 3200.0 * ring);
                        *cell = self.shade(0.30 + 0.70 * ring, rgb);
                    } else {
                        *cell = self.sky(x, y, b, ct, st, sw);
                    }
                }
            }
        }
        self.static_grid = static_grid;
        self.disk = disk;
    }

    fn shade(&self, inten: f64, rgb: (f64, f64, f64)) -> Cell {
        let v = inten.clamp(0.0, 1.0).powf(0.8);
        let idx = py_int(v * (self.ramp.len() - 1) as f64 + 0.5).max(0) as usize;
        let ch = self.ramp[idx];
        if ch == b' ' {
            return Cell::blank();
        }
        let s = 0.35 + 0.65 * v;
        Cell::new(ch, (rgb.0 * s, rgb.1 * s, rgb.2 * s))
    }

    fn sky(&self, x: f64, y: f64, b: f64, ct: f64, st: f64, sweep: f64) -> Cell {
        let (px, py, pz) = (-ct * (y / b), x / b, st * (y / b));
        let (cphi, sphi) = (sweep.cos(), sweep.sin());
        let (br, kelvin) = star_at(
            cphi * st + sphi * px,
            sphi * py,
            cphi * ct + sphi * pz,
            self.seed,
        );
        if br <= 0.0 {
            return Cell::blank();
        }
        let ch = if br < 0.15 {
            b'.'
        } else if br < 0.3 {
            b':'
        } else if br < 0.4 {
            b'+'
        } else if br < 0.7 {
            b'*'
        } else if br < 0.9 {
            b'#'
        } else {
            b'@'
        };
        let rgb = vivid(blackbody_rgb(kelvin), 1.25);
        let k = 0.35 + 0.65 * (br * 1.6).min(1.0);
        Cell::new(ch, (rgb.0 * k, rgb.1 * k, rgb.2 * k))
    }

    /// The cheap per-frame pass: update the rotating disk texture on a copy of
    /// the static layer.
    pub fn frame(&self, t: f64) -> Vec<Vec<Cell>> {
        let mut grid = self.static_grid.clone();
        let ramp = self.ramp;
        let nr = ramp.len() - 1;
        let lut = &self.sin_lut;
        let n = SIN_N;
        let k = n as f64 / (2.0 * std::f64::consts::PI);
        for d in &self.disk {
            let s1 = lut[py_int((d.a1 - d.w1 * t) * k).rem_euclid(n as i64) as usize];
            let s2 = lut[py_int((d.a2 - d.w2 * t) * k).rem_euclid(n as i64) as usize];
            let inten = d.base * (0.62 + 0.14 * (1.0 + s1) + 0.05 * (1.0 + s2));
            let mut v = if inten >= 1.0 {
                1.0
            } else if inten > 0.0 {
                inten
            } else {
                0.0
            };
            v = v.powf(0.75);
            let idx = py_int(v * nr as f64 + 0.5).max(0) as usize;
            let ch = ramp[if idx > 3 { idx } else { 3 }];
            let sc = 0.6 + 0.4 * v;
            grid[d.r][d.c] = Cell::new(ch, (d.rgb.0 * sc, d.rgb.1 * sc, d.rgb.2 * sc));
        }
        grid
    }
}

/// Slowly wandering camera: inclination and centre offset, quantised so it
/// rebuilds rarely. Identical to the reference's `pose()`, including Python's
/// round-half-to-even.
pub fn pose(t: f64) -> (f64, f64, f64) {
    let theta = 76.0 + 9.0 * (t * 0.021).sin() + 3.0 * (t * 0.057).sin();
    let off_c = round_half_even(5.0 * (t * 0.011).sin());
    let off_r = round_half_even(2.0 * (t * 0.0137 + 1.0).sin());
    (round_half_even(theta / 2.0) * 2.0, off_c, off_r)
}

/// Panel corners, in the reference's order: bottom-left, bottom-right,
/// top-right, top-left.
pub const ANCHORS: [(u8, u8); 4] = [(0, 1), (1, 1), (1, 0), (0, 0)];

/// Write the info panel into the grid (dim grey, IP in bright cyan).
///
/// `anchor` is `(ac, ar)` as in the reference: `ac`/`ar` non-zero means the
/// panel is anchored to the right/bottom edge.
pub fn overlay_info(
    grid: &mut [Vec<Cell>],
    lines: &[info::InfoLine],
    anchor: (u8, u8),
    jitter: (usize, usize),
    cols: usize,
    rows: usize,
) {
    if lines.is_empty() || rows == 0 || grid.is_empty() {
        return;
    }
    let maxlen = lines.iter().map(|l| l.text.len()).max().unwrap_or(0);
    let width = (cols.saturating_sub(2)).min(maxlen + 2);
    let h = lines.len();
    let (ac, ar) = anchor;
    let c0 = if ac == 0 {
        1 + jitter.0
    } else {
        (cols as i64 - width as i64 - 1 - jitter.0 as i64).max(0) as usize
    };
    let r0 = if ar == 0 {
        1 + jitter.1
    } else {
        (rows as i64 - h as i64 - 1 - jitter.1 as i64).max(0) as usize
    };
    for (i, line) in lines.iter().enumerate() {
        let rgb = match line.kind {
            info::Kind::Ip => (120.0, 225.0, 255.0),
            info::Kind::Heading => (235.0, 235.0, 235.0),
            info::Kind::Normal => (140.0, 140.0, 150.0),
        };
        let text = line.text.as_bytes();
        let r = r0 + i;
        if r >= rows {
            continue;
        }
        for j in 0..width.saturating_sub(1) {
            let c = c0 + 1 + j;
            if c < cols {
                let ch = if j < text.len() { text[j] } else { b' ' };
                grid[r][c] = if ch != b' ' {
                    Cell::new(ch, rgb)
                } else {
                    Cell::blank()
                };
            }
        }
    }
}

/// Re-export so `main` can render a frame through one entry point.
pub fn to_ansi(grid: &[Vec<Cell>], depth: u16) -> String {
    color::to_ansi(grid, depth)
}
