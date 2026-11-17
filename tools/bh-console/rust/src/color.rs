//! Terminal colour: the 16/256/24-bit mapping, the `sgr()` sequence cache and
//! the change-only writer. Ported from the reference's colour section.

use crate::scene::Cell;
use std::cell::RefCell;
use std::collections::HashMap;

/// Map a colour to a Linux-console colour by hue (orange->yellow, blue->cyan)
/// and brightness. Returns `(code, bright)`.
pub fn nearest16(rgb: (f64, f64, f64)) -> (u8, bool) {
    let (r, g, b) = rgb;
    let mx = r.max(g).max(b);
    let mn = r.min(g).min(b);
    let v = mx / 255.0;
    if v < 0.18 {
        return (0, false);
    }
    let sat = if mx != 0.0 { (mx - mn) / mx } else { 0.0 };
    if sat < 0.20 {
        return (7, v > 0.55);
    }
    let d = mx - mn;
    let mut h = if mx == r {
        ((g - b) / d).rem_euclid(6.0)
    } else if mx == g {
        (b - r) / d + 2.0
    } else {
        (r - g) / d + 4.0
    };
    h *= 60.0;
    let bright = v > 0.62;
    if h < 22.0 || h >= 330.0 {
        (1, bright) // red
    } else if h < 75.0 {
        (3, bright) // orange/yellow (brown dim, yellow bright)
    } else if h < 165.0 {
        (2, bright) // green
    } else if h < 205.0 {
        (6, bright) // cyan
    } else if h < 262.0 {
        (4, bright || v > 0.5) // blue
    } else {
        (5, bright) // magenta
    }
}

/// Build the SGR escape for one colour at one depth.
///
/// The reference truncates `int(c) >> 2` (toward zero); all colours reaching
/// here are non-negative, so `as u32` is the same operation.
fn sgr_uncached(rgb: (f64, f64, f64), depth: u16) -> Box<str> {
    let r = (rgb.0 as u32) >> 2;
    let g = (rgb.1 as u32) >> 2;
    let b = (rgb.2 as u32) >> 2;
    let (r, g, b) = (r << 2, g << 2, b << 2);
    let s = match depth {
        24 => format!("\x1b[38;2;{r};{g};{b}m"),
        256 => {
            let idx =
                16 + 36 * ((r * 5 + 127) / 255) + 6 * ((g * 5 + 127) / 255) + (b * 5 + 127) / 255;
            format!("\x1b[38;5;{idx}m")
        }
        _ => {
            let (code, bright) = nearest16((r as f64, g as f64, b as f64));
            format!("\x1b[{};{}m", if bright { 1 } else { 22 }, 30 + code)
        }
    };
    s.into_boxed_str()
}

type SgrCache = RefCell<HashMap<(u32, u32, u32, u16), Box<str>>>;

thread_local! {
    static SGR_CACHE: SgrCache =
        RefCell::new(HashMap::with_capacity(4096));
}

/// Cached SGR escape (the reference keeps a module-level `_SGR` dict for this).
pub fn sgr(rgb: Option<(f64, f64, f64)>, depth: u16) -> Box<str> {
    let Some(rgb) = rgb else {
        return Box::from("\x1b[0m");
    };
    let key = (
        (rgb.0 as u32) >> 2,
        (rgb.1 as u32) >> 2,
        (rgb.2 as u32) >> 2,
        depth,
    );
    SGR_CACHE.with(|c| {
        let mut c = c.borrow_mut();
        if let Some(s) = c.get(&key) {
            return s.clone();
        }
        let s = sgr_uncached(rgb, depth);
        c.insert(key, s.clone());
        s
    })
}

/// Colour depth from the environment, exactly like `detect_depth()`.
pub fn detect_depth_with(env: impl Fn(&str) -> Option<String>) -> u16 {
    let ct = env("COLORTERM").unwrap_or_default().to_lowercase();
    if ct.contains("truecolor") || ct.contains("24bit") {
        return 24;
    }
    if env("TERM").unwrap_or_default().contains("256") {
        256
    } else {
        16
    }
}

/// Colour depth from the process environment.
pub fn detect_depth() -> u16 {
    detect_depth_with(|k| std::env::var(k).ok())
}

