//! ncz-bh-console: a colour ASCII black hole for text consoles (burn-in screensaver).
//!
//! This is a from-scratch Rust port of `../ncz_bh_console.py`, which is the
//! specification oracle: the renders must match it cell for cell. See
//! `tools/bh-console/PORT-SPEC.md` and the `README.md` beside this file.
//!
//!   ncz-bh-console                 run until a key is pressed
//!   ncz-bh-console --idle SECONDS  exit after SECONDS (for a service)
//!   ncz-bh-console --frame         print one frame as ANSI and exit (preview / test)
//!   ncz-bh-console --bench         report CPU seconds per simulated 120 s and exit
//!   options: --fps N (default 2)  --depth 16|256|24  --blocks  --size COLSxROWS
//!            --no-info  --t SECONDS (with --frame; default 3)

mod color;
mod info;
mod math;
mod scene;
mod term;

use std::process::ExitCode;

/// Parsed command line.
pub struct Args {
    pub frame: bool,
    pub bench: bool,
    pub idle: Option<f64>,
    pub fps: f64,
    pub depth: Option<u16>,
    pub blocks: bool,
    pub size: Option<(usize, usize)>,
    pub info: bool,
    pub t: f64,
}

impl Args {
    fn parse(argv: &[String]) -> Self {
        let has = |flag: &str| argv.iter().any(|a| a == flag);
        let value_of = |flag: &str| -> Option<String> {
            argv.iter()
                .position(|a| a == flag)
                .and_then(|i| argv.get(i + 1))
                .cloned()
        };
        Args {
            frame: has("--frame"),
            bench: has("--bench"),
            idle: value_of("--idle").and_then(|v| v.parse().ok()),
            fps: value_of("--fps")
                .and_then(|v| v.parse::<f64>().ok())
                .map(|f| f.max(0.2))
                .unwrap_or(2.0),
            depth: value_of("--depth").and_then(|v| v.parse::<u16>().ok()),
            blocks: has("--blocks"),
            size: value_of("--size").and_then(|v| {
                let (c, r) = v.split_once('x')?;
                Some((c.parse().ok()?, r.parse().ok()?))
            }),
            info: !has("--no-info"),
            t: value_of("--t")
                .and_then(|v| v.parse::<f64>().ok())
                .unwrap_or(3.0),
        }
    }
}

fn main() -> ExitCode {
    let argv: Vec<String> = std::env::args().skip(1).collect();
    let args = Args::parse(&argv);

    // Renice as early as possible: it costs nothing and keeps the console calm.
    // SAFETY: `nice` has no memory effects.
    unsafe {
        libc::nice(19);
    }

    // The reference reads the depth from the environment first, then lets
    // `--depth` override it; only 16, 256 and 24 are meaningful, and anything
    // else falls back to the 16-colour path.
    let depth = args.depth.unwrap_or_else(color::detect_depth);

    let (cols, rows) = args.size.unwrap_or_else(term::terminal_size);

    let ramp: &'static [u8] = if args.blocks {
        math::RAMP_BLOCKS
    } else {
        math::RAMP
    };

    if args.frame {
        run_frame(&args, cols, rows, ramp, depth);
        return ExitCode::SUCCESS;
    }
    if args.bench {
        run_bench(&args, cols, rows, ramp, depth);
        return ExitCode::SUCCESS;
    }
    run_interactive(&args, cols, rows, ramp, depth)
}

/// Build a scene at a `pose()` tuple.
fn build_at(sc: &mut scene::Scene, p: (f64, f64, f64)) {
    sc.build(p.0, p.1, p.2);
}

/// `--frame`: one ANSI frame on stdout, exit.
fn run_frame(a: &Args, cols: usize, rows: usize, ramp: &'static [u8], depth: u16) {
    let orbit = math::OrbitTable::build();
    let mut sc = scene::Scene::new(cols, rows, ramp, &orbit);
    // The reference always builds at `pose(3.0)`, whatever `--t` says.
    build_at(&mut sc, scene::pose(3.0));
    let mut grid = sc.frame(a.t);
    let lines = if a.info {
        info::live_lines()
    } else {
        Vec::new()
    };
    scene::overlay_info(&mut grid, &lines, scene::ANCHORS[0], (1, 0), cols, rows);
    println!("{}", scene::to_ansi(&grid, depth));
}

