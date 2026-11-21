//! ncz-console-saver: Magnetar Server console screen-saver daemon.
//!
//! Watches console idleness (evdev input events; logind IdleHint or tty atime
//! as fallbacks), honours the inhibitors, and runs `ncz-bh-console` on a free
//! virtual console (never a serial console, never an occupied VT). On ANY
//! input event the saver is killed by its exact PID, the original VT is
//! restored and the console mode/cursor/colours are reset. Repeated saver
//! failures back off and then the daemon stays off and logs once.
//!
//! The daemon also owns kernel blanking while armed: `consoleblank` is raised
//! so the saver runs first and the kernel blank is only a last-resort backstop.

use ncz_console_saver::config::{Colour, Config, Grid};
use ncz_console_saver::input::{DeviceSet, SpinGuard, INPUT_DIR, MIN_WAIT};
use ncz_console_saver::state::{Action, Inhibitors, Phase, SaverState};
use ncz_console_saver::vt::{self, FreeVt, SystemVtLayer, VtLayer};

use std::os::fd::{AsRawFd, FromRawFd, OwnedFd, RawFd};
use std::os::unix::process::CommandExt;
use std::path::{Path, PathBuf};
use std::process::{Child, Command, ExitCode};
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::{Duration, UNIX_EPOCH};

const LOG: &str = "[ncz-console-saver]";
/// Hard cap handed to ncz-bh-console so a dead daemon cannot leave it forever.
const SAVER_HARD_CAP_SECS: u64 = 86_400;
/// Kernel blank backstop while the saver is armed (seconds).
const BLANK_ARMED_SECS: &str = "1800";
/// The ncz test lease that suppresses the saver (fleet-ops lease-aware
/// blanking contract, hv/ncz-lt-lease-aware-blank-20261108).
const LEASE_PATH: &str = "/run/ncz/test-lease";

// ---------------------------------------------------------------------------
// uapi bits the libc crate does not expose (linux/vt.h, linux/kd.h)
// ---------------------------------------------------------------------------

#[allow(non_camel_case_types)]
mod sys {
    pub type Vt = u16;
    // linux/vt.h ioctl numbers are the 'V' (0x56) family. The earlier
    // 0x4B0x values were the 'K' (kd.h) prefix and always failed with
    // ENOTTY, so vt_get_active() returned None on every kernel and the
    // daemon exited "cannot query the active VT" (c369 gate finding).
    pub const VT_OPENQRY: libc::c_ulong = 0x5600;
    pub const VT_GETSTATE: libc::c_ulong = 0x5603;
    pub const VT_ACTIVATE: libc::c_ulong = 0x5606;
    pub const VT_WAITACTIVE: libc::c_ulong = 0x5607;
    pub const KDSETMODE: libc::c_ulong = 0x4B3A;
    pub const KDGETMODE: libc::c_ulong = 0x4B3B;
    pub const KD_TEXT: libc::c_int = 0x00;
    #[repr(C)]
    #[derive(Default)]
    pub struct VtStat {
        pub v_active: Vt,
        pub v_signal: Vt,
        pub v_state: Vt,
    }
}

static STOP: AtomicBool = AtomicBool::new(false);

extern "C" fn on_signal(_sig: libc::c_int) {
    STOP.store(true, Ordering::SeqCst);
}

// ---------------------------------------------------------------------------
// Small system probes
// ---------------------------------------------------------------------------

fn monotonic() -> u64 {
    // SAFETY: clock_gettime only writes into the timespec we pass.
    unsafe {
        let mut ts: libc::timespec = std::mem::zeroed();
        libc::clock_gettime(libc::CLOCK_MONOTONIC, &mut ts);
        ts.tv_sec as u64
    }
}

/// Flags every tty/device open in the daemon carries: a tty must never
/// become this daemon's controlling terminal (`O_NOCTTY` — otherwise a
/// daemon started without a session leader (e.g. from a shell, not under
/// systemd) would take the console away from the operator on the first
/// `open("/dev/tty0")`), and the fd must never leak into a spawned child
/// (`O_CLOEXEC`; the saver child gets its own tty via `pre_exec`).
const DEV_OPEN_FLAGS: libc::c_int = libc::O_NOCTTY | libc::O_CLOEXEC;

/// Open a device path with [`DEV_OPEN_FLAGS`] plus `flags`.
fn open_dev(path: &Path, flags: libc::c_int) -> Option<OwnedFd> {
    let cpath =
        std::ffi::CString::new(std::os::unix::ffi::OsStrExt::as_bytes(path.as_os_str())).ok()?;
    // SAFETY: open returns -1 or a fresh fd we own.
    let fd = unsafe { libc::open(cpath.as_ptr(), flags | DEV_OPEN_FLAGS, 0 as libc::c_uint) };
    if fd < 0 {
        None
    } else {
        Some(unsafe { OwnedFd::from_raw_fd(fd) })
    }
}

/// Open a tty/device path read+write (never blocking, never the ctty, never
/// inherited by a child).
fn open_rw(path: &Path) -> Option<OwnedFd> {
    open_dev(path, libc::O_RDWR | libc::O_NONBLOCK)
}

/// Write raw bytes to a tty fd (one `write(2)`; the escape sequences are
/// short and the console driver accepts them whole).
fn write_fd(fd: RawFd, bytes: &[u8]) {
    // SAFETY: writing from our own slice to our own fd.
    unsafe {
        libc::write(fd, bytes.as_ptr() as *const _, bytes.len());
    }
}

/// `/dev/tty{vt}`.
fn tty_path(vt: u8) -> PathBuf {
    PathBuf::from(format!("/dev/tty{vt}"))
}

/// Open the VT control device (/dev/tty0); None where the ioctls are
/// unavailable (containers, serial-only boxes).
fn open_tty0() -> Option<OwnedFd> {
    open_dev(Path::new("/dev/tty0"), libc::O_RDWR)
}

fn vt_get_active(tty0: &OwnedFd) -> Option<u8> {
    // SAFETY: VT_GETSTATE fills the vt_stat we pass.
    unsafe {
        let mut st: sys::VtStat = std::mem::zeroed();
        if libc::ioctl(tty0.as_raw_fd(), sys::VT_GETSTATE, &mut st) == 0 {
            Some(st.v_active as u8)
        } else {
            None
        }
    }
}

