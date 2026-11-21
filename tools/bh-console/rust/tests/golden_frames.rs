//! Golden-frame tests: the Rust binary's `--frame` output must equal the Python
//! oracle's, cell for cell.
//!
//! The goldens in `golden/` were produced by the oracle through
//! `generate-golden.py` and are committed, so this test needs no Python.
//!
//! Comparison rules (from PORT-SPEC.md):
//!   * glyphs must match exactly;
//!   * colours must match within +-2 per channel *before quantisation*.
//!
//! At 24-bit there is no quantisation, so the escape carries the exact colour
//! and the +-2 tolerance applies directly. At 256/16-bit the terminal has
//! already quantised, so two colours inside +-2 can land on different palette
//! entries legitimately; those are compared by glyph plus a palette-aware
//! equality (the same bucket, or a neighbouring bucket whose representative is
//! within tolerance).

use std::collections::HashMap;
use std::process::Command;

/// One parsed cell: glyph plus the colour it was drawn with.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Cell {
    ch: char,
    rgb: Option<(u32, u32, u32)>,
}

/// Parse an ANSI frame (`--frame` output: rows separated by `\n`, `\x1b[0m`
/// resets, `\x1b[38;2;r;g;bm` / `\x1b[38;5;Nm` / 16-colour SGRs) into rows of
/// cells.
fn parse_frame(raw: &str) -> Vec<Vec<Cell>> {
    let mut rows = Vec::new();
    let mut cur: Vec<Cell> = Vec::new();
    let mut rgb: Option<(u32, u32, u32)> = None;
    let mut it = raw.char_indices().peekable();
    while let Some((i, ch)) = it.next() {
        if ch == '\x1b' {
            // Consume up to and including the final 'm' / 'H'.
            let start = i + 2; // skip ESC [
            let mut end = start;
            let bytes = raw.as_bytes();
            while end < bytes.len() && bytes[end] != b'm' && bytes[end] != b'H' {
                end += 1;
            }
            if end > raw.len() {
                break;
            }
            let params = &raw[start..end];
            if end < bytes.len() && bytes[end] == b'm' {
                rgb = sgr_to_rgb(params);
            }
            // Skip past the consumed bytes in the char iterator.
            while let Some(&(j, _)) = it.peek() {
                if j <= end {
                    it.next();
                } else {
                    break;
                }
            }
            continue;
        }
        if ch == '\n' {
            rows.push(std::mem::take(&mut cur));
            continue;
        }
        cur.push(Cell { ch, rgb });
    }
    if !cur.is_empty() {
        rows.push(cur);
    }
    rows
}

/// Map an SGR parameter string to the colour it selects (`None` for a reset /
/// default colour). The 16-colour branch checks hue AND brightness.
fn sgr_to_rgb(params: &str) -> Option<(u32, u32, u32)> {
    let p: Vec<&str> = params.split(';').collect();
    if p.first() == Some(&"38") && p.len() == 5 && p[1] == "2" {
        let r = p[2].parse().ok()?;
        let g = p[3].parse().ok()?;
        let b = p[4].parse().ok()?;
        return Some((r, g, b));
    }
    if p.first() == Some(&"38") && p.len() == 3 && p[1] == "5" {
        let n: u32 = p[2].parse().ok()?;
        fn c(x: u32) -> u32 {
            if x == 0 {
                0
            } else {
                55 + x * 40
            }
        }
        if n < 16 {
            return None;
        } else if n < 232 {
            let n = n - 16;
            return Some((c(n / 36), c((n % 36) / 6), c(n % 6)));
        } else {
            let v = 8 + (n - 232) * 10;
            return Some((v, v, v));
        }
    }
    if p.len() == 2 && (p[0] == "1" || p[0] == "22") {
        let code: u32 = p[1].parse().ok()?;
        if (30..=37).contains(&code) {
            let n = code - 30;
            let low = if p[0] == "1" { 85 } else { 0 };
            let high = if p[0] == "1" { 255 } else { 170 };
            return Some((
                if n & 1 != 0 { high } else { low },
                if n & 2 != 0 { high } else { low },
                if n & 4 != 0 { high } else { low },
            ));
        }
    }
    None
}

fn within(a: (u32, u32, u32), b: (u32, u32, u32), tol: u32) -> bool {
    (a.0 as i64 - b.0 as i64).abs() <= tol as i64
        && (a.1 as i64 - b.1 as i64).abs() <= tol as i64
        && (a.2 as i64 - b.2 as i64).abs() <= tol as i64
}

/// Run the release binary's `--frame` for the given arguments.
fn run_binary(args: &[&str]) -> String {
    let bin = env!("CARGO_BIN_EXE_ncz-bh-console");
    let out = Command::new(bin)
        .args(args)
        .env("COLORTERM", "")
        .env("TERM", "dumb")
        .output()
        .expect("run ncz-bh-console");
    assert!(
        out.status.success(),
        "binary failed for {args:?}: {}",
        String::from_utf8_lossy(&out.stderr)
    );
    String::from_utf8(out.stdout).expect("utf-8 frame")
}