/// One frame with no diffing: every row followed by a reset, rows joined by
/// newline. This is what `--frame` prints.
pub fn to_ansi(grid: &[Vec<Cell>], depth: u16) -> String {
    let mut out = String::with_capacity(grid.len() * 512);
    for (ri, row) in grid.iter().enumerate() {
        if ri > 0 {
            out.push('\n');
        }
        let mut last: Box<str> = Box::from("");
        for cell in row {
            if cell.ch == b' ' {
                if !last.is_empty() {
                    out.push_str("\x1b[0m");
                    last = Box::from("");
                }
                out.push(' ');
                continue;
            }
            let code = sgr(cell.rgb, depth);
            if code != last {
                out.push_str(&code);
                last = code;
            }
            out.push(cell.ch as char);
        }
        out.push_str("\x1b[0m");
    }
    out
}

/// Writes only the cells that changed since the last frame.
pub struct Output {
    depth: u16,
    prev: Option<Vec<Vec<Cell>>>,
}

impl Output {
    pub fn new(depth: u16) -> Self {
        Output { depth, prev: None }
    }

    /// Returns the bytes to write: empty when nothing changed.
    pub fn draw(&mut self, grid: &[Vec<Cell>]) -> Vec<u8> {
        let d = self.depth;
        let mut out: Vec<u8> = Vec::new();
        let resized = match &self.prev {
            None => true,
            Some(prev) => {
                prev.len() != grid.len() || prev.first().map(Vec::len) != grid.first().map(Vec::len)
            }
        };
        if resized {
            out.extend_from_slice(b"\x1b[2J");
        }
        let prev = if resized { None } else { self.prev.as_ref() };
        for (r, row) in grid.iter().enumerate() {
            let prow = prev.map(|p| &p[r]);
            let n = row.len();
            let mut c = 0usize;
            while c < n {
                if let Some(prow) = prow {
                    if prow[c] == row[c] {
                        c += 1;
                        continue;
                    }
                }
                out.extend_from_slice(format!("\x1b[{};{}H", r + 1, c + 1).as_bytes());
                let mut last: Option<Box<str>> = None;
                while c < n {
                    if let Some(prow) = prow {
                        if prow[c] == row[c] {
                            break;
                        }
                    }
                    let cell = &row[c];
                    if cell.ch == b' ' {
                        if last.as_deref() != Some("") {
                            out.extend_from_slice(b"\x1b[0m");
                            last = Some(Box::from(""));
                        }
                    } else {
                        let code = sgr(cell.rgb, d);
                        if last.as_deref() != Some(&*code) {
                            out.extend_from_slice(code.as_bytes());
                            last = Some(code);
                        }
                    }
                    out.push(cell.ch);
                    c += 1;
                }
                out.extend_from_slice(b"\x1b[0m");
            }
        }
        self.prev = Some(grid.to_vec());
        out
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::scene::Cell;

    /// `(char, colour)` pairs per row.
    type Row<'a> = &'a [(u8, Option<(f64, f64, f64)>)];

    fn g(rows: &[Row<'_>]) -> Vec<Vec<Cell>> {
        rows.iter()
            .map(|r| {
                r.iter()
                    .map(|(ch, rgb)| Cell { ch: *ch, rgb: *rgb })
                    .collect()
            })
            .collect()
    }

    #[test]
    fn diff_stream_reconstructs_frames_across_motion_and_resize() {
        // A tiny terminal interpreter checks the emitted stream against the
        // desired framebuffer, including erased cells and inherited SGR state.
        let mut output = Output::new(16);
        let mut screen = vec![vec![(b' ', String::new()); 37]; 17];
        let (mut row, mut col) = (0, 0);
        let mut attr = String::new();
        for frame in 0..240 {
            let (w, h) = if frame < 80 {
                (31, 13)
            } else if frame < 160 {
                (37, 17)
            } else {
                (21, 9)
            };
            let mut grid = vec![
                vec![
                    Cell {
                        ch: b' ',
                        rgb: None
                    };
                    w
                ];
                h
            ];
            for (r, cells) in grid.iter_mut().enumerate() {
                for (c, cell) in cells.iter_mut().enumerate() {
                    if (r * 7 + c + frame) % 11 < 4 {
                        *cell = Cell {
                            ch: b'A' + ((r + c + frame) % 26) as u8,
                            rgb: Some((if frame % 2 == 0 { 240. } else { 20. }, 100., 220.)),
                        };
                    }
                }
            }
            let bytes = output.draw(&grid);
            let mut i = 0;
            while i < bytes.len() {
                if bytes[i] == 27 {
                    assert_eq!(bytes[i + 1], b'[');
                    let start = i + 2;
                    i = start;
                    while !bytes[i].is_ascii_alphabetic() {
                        i += 1;
                    }
                    let args = std::str::from_utf8(&bytes[start..i]).unwrap();
                    match bytes[i] {
                        b'J' => {
                            for cells in &mut screen {
                                cells.fill((b' ', String::new()));
                            }
                        }
                        b'H' => {
                            let (r, c) = args.split_once(';').unwrap();
                            row = r.parse::<usize>().unwrap() - 1;
                            col = c.parse::<usize>().unwrap() - 1;
                        }
                        b'm' => attr = format!("\x1b[{args}m"),
                        _ => panic!("unexpected escape"),
                    }
                } else {
                    screen[row][col] = (bytes[i], attr.clone());
                    col += 1;
                }
                i += 1;
            }
            for (r, cells) in grid.iter().enumerate() {
                for (c, cell) in cells.iter().enumerate() {
                    assert_eq!(screen[r][c].0, cell.ch, "frame {frame}, {r},{c}");
                    if cell.ch != b' ' {
                        assert_eq!(screen[r][c].1, &*sgr(cell.rgb, 16));
                    }
                }
            }
        }
    }

    #[test]
    fn first_frame_clears_and_draws_every_cell() {
        let mut o = Output::new(24);
        let grid = g(&[&[(b'a', Some((0.0, 255.0, 0.0))), (b' ', None)]]);
        let out = o.draw(&grid);
        let s = String::from_utf8(out).unwrap();
        assert!(s.starts_with("\x1b[2J"));
        assert!(s.contains("\x1b[1;1H"));
        assert!(s.contains('a'));
    }

    #[test]
    fn no_change_frame_writes_nothing() {
        let mut o = Output::new(24);
        let grid = g(&[&[
            (b'a', Some((0.0, 255.0, 0.0))),
            (b'b', Some((1.0, 2.0, 3.0))),
        ]]);
        assert!(!o.draw(&grid).is_empty());
        assert!(
            o.draw(&grid).is_empty(),
            "unchanged frame must write nothing"
        );
    }

    #[test]
    fn single_cell_change_is_localised() {
        let mut o = Output::new(24);
        let first = g(&[&[
            (b'a', Some((0.0, 255.0, 0.0))),
            (b'b', Some((0.0, 255.0, 0.0))),
        ]]);
        o.draw(&first);
        let second = g(&[&[
            (b'a', Some((0.0, 255.0, 0.0))),
            (b'c', Some((0.0, 255.0, 0.0))),
        ]]);
        let out = String::from_utf8(o.draw(&second)).unwrap();
        assert!(
            out.contains("\x1b[1;2H"),
            "cursor should move to the changed cell"
        );
        assert!(out.contains('c'));
        assert!(!out.contains("\x1b[2J"), "no full clear for a cell change");
        assert!(!out.contains('a'), "unchanged cell must not be redrawn");
    }

    #[test]
    fn resize_clears_screen() {
        let mut o = Output::new(24);
        o.draw(&g(&[&[(b'a', Some((0.0, 255.0, 0.0)))]]));
        let out =
            String::from_utf8(o.draw(&g(&[&[(b'a', Some((0.0, 255.0, 0.0)))], &[(b'b', None)]])))
                .unwrap();
        assert!(out.starts_with("\x1b[2J"));
    }

    #[test]
    fn depth_detection() {
        assert_eq!(
            detect_depth_with(|k| (k == "COLORTERM").then(|| "truecolor".to_string())),
            24
        );
        assert_eq!(
            detect_depth_with(|k| (k == "TERM").then(|| "xterm-256color".to_string())),
            256
        );
        assert_eq!(detect_depth_with(|_| None), 16);
    }

    #[test]
    fn nearest16_assigns_expected_hues() {
        assert_eq!(nearest16((255.0, 0.0, 0.0)).0, 1);
        assert_eq!(nearest16((255.0, 200.0, 0.0)).0, 3);
        assert_eq!(nearest16((0.0, 255.0, 0.0)).0, 2);
        assert_eq!(nearest16((0.0, 220.0, 255.0)).0, 6);
        assert_eq!(nearest16((0.0, 0.0, 255.0)).0, 4);
        assert_eq!(nearest16((200.0, 0.0, 255.0)).0, 5);
        // Greys (and near-blacks) are the neutral pair.
        assert_eq!(nearest16((240.0, 240.0, 240.0)), (7, true));
        assert_eq!(nearest16((20.0, 20.0, 20.0)), (0, false));
    }
}