/// The kernel's unused-VT query: never force an occupied console.
fn vt_open_query(tty0: &OwnedFd) -> Option<u8> {
    // SAFETY: VT_OPENQRY writes one int through the pointer we pass.
    unsafe {
        let mut n: libc::c_int = 0;
        if libc::ioctl(tty0.as_raw_fd(), sys::VT_OPENQRY, &mut n) == 0 && n > 0 {
            Some(n as u8)
        } else {
            None
        }
    }
}

fn vt_activate_wait(tty0: &OwnedFd, vt: u8) -> std::io::Result<()> {
    // SAFETY: both ioctls take the VT number by value.
    unsafe {
        if libc::ioctl(tty0.as_raw_fd(), sys::VT_ACTIVATE, vt as libc::c_int) != 0 {
            return Err(std::io::Error::last_os_error());
        }
        if libc::ioctl(tty0.as_raw_fd(), sys::VT_WAITACTIVE, vt as libc::c_int) != 0 {
            return Err(std::io::Error::last_os_error());
        }
    }
    Ok(())
}

fn kd_mode(fd: libc::c_int) -> Option<libc::c_int> {
    // SAFETY: KDGETMODE writes one int through the pointer we pass.
    unsafe {
        let mut mode: libc::c_int = 0;
        if libc::ioctl(fd, sys::KDGETMODE, &mut mode) == 0 {
            Some(mode)
        } else {
            None
        }
    }
}

fn kd_text(fd: libc::c_int) {
    // SAFETY: KDSETMODE takes the mode by value.
    unsafe {
        libc::ioctl(fd, sys::KDSETMODE, sys::KD_TEXT);
    }
}