/// `--bench`: simulate 120 s and report CPU seconds used.
fn run_bench(a: &Args, cols: usize, rows: usize, ramp: &'static [u8], depth: u16) {
    let orbit = math::OrbitTable::build();
    let mut sc = scene::Scene::new(cols, rows, ramp, &orbit);
    let mut cur_pose = scene::pose(3.0);
    build_at(&mut sc, cur_pose);
    let mut lines = if a.info {
        info::live_lines()
    } else {
        Vec::new()
    };
    let mut out = color::Output::new(depth);
    let c0 = cpu_seconds();
    let mut t = 0.0f64;
    let mut frames: u64 = 0;
    let mut builds: u64 = 0;
    while t < 120.0 {
        let p = scene::pose(t);
        if p != cur_pose {
            cur_pose = p;
            build_at(&mut sc, p);
            builds += 1;
        }
        let mut grid = sc.frame(t);
        if frames.is_multiple_of(20) && a.info {
            lines = info::live_lines();
        }
        scene::overlay_info(&mut grid, &lines, scene::ANCHORS[0], (1, 0), cols, rows);
        out.draw(&grid);
        frames += 1;
        t += 1.0 / a.fps;
    }
    let cpu = cpu_seconds() - c0;
    println!(
        "{frames} frames, {builds} pose rebuilds over 120 simulated s: {cpu:.2} CPU-s  \
         ->  {:.2}% of one core at {:.1} fps",
        100.0 * cpu / 120.0,
        a.fps
    );
}

/// The live screensaver loop.
fn run_interactive(
    a: &Args,
    mut cols: usize,
    mut rows: usize,
    ramp: &'static [u8],
    depth: u16,
) -> ExitCode {
    let orbit = math::OrbitTable::build();
    let mut term = match term::RawTerm::enter() {
        Ok(t) => t,
        Err(e) => {
            eprintln!("ncz-bh-console: cannot use this terminal: {e}");
            return ExitCode::FAILURE;
        }
    };
    let mut sc = scene::Scene::new(cols, rows, ramp, &orbit);
    let mut cur_pose = scene::pose(3.0);
    build_at(&mut sc, cur_pose);
    let mut out = color::Output::new(depth);
    let mut lines: Vec<info::InfoLine> = if a.info {
        info::live_lines()
    } else {
        Vec::new()
    };

    let start = std::time::Instant::now();
    let mut last_info = 0.0f64;
    let mut last_anchor = 0.0f64;
    let mut anchor_i = 0usize;
    let mut jitter = (1usize, 0usize);

    loop {
        if term.should_quit() {
            break;
        }
        let t = start.elapsed().as_secs_f64();
        let p = scene::pose(t + 3.0);
        if p != cur_pose {
            cur_pose = p;
            build_at(&mut sc, p);
        }
        if a.info && t - last_info > 20.0 {
            lines = info::live_lines();
            last_info = t;
        }
        if t - last_anchor > 90.0 {
            // Drift the panel to another corner.
            anchor_i = (anchor_i + 1) % 4;
            jitter = ((t as usize) % 4, ((t / 7.0) as usize) % 2);
            last_anchor = t;
        }
        let mut grid = sc.frame(t);
        scene::overlay_info(
            &mut grid,
            &lines,
            scene::ANCHORS[anchor_i],
            jitter,
            cols,
            rows,
        );
        term.write_all(&out.draw(&grid));

        let frame = std::time::Duration::from_secs_f64(1.0 / a.fps);
        // Wait for a key, a resize or the frame deadline -- whichever is first.
        if term.wait(frame) {
            break; // a key was pressed, or a fatal signal arrived
        }
        if let Some(idle) = a.idle {
            if t > idle {
                break;
            }
        }
        if let Some((nc, nr)) = term.take_resize() {
            cols = nc;
            rows = nr;
            sc = scene::Scene::new(cols, rows, ramp, &orbit);
            cur_pose = scene::pose(t + 3.0);
            build_at(&mut sc, cur_pose);
            out = color::Output::new(depth);
        }
    }
    // `term` restores the terminal in its `Drop`, including on signals.
    ExitCode::SUCCESS
}

/// `time.process_time()`: CPU time of this process, user + system.
fn cpu_seconds() -> f64 {
    // SAFETY: `getrusage` only writes into the struct we hand it.
    unsafe {
        let mut ru: libc::rusage = std::mem::zeroed();
        if libc::getrusage(libc::RUSAGE_SELF, &mut ru) != 0 {
            return 0.0;
        }
        let user = ru.ru_utime.tv_sec as f64 + ru.ru_utime.tv_usec as f64 / 1e6;
        let sys = ru.ru_stime.tv_sec as f64 + ru.ru_stime.tv_usec as f64 / 1e6;
        user + sys
    }
}