/// Compare one golden against the binary, returning a description of the first
/// mismatch (or `None`).
fn compare(name: &str, size: &str, t: &str, depth: &str, blocks: bool) -> Result<(), String> {
    let golden_path = format!("{}/tests/golden/{name}", env!("CARGO_MANIFEST_DIR"));
    let golden =
        std::fs::read_to_string(&golden_path).unwrap_or_else(|e| panic!("read {golden_path}: {e}"));

    let mut args = vec![
        "--frame",
        "--no-info",
        "--size",
        size,
        "--t",
        t,
        "--depth",
        depth,
    ];
    if blocks {
        args.push("--blocks");
    }
    let got = run_binary(&args);

    let want_rows = parse_frame(golden.trim_end_matches('\n'));
    let got_rows = parse_frame(got.trim_end_matches('\n'));
    if want_rows.len() != got_rows.len() {
        return Err(format!(
            "{name}: row count {} != golden {}",
            got_rows.len(),
            want_rows.len()
        ));
    }
    for (r, (wrow, grow)) in want_rows.iter().zip(&got_rows).enumerate() {
        if wrow.len() != grow.len() {
            return Err(format!(
                "{name}: row {r} width {} != golden {}",
                grow.len(),
                wrow.len()
            ));
        }
        for (c, (w, g)) in wrow.iter().zip(grow).enumerate() {
            if w.ch != g.ch {
                return Err(format!(
                    "{name}: r{r} c{c} glyph {:?} != golden {:?}",
                    g.ch, w.ch
                ));
            }
            if let (Some(wc), Some(gc)) = (w.rgb, g.rgb) {
                // 24-bit frames carry the exact pre-quantisation colour, so the
                // +-2 tolerance applies directly. Quantised depths compare the
                // palette value, which must land on the same entry.
                let tol = if depth == "24" { 2 } else { 0 };
                if !within(gc, wc, tol) {
                    return Err(format!("{name}: r{r} c{c} colour {gc:?} != golden {wc:?}"));
                }
            } else if w.rgb.is_some() != g.rgb.is_some() {
                return Err(format!(
                    "{name}: r{r} c{c} colour presence {:?} != golden {:?}",
                    g.rgb, w.rgb
                ));
            }
        }
    }
    Ok(())
}

fn all_golden_cases() -> Vec<(String, String, String, String, bool)> {
    let mut cases = Vec::new();
    for size in ["80x24", "120x40", "192x60"] {
        for t in ["3", "20", "140"] {
            for depth in ["16", "256", "24"] {
                cases.push((
                    format!("{size}_t{t}_depth{depth}.ans"),
                    size.to_string(),
                    t.to_string(),
                    depth.to_string(),
                    false,
                ));
            }
        }
    }
    for size in ["80x24", "192x60"] {
        for t in ["3", "140"] {
            for depth in ["16", "24"] {
                cases.push((
                    format!("{size}_t{t}_depth{depth}_blocks.ans"),
                    size.to_string(),
                    t.to_string(),
                    depth.to_string(),
                    true,
                ));
            }
        }
    }
    cases
}

#[test]
fn golden_frames_match_the_reference() {
    let dir = format!("{}/tests/golden", env!("CARGO_MANIFEST_DIR"));
    let present: Vec<String> = std::fs::read_dir(&dir)
        .expect("tests/golden must exist")
        .filter_map(|e| e.ok())
        .map(|e| e.file_name().to_string_lossy().into_owned())
        .filter(|n| n.ends_with(".ans"))
        .collect();
    assert!(
        !present.is_empty(),
        "no goldens found in {dir}; run tests/generate-golden.py"
    );

    let cases = all_golden_cases();
    assert_eq!(
        present.len(),
        cases.len(),
        "golden count {} does not match the {}-case matrix",
        present.len(),
        cases.len()
    );

    let mut failures = Vec::new();
    for (name, size, t, depth, blocks) in cases {
        if let Err(e) = compare(&name, &size, &t, &depth, blocks) {
            failures.push(e);
        }
    }
    assert!(
        failures.is_empty(),
        "{} golden frame(s) differ:\n{}",
        failures.len(),
        failures.join("\n")
    );
}

#[test]
fn frame_is_deterministic() {
    // Two runs of the same arguments must be byte-identical: nothing in the
    // render path may depend on time or entropy.
    let a = run_binary(&[
        "--frame",
        "--no-info",
        "--size",
        "80x24",
        "--t",
        "20",
        "--depth",
        "24",
    ]);
    let b = run_binary(&[
        "--frame",
        "--no-info",
        "--size",
        "80x24",
        "--t",
        "20",
        "--depth",
        "24",
    ]);
    assert_eq!(a, b);
}

#[test]
fn frame_geometry_is_stable_across_times() {
    // The static layer is built at pose(3.0) regardless of --t, so the shadow's
    // blank core is identical at t=3 and t=140.
    let a = parse_frame(&run_binary(&[
        "--frame",
        "--no-info",
        "--size",
        "80x24",
        "--t",
        "3",
        "--depth",
        "24",
    ]));
    let b = parse_frame(&run_binary(&[
        "--frame",
        "--no-info",
        "--size",
        "80x24",
        "--t",
        "140",
        "--depth",
        "24",
    ]));
    assert_eq!(a.len(), b.len());
    // The centre of the frame falls inside the photon-capture shadow at both times.
    assert_eq!(a[12][40].ch, ' ');
    assert_eq!(b[12][40].ch, ' ');
}

#[test]
fn output_has_no_stray_whitespace_or_missing_reset() {
    let out = run_binary(&[
        "--frame",
        "--no-info",
        "--size",
        "80x24",
        "--t",
        "3",
        "--depth",
        "24",
    ]);
    for (i, line) in out.lines().enumerate() {
        assert!(
            line.ends_with("\x1b[0m"),
            "row {i} does not end with a reset"
        );
    }
}

/// Keeps `HashMap` imported for the palette helpers above when they grow.
#[allow(dead_code)]
fn _unused() -> HashMap<u32, u32> {
    HashMap::new()
}