fn vt_size(fd: libc::c_int) -> Option<(usize, usize)> {
    // SAFETY: TIOCGWINSZ fills the winsize we pass.
    unsafe {
        let mut ws: libc::winsize = std::mem::zeroed();
        if libc::ioctl(fd, libc::TIOCGWINSZ, &mut ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0 {
            Some((ws.ws_col as usize, ws.ws_row as usize))
        } else {
            None
        }
    }
}

/// Idle source 1: evdev input devices. Any readable event = activity.
/// The hotplug-aware [`DeviceSet`] (open/dev bookkeeping, rescan, spin
/// backstop) lives in the library so the tests can drive it with
/// socketpair/pipe fds; see `input.rs`.
fn open_evdev() -> DeviceSet {
    DeviceSet::open_all()
}

/// Idle source 2: logind. Busy when any session reports IdleHint=no.
fn logind_busy() -> Option<bool> {
    let out = Command::new("loginctl")
        .args(["list-sessions", "--no-legend"])
        .output()
        .ok()?;
    if !out.status.success() {
        return None;
    }
    let mut saw = false;
    for line in String::from_utf8_lossy(&out.stdout).lines() {
        let mut cols = line.split_whitespace();
        let Some(id) = cols.next() else { continue };
        if id == "SESSION" {
            continue;
        }
        let hint = Command::new("loginctl")
            .args(["show-session", id, "-p", "IdleHint", "--value"])
            .output()
            .ok()?;
        if !hint.status.success() {
            continue;
        }
        saw = true;
        if String::from_utf8_lossy(&hint.stdout).trim() == "no" {
            return Some(true);
        }
    }
    if saw {
        Some(false)
    } else {
        None
    }
}

/// Idle source 3: atime of the VT device (serial-only boxes).
fn tty_atime(path: &Path) -> Option<u64> {
    let md = std::fs::metadata(path).ok()?;
    let d = md.accessed().ok()?.duration_since(UNIX_EPOCH).ok()?;
    Some(d.as_secs())
}

/// Does one inhibitor record (logind's key=value text) block arming the saver?
/// Only an explicit MODE=block on sleep / lid-switch blocks; the MODE=delay
/// records every NetworkManager-style client holds for the whole session do
/// not (they only mean "give me a moment when suspend actually happens").
fn inhibitor_record_blocks(text: &str) -> bool {
    let what = text.lines().find(|l| l.starts_with("WHAT="));
    let mode = text.lines().find(|l| l.starts_with("MODE="));
    if let (Some(w), Some(m)) = (what, mode) {
        m == "MODE=block" && (w == "WHAT=sleep" || w == "WHAT=handle-lid-switch")
    } else {
        false
    }
}

/// A sleep/suspend inhibitor held under systemd's inhibitor directory.
/// Only regular files carry the record: logind keeps a `.ref` FIFO per lock
/// (the record's own FIFO= line names it) to track the client, and reading a
/// FIFO with no writer blocks FOREVER -- which froze the tick loop (saver
/// never armed) and made SIGTERM unkillable until systemd's SIGKILL
/// (2026-11-11 KVM gate root cause).
fn suspend_inhibitor_held_in(dir: &Path) -> bool {
    if let Ok(entries) = std::fs::read_dir(dir) {
        for e in entries.flatten() {
            let is_regular = e.metadata().map(|md| md.is_file()).unwrap_or(false);
            if !is_regular {
                continue;
            }
            if let Ok(text) = std::fs::read_to_string(e.path()) {
                if inhibitor_record_blocks(&text) {
                    return true;
                }
            }
        }
    }
    false
}

/// A sleep/suspend inhibitor held under systemd's inhibitor directory.
fn suspend_inhibitor_held() -> bool {
    suspend_inhibitor_held_in(Path::new("/run/systemd/inhibit"))
}

/// The ncz test lease (fleet-ops lease-aware blanking contract).
fn lease_held() -> bool {
    Path::new(LEASE_PATH).exists()
}

// ---------------------------------------------------------------------------
// Saver process management
// ---------------------------------------------------------------------------

/// Spawn ncz-bh-console as a fresh session leader with the target VT as its
/// controlling terminal, so the returned child is the saver's exact PID.
fn spawn_saver(vt: u8, argv: &[String]) -> std::io::Result<Child> {
    let tty = std::ffi::CString::new(format!("/dev/tty{vt}")).unwrap();
    let mut cmd = Command::new(&argv[0]);
    cmd.args(&argv[1..])
        .env("TERM", "linux")
        .stdin(std::process::Stdio::null())
        .stdout(std::process::Stdio::null())
        .stderr(std::process::Stdio::null());
    unsafe {
        cmd.pre_exec(move || {
            if libc::setsid() < 0 {
                return Err(std::io::Error::last_os_error());
            }
            // O_NOCTTY: `setsid` above made us session leader, and an
            // O_RDWR tty open would grab the ctty implicitly; the explicit
            // TIOCSCTTY below is the grab we want, with its error checked.
            let fd = libc::open(tty.as_ptr(), libc::O_RDWR | libc::O_NOCTTY);
            if fd < 0 {
                return Err(std::io::Error::last_os_error());
            }
            if libc::ioctl(fd, libc::TIOCSCTTY, 0) < 0 {
                return Err(std::io::Error::last_os_error());
            }
            for std_fd in [0, 1, 2] {
                if libc::dup2(fd, std_fd) < 0 {
                    return Err(std::io::Error::last_os_error());
                }
            }
            if fd > 2 {
                libc::close(fd);
            }
            Ok(())
        });
    }
    cmd.spawn()
}

/// Kill the saver by its exact PID, reap it and reset its VT to sane state.
fn kill_and_restore(child: &mut Child, saver_vt: u8, orig_vt: u8, tty0: &OwnedFd) {
    let _ = child.kill(); // SIGKILL to the exact PID
    let _ = child.wait();
    reset_vt(saver_vt);
    let _ = vt_activate_wait(tty0, orig_vt);
    reset_vt(orig_vt);
}

fn reset_vt(vt: u8) {
    if let Some(fd) = open_rw(&tty_path(vt)) {
        kd_text(fd.as_raw_fd());
        // Reset SGR + cursor: no stuck colours, no hidden cursor.
        write_fd(fd.as_raw_fd(), b"\x1b[0m\x1b[?25h");
    }
}

/// Build the ncz-bh-console command line from the configuration and the
/// target VT (grid auto = the VT's own stty size; colour auto = the console's
/// own $TERM detection).
fn saver_argv(vt: u8, cfg: &Config) -> Vec<String> {
    let mut argv = vec!["ncz-bh-console".to_string()];
    argv.push("--idle".into());
    argv.push(SAVER_HARD_CAP_SECS.to_string());
    match cfg.grid {
        Grid::Fixed(cols, rows) => {
            argv.push("--size".into());
            argv.push(format!("{cols}x{rows}"));
        }
        Grid::Auto => {
            if let Some(fd) = open_rw(&tty_path(vt)) {
                if let Some((cols, rows)) = vt_size(fd.as_raw_fd()) {
                    argv.push("--size".into());
                    argv.push(format!("{cols}x{rows}"));
                }
            }
        }
    }
    if let Some(d) = match cfg.colour {
        Colour::C16 => Some("16"),
        Colour::C256 => Some("256"),
        Colour::C24 => Some("24"),
        Colour::Auto => None,
    } {
        argv.push("--depth".into());
        argv.push(d.into());
    }
    // scene: reserved; the console currently has a single black-hole scene
    // and ignores unknown flags, so a non-default scene is passed through.
    if cfg.scene != "blackhole" {
        argv.push("--scene".into());
        argv.push(cfg.scene.clone());
    }
    argv
}

/// consoleblank is owned by the daemon while armed: raise it so the kernel
/// blank is only a last-resort backstop behind the saver.
fn consoleblank_set(value: &str) -> Option<String> {
    let p = PathBuf::from("/sys/module/kernel/parameters/consoleblank");
    let old = std::fs::read_to_string(&p).ok()?.trim().to_string();
    std::fs::write(&p, value).ok()?;
    Some(old)
}

/// The kernel blank timer is not poked by the saver's text output, so a
/// saver that runs longer than the backstop was blanked mid-animation. Set
/// the blank interval through the console escape (ESC [ 9 ; minutes ], global,
/// 0 = off) on a VT, and unblank, so the saver stays visible while it runs
/// and the backstop is re-armed when it ends.
fn blank_interval_set(vt: u8, minutes: u32) {
    if let Some(f) = open_dev(&tty_path(vt), libc::O_WRONLY) {
        write_fd(
            f.as_raw_fd(),
            format!("\x1b[9;{minutes}m\x1b[13]").as_bytes(),
        );
    }
}

/// Current kernel blank interval in seconds (0 = off).
fn kernel_blank_secs() -> Option<u64> {
    std::fs::read_to_string("/sys/module/kernel/parameters/consoleblank")
        .ok()?
        .trim()
        .parse()
        .ok()
}

/// Backstop re-armed when no saver is running (minutes).
fn blank_backstop_minutes() -> u32 {
    secs_to_blank_minutes(BLANK_ARMED_SECS)
}

/// Seconds to the console's ESC[9;n] minutes: rounded up and clamped to 1..=60
/// (the escape's own range), so a backstop is never converted into "off" (0).
fn secs_to_blank_minutes(secs: &str) -> u32 {
    secs.parse::<u32>()
        .map(|s| s.div_ceil(60).clamp(1, 60))
        .unwrap_or(30)
}

// ---------------------------------------------------------------------------
// Action execution
// ---------------------------------------------------------------------------

/// What a saver spawn produced. Production gets the real child; the tests
/// substitute a recording fake so the failover logic is exercised without a
/// console or a hardware spawn.
enum Spawned {
    Child(Child),
    /// A scripted success: the tests only need "a saver is up on this VT".
    #[cfg_attr(not(test), allow(dead_code))]
    Fake(u32),
}

/// Spawns the saver on `vt`. Production is [`spawn_saver`]; the tests
/// record every VT an attempt targets and script the outcome.
trait Spawner {
    fn spawn(&mut self, vt: u8, argv: &[String]) -> std::io::Result<Spawned>;
}

fn spawn_saver_fn(vt: u8, argv: &[String]) -> std::io::Result<Spawned> {
    spawn_saver(vt, argv).map(Spawned::Child)
}

impl<F> Spawner for F
where
    F: FnMut(u8, &[String]) -> std::io::Result<Spawned>,
{
    fn spawn(&mut self, vt: u8, argv: &[String]) -> std::io::Result<Spawned> {
        (self)(vt, argv)
    }
}

/// Execute one state-machine action; returns follow-up actions (e.g. a failed
/// spawn reports a crash to the state machine via the next tick's queue).
///
/// `pick` is the verified-free VT list (chosen VT + failover remainder):
/// a spawn failure on the chosen VT records that VT, marks it unusable for
/// this run and moves the saver attempt to the next verified-free candidate
/// immediately, in the same drain pass; only when no candidate remains does
/// the failure count globally toward `max_failures` (one count, then the
/// back-off / stay-off path).
struct Exec<'a> {
    child: &'a mut Option<Child>,
    cfg: &'a Config,
    pick: &'a mut Option<FreeVt>,
    orig_vt: u8,
    tty0: &'a OwnedFd,
    layer: &'a mut dyn VtLayer,
    state: &'a mut SaverState,
    /// VTs that failed to start in this run: never retried until the next
    /// arm attempt rebuilds the candidate list.
    failed_vts: &'a mut Vec<u8>,
    /// Set when this pass ended with a live saver child.
    started: &'a mut bool,
}

/// A re-borrow of the executor's layer so the generic `pick_free_vt` can be
/// called through the object-safe trait reference.
struct LayerRef<'a>(&'a mut dyn VtLayer);

impl VtLayer for LayerRef<'_> {
    fn openqry_count(&mut self) -> Option<u8> {
        self.0.openqry_count()
    }
    fn vt_available(&mut self, vt: u8) -> bool {
        self.0.vt_available(vt)
    }
    fn current_vt(&mut self) -> Option<u8> {
        self.0.current_vt()
    }
    fn set_current_vt(&mut self, vt: u8) {
        self.0.set_current_vt(vt)
    }
    fn clear_current_vt(&mut self) {
        self.0.clear_current_vt()
    }
}

/// Pick the next verified-free candidate that has not already failed in
/// this run, starting from `from` (the remaining candidates after a
/// failure). Returns `None` when every candidate is used up.
fn next_candidate(
    pick: &mut Option<FreeVt>,
    from: &[u8],
    failed: &[u8],
    layer: &mut dyn VtLayer,
) -> Option<u8> {
    for vt in from.iter().copied() {
        if failed.contains(&vt) {
            continue;
        }
        if !layer.vt_available(vt) {
            // No longer free (a getty grabbed it): it is not a candidate
            // any more, so it must not fail again either.
            continue;
        }
        *pick = Some(FreeVt {
            vt,
            remaining: from.iter().copied().filter(|&v| v != vt).collect(),
        });
        return Some(vt);
    }
    None
}

fn run_action(act: Action, x: Exec<'_>, spawner: &mut dyn Spawner) -> Vec<Action> {
    match act {
        Action::StartSaver => {
            if x.failed_vts.is_empty() {
                *x.pick = vt::pick_free_vt(&mut LayerRef(x.layer));
            }
            let Some(cur) = x.pick.clone() else {
                x.layer.clear_current_vt();
                return x
                    .state
                    .on_start_failed(monotonic(), 0, &[], "no verified-free VT")
                    .into_iter()
                    .filter(|a| !matches!(a, Action::StartFailed { .. }))
                    .collect();
            };
            x.layer.set_current_vt(cur.vt);
            let argv = saver_argv(cur.vt, x.cfg);
            match spawner.spawn(cur.vt, &argv) {
                Ok(Spawned::Child(c)) => {
                    let _ = vt_activate_wait(x.tty0, cur.vt);
                    println!(
                        "{LOG} saver started pid={} on vt{}: {argv:?}",
                        c.id(),
                        cur.vt
                    );
                    *x.child = Some(c);
                    blank_interval_set(cur.vt, 0);
                    *x.started = true;
                    Vec::new()
                }
                Ok(Spawned::Fake(pid)) => {
                    println!("{LOG} saver started pid={pid} on vt{}: {argv:?}", cur.vt);
                    *x.started = true;
                    Vec::new()
                }
                Err(e) => {
                    eprintln!("{LOG} failed to start the saver on vt{}: {e}", cur.vt);
                    // Record the VT as unusable for this run, then hand the
                    // decision to the state machine with the list of
                    // candidates that are still left: a local failure (more
                    // candidates) yields Action::StartFailed with no count,
                    // and only the last one counts globally.
                    if !x.failed_vts.contains(&cur.vt) {
                        x.failed_vts.push(cur.vt);
                    }
                    let left = cur.without_first();
                    let acts = x
                        .state
                        .on_start_failed(monotonic(), cur.vt, &left, &e.to_string());
                    if left.is_empty() {
                        // Nothing left to try: leave Savering with the
                        // recovery actions (RestoreVt, plus LogOff once) so
                        // the daemon is never left "savering" with no child.
                        x.layer.clear_current_vt();
                        *x.pick = None;
                        x.failed_vts.clear();
                        return acts
                            .into_iter()
                            .filter(|a| !matches!(a, Action::StartFailed { .. }))
                            .collect();
                    }
                    acts
                }
            }
        }
        Action::KillSaver => {
            if let Some(mut c) = x.child.take() {
                let saver_vt = x.layer.current_vt().unwrap_or(x.orig_vt);
                println!(
                    "{LOG} input seen; killing saver pid={} and restoring vt{}",
                    c.id(),
                    x.orig_vt
                );
                kill_and_restore(&mut c, saver_vt, x.orig_vt, x.tty0);
                blank_interval_set(x.orig_vt, blank_backstop_minutes());
            }
            Vec::new()
        }
        Action::RestoreVt => {
            let _ = vt_activate_wait(x.tty0, x.orig_vt);
            Vec::new()
        }
        Action::LogOff => {
            eprintln!("{LOG} the saver failed repeatedly; staying off and re-arming automatically");
            Vec::new()
        }
        Action::StartFailed { vt, reason } => {
            // A local start failure (recorded by StartSaver). Fail over
            // NOW, in this same pass: the failed VT is unusable for this
            // run, so pick the next verified-free candidate and retry it
            // immediately. This is the branch that used to do nothing and
            // left the daemon wedged in Phase::Savering with no child.
            eprintln!("{LOG} start failed on vt{vt}: {reason}; trying the next free VT");
            let from = x
                .pick
                .as_ref()
                .map(|p| p.without_first())
                .unwrap_or_default();
            match next_candidate(x.pick, &from, x.failed_vts, x.layer) {
                Some(_) => vec![Action::StartSaver],
                None => {
                    // Every candidate has been tried: one global failure.
                    eprintln!("{LOG} no verified-free VT left to try; counting a global failure");
                    let acts = x
                        .state
                        .on_start_failed(monotonic(), vt, &[], "no free VT left");
                    x.layer.clear_current_vt();
                    *x.pick = None;
                    x.failed_vts.clear();
                    acts.into_iter()
                        .filter(|a| !matches!(a, Action::StartFailed { .. }))
                        .collect()
                }
            }
        }
    }
}

fn drain(actions: Vec<Action>, ctx: &mut Ctx) {
    drain_with(actions, ctx, &mut spawn_saver_fn);
}

/// Run the action queue to exhaustion (bounded: the failover list has at
/// most `MAX_VT_CANDIDATES` entries and every StartFailed advances it).
fn drain_with(actions: Vec<Action>, ctx: &mut Ctx, spawner: &mut dyn Spawner) {
    if actions.iter().any(|a| matches!(a, Action::StartSaver)) {
        ctx.failed_vts.clear();
    }
    let mut queue = actions;
    while let Some(act) = queue.first().cloned() {
        queue.remove(0);
        let was_start = matches!(act, Action::StartSaver);
        // Split borrows: `run_action` needs `&mut` to disjoint fields.
        let mut started_now = false;
        let more = run_action(
            act,
            Exec {
                child: &mut ctx.child,
                cfg: &ctx.cfg,
                pick: &mut ctx.pick,
                orig_vt: ctx.orig_vt,
                tty0: &ctx.tty0,
                layer: &mut *ctx.layer,
                state: &mut ctx.state,
                failed_vts: &mut ctx.failed_vts,
                started: &mut started_now,
            },
            spawner,
        );
        // Invariant: whenever the state machine believes a saver is
        // running, a child must exist. A StartSaver pass that produced
        // neither a child nor further actions is reported as a crash, so
        // backoff/stay-off applies instead of a silent wedge.
        if was_start && !started_now && queue.is_empty() && more.is_empty() {
            if ctx.state.phase == Phase::Savering {
                queue.extend(ctx.state.on_saver_exit(monotonic(), false));
            }
            continue;
        }
        queue.extend(more);
    }
}

struct Ctx {
    state: SaverState,
    cfg: Config,
    child: Option<Child>,
    /// Verified-free VT list from the last arm attempt (head = the VT the
    /// saver runs on); rebuilt at every arm attempt and after failures.
    pick: Option<FreeVt>,
    /// VTs whose start failed in the current arm attempt (unusable until
    /// the next attempt rebuilds the list).
    failed_vts: Vec<u8>,
    orig_vt: u8,
    tty0: OwnedFd,
    /// The VT prober (production: the system layer; tests: a script).
    layer: Box<dyn VtLayer>,
}

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------

fn main() -> ExitCode {
    let mut conf_path = PathBuf::from("/etc/ncz/console-saver.conf");
    let mut dry_run = false;
    let mut args = std::env::args().skip(1);
    while let Some(a) = args.next() {
        match a.as_str() {
            "--conf" => {
                if let Some(p) = args.next() {
                    conf_path = PathBuf::from(p);
                }
            }
            "--dry-run" => dry_run = true,
            "--help" => {
                println!("usage: ncz-console-saver [--conf PATH] [--dry-run]");
                return ExitCode::from(0);
            }
            other => {
                eprintln!("{LOG} unknown argument {other:?}");
                return ExitCode::from(2);
            }
        }
    }

    let cfg = match Config::load(&conf_path) {
        Ok(c) => c,
        Err(e) => {
            eprintln!("{LOG} {e}");
            return ExitCode::from(2);
        }
    };
    if !cfg.enabled {
        println!("{LOG} disabled by {:?}; exiting", conf_path);
        return ExitCode::from(0);
    }
    println!(
        "{LOG} armed: idle_seconds={} grid={:?} colour={:?} scene={} max_failures={}",
        cfg.idle_seconds, cfg.grid, cfg.colour, cfg.scene, cfg.max_failures
    );

    // Never on serial consoles (ttyS*/ttyAMA*-only boxes have no VTs).
    let Some(tty0) = open_tty0() else {
        println!("{LOG} no virtual console (/dev/tty0); serial consoles are out of scope, exiting");
        return ExitCode::from(0);
    };
    let Some(orig_vt) = vt_get_active(&tty0) else {
        println!("{LOG} cannot query the active VT; exiting");
        return ExitCode::from(0);
    };
    // Seed the verified-free VT list now (fail fast when no console can
    // ever run the saver) and rebuild it at every arm attempt: the old
    // code used the raw VT_OPENQRY answer once at startup, but on a stock
    // install that VT is owned by agetty (autovt) and setsid/TIOCSCTTY
    // fails with EPERM forever. `pick_free_vt` skips getty/login VTs.
    let mut layer = SystemVtLayer::default();
    let seed_pick = match vt::pick_free_vt(&mut layer) {
        Some(p) => p,
        None => {
            println!("{LOG} no verified-free VT available; exiting");
            return ExitCode::from(0);
        }
    };
    if Some(seed_pick.vt) != vt_open_query(&tty0) {
        println!(
            "{LOG} VT_OPENQRY answer is getty-owned; verified-free vt{} selected",
            seed_pick.vt
        );
    }

    let mut evdev = open_evdev();
    let mut spin = SpinGuard::new();
    let input_dir = PathBuf::from(INPUT_DIR);
    let mut idle_source = if !evdev.is_empty() {
        "evdev"
    } else if logind_busy().is_some() {
        "logind"
    } else {
        "tty-atime"
    };
    println!(
        "{LOG} original vt={orig_vt} free vt={} idle source={idle_source}",
        seed_pick.vt
    );

    if dry_run {
        let argv = saver_argv(seed_pick.vt, &cfg);
        println!("{LOG} dry-run: would run: {argv:?}");
        return ExitCode::from(0);
    }

    // SAFETY: the handler only flips a static atomic.
    unsafe {
        libc::signal(libc::SIGTERM, on_signal as *const () as libc::sighandler_t);
        libc::signal(libc::SIGINT, on_signal as *const () as libc::sighandler_t);
    }

    let blank_old = consoleblank_set(BLANK_ARMED_SECS);
    if blank_old.is_none() {
        eprintln!("{LOG} consoleblank not writable; kernel blank left untouched");
    }

    let mut ctx = Ctx {
        state: SaverState::new(cfg.idle_seconds, cfg.max_failures),
        cfg,
        child: None,
        pick: Some(seed_pick),
        failed_vts: Vec::new(),
        orig_vt,
        tty0,
        layer: Box::new(layer),
    };
    // Idle is counted from daemon start, not from boot: a restart on a host
    // that has been up for hours must not start the saver at once.
    let _ = ctx.state.on_input(monotonic());
    let tty_path = PathBuf::from(format!("/dev/tty{orig_vt}"));
    let mut last_atime = tty_atime(&tty_path).unwrap_or(0);
    let mut was_off = false;

    loop {
        if STOP.load(Ordering::SeqCst) {
            break;
        }
        let now = monotonic();
        let wait_started = std::time::Instant::now();

        // Input activity from the configured idle source. Every branch
        // below blocks for at least MIN_WAIT (100 ms), in every daemon
        // state including Off: the loop never spins. With no device open
        // (e.g. an evdev-only host before a keyboard is plugged in) the
        // poll sleeps a full second and the rescan below still runs.
        let mut activity = false;
        match idle_source {
            "evdev" => {
                activity = evdev.poll_activity(Duration::from_secs(1), &mut spin, &input_dir)
            }
            "logind" => {
                std::thread::sleep(MIN_WAIT.max(Duration::from_secs(1)));
                activity = logind_busy().unwrap_or(false);
            }
            _ => {
                std::thread::sleep(MIN_WAIT.max(Duration::from_secs(1)));
                if let Some(a) = tty_atime(&tty_path) {
                    if a > last_atime {
                        activity = true;
                        last_atime = a;
                    }
                }
            }
        }

        if let Some(remaining) = MIN_WAIT.checked_sub(wait_started.elapsed()) {
            std::thread::sleep(remaining);
        }

        // Hotplug pickup in EVERY state, including idle waiting, Savering
        // and "staying off": the rescan used to run only after an fd was
        // dropped, so a device plugged in later was never seen. Throttled to
        // one cheap directory listing per RESCAN_INTERVAL (5 s), identity by
        // st_rdev, so nothing is ever opened twice.
        if rescan_input(&mut evdev, &mut idle_source, &input_dir) > 0 {
            println!(
                "{LOG} input hotplug: watching {} input device(s)",
                evdev.len()
            );
        }

        // Log each automatic re-arm so operators can see the Off -> Watching
        // transition without a manual restart.
        if was_off && ctx.state.phase != Phase::Off {
            println!("{LOG} re-armed after repeated failures; retrying with a fresh VT selection");
        }
        was_off = ctx.state.phase == Phase::Off;

        // Reap a saver that exited by itself (keypress or its own cap).
        let mut exited: Option<bool> = None;
        if let Some(c) = ctx.child.as_mut() {
            match c.try_wait() {
                Ok(Some(status)) => exited = Some(status.success()),
                Ok(None) => {}
                Err(_) => exited = Some(false),
            }
        }
        if let Some(clean) = exited {
            ctx.child = None;
            blank_interval_set(ctx.orig_vt, blank_backstop_minutes());
            drain(ctx.state.on_saver_exit(monotonic(), clean), &mut ctx);
            continue;
        }

        // Something else (ncz-console-blank, setterm) can re-arm the kernel
        // blank while the saver runs; keep it off for as long as the saver is up.
        let saver_vt = ctx.pick.as_ref().map(|p| p.vt).unwrap_or(ctx.orig_vt);
        if ctx.child.is_some() && kernel_blank_secs().map(|v| v != 0).unwrap_or(false) {
            blank_interval_set(saver_vt, 0);
        }

        if activity {
            drain(ctx.state.on_input(now), &mut ctx);
            continue;
        }

        let inh = Inhibitors {
            lease: lease_held(),
            graphics: open_rw(&tty_path)
                .and_then(|fd| kd_mode(fd.as_raw_fd()))
                .map(|m| m != sys::KD_TEXT)
                .unwrap_or(false),
            suspend: suspend_inhibitor_held(),
        };
        drain(ctx.state.tick(now, inh), &mut ctx);
    }

    if let Some(mut c) = ctx.child.take() {
        let saver_vt = ctx.pick.as_ref().map(|p| p.vt).unwrap_or(ctx.orig_vt);
        kill_and_restore(&mut c, saver_vt, ctx.orig_vt, &ctx.tty0);
        blank_interval_set(ctx.orig_vt, blank_backstop_minutes());
    }
    if let Some(old) = blank_old {
        let _ = consoleblank_set(&old);
    }
    println!("{LOG} stopped");
    ExitCode::from(0)
}

fn rescan_input(evdev: &mut DeviceSet, idle_source: &mut &str, dir: &Path) -> usize {
    if *idle_source == "logind" {
        return 0;
    }
    let added = evdev.rescan(dir);
    if added > 0 {
        *idle_source = "evdev";
    }
    added
}

#[cfg(test)]
mod tests {
    use super::*;
    use ncz_console_saver::vt::VtLayer;

    #[test]
    fn hotplug_switches_tty_atime_to_evdev() {
        let dir = std::env::temp_dir().join(format!("ncz-empty-hotplug-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let mut evdev = DeviceSet::new();
        let mut idle_source = "tty-atime";
        assert!(evdev.is_empty());
        std::fs::write(dir.join("event0"), b"input").unwrap();
        assert_eq!(rescan_input(&mut evdev, &mut idle_source, &dir), 1);
        assert_eq!(idle_source, "evdev");
        assert!(evdev.poll_activity(MIN_WAIT, &mut SpinGuard::new(), &dir));
        std::fs::remove_dir_all(dir).unwrap();
    }

    /// Scripted VT layer for the failover tests (no filesystem, no ioctls).
    struct ScriptedVts {
        openqry: Option<u8>,
        busy: Vec<u8>,
        current: Option<u8>,
    }

    impl VtLayer for ScriptedVts {
        fn openqry_count(&mut self) -> Option<u8> {
            self.openqry
        }
        fn vt_available(&mut self, vt: u8) -> bool {
            !self.busy.contains(&vt)
        }
        fn current_vt(&mut self) -> Option<u8> {
            self.current
        }
        fn set_current_vt(&mut self, vt: u8) {
            self.current = Some(vt);
        }
        fn clear_current_vt(&mut self) {
            self.current = None;
        }
    }

    /// The executor's layer handle: the script is shared so the test can
    /// change it (a getty grabbing a VT) between actions.
    struct SharedScript(std::rc::Rc<std::cell::RefCell<ScriptedVts>>);

    impl VtLayer for SharedScript {
        fn openqry_count(&mut self) -> Option<u8> {
            self.0.borrow_mut().openqry_count()
        }
        fn vt_available(&mut self, vt: u8) -> bool {
            self.0.borrow_mut().vt_available(vt)
        }
        fn current_vt(&mut self) -> Option<u8> {
            self.0.borrow_mut().current_vt()
        }
        fn set_current_vt(&mut self, vt: u8) {
            self.0.borrow_mut().set_current_vt(vt)
        }
        fn clear_current_vt(&mut self) {
            self.0.borrow_mut().clear_current_vt()
        }
    }

    /// A spawner that fails on `fail_vts` and succeeds (scripted) on the
    /// rest; records every VT it was asked to start on.
    struct FakeSpawner {
        fail_vts: Vec<u8>,
        tried: Vec<u8>,
    }

    impl Spawner for FakeSpawner {
        fn spawn(&mut self, vt: u8, _argv: &[String]) -> std::io::Result<Spawned> {
            self.tried.push(vt);
            if self.fail_vts.contains(&vt) {
                Err(std::io::Error::from_raw_os_error(libc::EPERM))
            } else {
                Ok(Spawned::Fake(4242))
            }
        }
    }

    /// A drain context whose system bindings are all inert: no VT probes
    /// (the scripted layer answers), no child, idle at `now`.
    fn test_ctx(
        script: ScriptedVts,
        pick: Option<FreeVt>,
        idle_seconds: u64,
        max_failures: u32,
    ) -> (Ctx, std::rc::Rc<std::cell::RefCell<ScriptedVts>>) {
        // `tty0` is only touched by vt_activate_wait, which is skipped for
        // the scripted spawner; /dev/null stands in for the owned fd.
        let tty0 = std::fs::File::open("/dev/null").unwrap().into();
        let mut state = SaverState::new(idle_seconds, max_failures);
        // Idle long past the threshold so a tick arms immediately.
        state.on_input(0);
        let script = std::rc::Rc::new(std::cell::RefCell::new(script));
        let ctx = Ctx {
            state,
            cfg: Config {
                grid: Grid::Fixed(80, 25),
                ..Config::default()
            },
            child: None,
            pick,
            failed_vts: Vec::new(),
            orig_vt: 1,
            tty0,
            layer: Box::new(SharedScript(script.clone())),
        };
        (ctx, script)
    }

    /// HIGH: a local start failure on the first two candidates must fail
    /// over to the third IN THE SAME PASS (previously Action::StartFailed did
    /// nothing, so the daemon stayed in Phase::Savering with no child).
    #[test]
    fn local_start_failure_fails_over_to_the_third_candidate_and_arms() {
        let (mut ctx, _script) = test_ctx(
            ScriptedVts {
                openqry: Some(3),
                busy: vec![],
                current: None,
            },
            None,
            10,
            1, // one global failure would be enough to enter Off
        );
        let mut spawner = FakeSpawner {
            fail_vts: vec![3, 4],
            tried: Vec::new(),
        };
        let acts = ctx.state.tick(10, Inhibitors::default());
        assert_eq!(acts, vec![Action::StartSaver]);
        drain_with(acts, &mut ctx, &mut spawner);
        assert_eq!(
            spawner.tried,
            vec![3, 4, 5],
            "each failed VT is followed immediately by the next candidate"
        );
        assert_eq!(ctx.state.phase, Phase::Savering);
        assert_eq!(
            ctx.state.failures_for_test(),
            0,
            "local failures never count"
        );
        assert!(
            ctx.pick.as_ref().is_some_and(|p| p.vt == 5),
            "the scripted child is up on vt5"
        );
        assert_eq!(
            ctx.state.phase,
            Phase::Savering,
            "a saver is up, so the daemon is Savering with a child"
        );
        assert_eq!(ctx.failed_vts, vec![3, 4], "both failures are recorded");
    }

    /// HIGH: when every candidate fails the daemon leaves Savering, counts
    /// exactly ONE global failure and enters the back-off path.
    #[test]
    fn all_candidates_failing_counts_one_global_failure_and_backs_off() {
        let (mut ctx, _script) = test_ctx(
            ScriptedVts {
                openqry: Some(3),
                busy: vec![],
                current: None,
            },
            None,
            10,
            1, // max_failures = 1: the single global count enters Off
        );
        let mut spawner = FakeSpawner {
            fail_vts: (3..=10).collect(),
            tried: Vec::new(),
        };
        let acts = ctx.state.tick(10, Inhibitors::default());
        drain_with(acts, &mut ctx, &mut spawner);
        assert_eq!(
            spawner.tried.len(),
            vt::MAX_VT_CANDIDATES,
            "every verified candidate is tried once"
        );
        let tried: std::collections::BTreeSet<u8> = spawner.tried.iter().copied().collect();
        assert_eq!(
            tried,
            (3..=10).collect::<std::collections::BTreeSet<u8>>(),
            "no VT is tried twice"
        );
        assert_eq!(
            ctx.state.failures_for_test(),
            1,
            "one global failure for the whole exhausted run"
        );
        assert_eq!(
            ctx.state.phase,
            Phase::Off,
            "back-off/stay-off path entered"
        );
        assert!(ctx.pick.is_none(), "no VT was taken");
    }

    #[test]
    fn empty_candidate_list_counts_one_failure() {
        let (mut ctx, _) = test_ctx(
            ScriptedVts {
                openqry: None,
                busy: vec![],
                current: None,
            },
            None,
            10,
            3,
        );
        let mut spawner = FakeSpawner {
            fail_vts: vec![],
            tried: Vec::new(),
        };
        let acts = ctx.state.tick(10, Inhibitors::default());
        drain_with(acts, &mut ctx, &mut spawner);
        assert!(spawner.tried.is_empty());
        assert_eq!(ctx.state.failures_for_test(), 1);
        assert_ne!(ctx.state.phase, Phase::Savering);
    }

    /// A rejected spawn must never leave the state machine in Savering
    /// without a child, even when the candidate list runs out mid-pass.
    #[test]
    fn never_savering_without_a_child() {
        let (mut ctx, _script) = test_ctx(
            ScriptedVts {
                openqry: Some(3),
                busy: vec![3, 4, 5, 6, 7, 8, 9],
                current: None,
            },
            None,
            10,
            3,
        );
        // Only vt10 is verified-free; it fails too.
        let mut spawner = FakeSpawner {
            fail_vts: vec![10],
            tried: Vec::new(),
        };
        let acts = ctx.state.tick(10, Inhibitors::default());
        drain_with(acts, &mut ctx, &mut spawner);
        assert_eq!(spawner.tried, vec![10]);
        assert_ne!(
            ctx.state.phase,
            Phase::Savering,
            "no child means not Savering"
        );
        assert_eq!(ctx.state.failures_for_test(), 1);
    }

    /// A VT that became busy between verification and the retry is skipped
    /// (it is not a candidate), not spun on and not counted.
    #[test]
    fn candidate_that_went_busy_is_skipped_by_the_failover() {
        let (mut ctx, script) = test_ctx(
            ScriptedVts {
                openqry: Some(3),
                busy: vec![],
                current: None,
            },
            None,
            10,
            1,
        );
        let mut spawner = FakeSpawner {
            fail_vts: vec![3, 4],
            tried: Vec::new(),
        };
        let acts = ctx.state.tick(10, Inhibitors::default());
        // vt4 is grabbed by a getty while vt3 is failing.
        script.borrow_mut().busy.push(4);
        drain_with(acts, &mut ctx, &mut spawner);
        assert_eq!(spawner.tried, vec![3, 5], "vt4 is skipped, not tried");
        assert_eq!(ctx.state.failures_for_test(), 0);
        assert!(matches!(ctx.state.phase, Phase::Savering));
    }

    #[test]
    fn blank_backstop_minutes_never_off() {
        assert_eq!(secs_to_blank_minutes("1800"), 30);
        assert_eq!(secs_to_blank_minutes("59"), 1);
        assert_eq!(secs_to_blank_minutes("61"), 2);
        assert_eq!(secs_to_blank_minutes("0"), 1);
        assert_eq!(secs_to_blank_minutes("86400"), 60);
        assert_eq!(secs_to_blank_minutes("junk"), 30);
        assert_eq!(blank_backstop_minutes(), 30);
    }

    use std::sync::mpsc;
    use std::time::Duration;

    /// Verbatim record of the NetworkManager sleep inhibitor observed on the
    /// 2026-11-11 KVM kept target (/run/systemd/inhibit/1).
    const NM_RECORD: &str = "# This is private data. Do not parse.\n\
WHAT=sleep\n\
MODE=delay\n\
UID=0\n\
PID=700\n\
PIDFDID=397\n\
WHO=NetworkManager\n\
WHY=\"NetworkManager needs to turn off networks\"\n\
FIFO=/run/systemd/inhibit/1.ref\n";

    #[test]
    fn nm_sleep_delay_inhibitor_does_not_block() {
        assert!(!inhibitor_record_blocks(NM_RECORD));
    }

    #[test]
    fn block_sleep_inhibitor_blocks() {
        assert!(inhibitor_record_blocks(
            "WHAT=sleep\nMODE=block\nWHO=backup\nWHY=\"backup running\"\n"
        ));
    }

    #[test]
    fn block_lid_switch_inhibitor_blocks() {
        assert!(inhibitor_record_blocks(
            "WHAT=handle-lid-switch\nMODE=block\nWHO=x\nWHY=y\n"
        ));
    }

    #[test]
    fn other_records_do_not_block() {
        assert!(!inhibitor_record_blocks("WHAT=shutdown\nMODE=block\n"));
        assert!(!inhibitor_record_blocks("WHAT=sleep\n")); // no MODE line
        assert!(!inhibitor_record_blocks("garbage without keys\n"));
    }

    fn make_fifo(path: &Path) {
        let c = std::ffi::CString::new(path.to_string_lossy().as_bytes()).unwrap();
        assert_eq!(unsafe { libc::mkfifo(c.as_ptr(), 0o600) }, 0);
    }

    fn probe_with_timeout(dir: &Path) -> Option<bool> {
        let d = dir.to_path_buf();
        let (tx, rx) = mpsc::channel();
        std::thread::spawn(move || {
            let _ = tx.send(suspend_inhibitor_held_in(&d));
        });
        rx.recv_timeout(Duration::from_secs(3)).ok()
    }

    /// Regression: logind keeps a `.ref` FIFO per inhibit lock; reading it
    /// blocks forever, freezing the tick loop (saver never armed) and making
    /// SIGTERM unkillable. The probe must skip non-regular entries.
    #[test]
    fn ref_fifo_entries_never_block_the_probe() {
        let dir = std::env::temp_dir().join(format!("ncz-inh-probe-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("1"), NM_RECORD).unwrap();
        make_fifo(&dir.join("1.ref"));
        let got = probe_with_timeout(&dir);
        let _ = std::fs::remove_dir_all(&dir);
        assert_eq!(
            got,
            Some(false),
            "probe must skip the .ref FIFO without blocking"
        );
    }

    /// FIFO-first readdir order must not hide a real block record either.
    #[test]
    fn fifo_first_order_still_finds_real_block_records() {
        let dir = std::env::temp_dir().join(format!("ncz-inh-probe2-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        make_fifo(&dir.join("0.ref"));
        std::fs::write(dir.join("1"), "WHAT=sleep\nMODE=block\n").unwrap();
        make_fifo(&dir.join("1.ref"));
        let got = probe_with_timeout(&dir);
        let _ = std::fs::remove_dir_all(&dir);
        assert_eq!(got, Some(true));
    }
}
