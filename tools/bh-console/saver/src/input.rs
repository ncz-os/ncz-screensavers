//! Hotplug-aware evdev input watch with a spin backstop.
//!
//! The production watch opens every `/dev/input/event*` node. Device nodes
//! can vanish at runtime (USB dock replug, suspend/resume, keyboard
//! re-enumeration): the kernel keeps the open fd valid but `poll()` reports
//! it ready with `POLLERR|POLLHUP` on EVERY call while `read()` fails with
//! `ENODEV`. Treating that as activity (or just re-polling it) pins one core
//! at ~100% forever. So the watch:
//!
//! * drops an fd on `POLLERR|POLLHUP|POLLNVAL`, or when `read()` fails with
//!   `ENODEV`/`EBADF`, and never counts a failed or zero-byte read as
//!   activity;
//! * rescans `/dev/input` for new devices at most every [`RESCAN_INTERVAL`]
//!   (cheap directory listing; opened devices are remembered by the kernel
//!   device number `st_rdev`, so the same physical device is never opened
//!   twice), and immediately whenever an fd was dropped. The daemon calls
//!   [`DeviceSet::rescan_due`] once per main-loop iteration in EVERY state
//!   (including idle and staying off), so a device plugged in later is
//!   picked up even while no saver is running;
//! * throttles via [`SpinGuard`]: more than ~50 immediate empty polls in one
//!   second logs once and sleeps 100 ms per iteration instead of spinning.
//!
//! The fd bookkeeping is testable without real input devices: socketpair/pipe
//! fds stand in for evdev fds ([`DeviceSet::adopt`]), and the directory
//! listing behind a rescan is a [`DirOpener`] so a test can watch what a
//! rescan would open without needing a device node of its own.

use std::os::fd::{AsRawFd, FromRawFd, OwnedFd};
use std::os::unix::fs::MetadataExt;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

/// Where production input devices live.
pub const INPUT_DIR: &str = "/dev/input";
/// Hotplug rescans happen at most this often (cheap directory listing).
pub const RESCAN_INTERVAL: Duration = Duration::from_secs(5);
/// The main loop always blocks at least this long per iteration, in every
/// state (poll timeouts below this are clamped, empty watches sleep it).
pub const MIN_WAIT: Duration = Duration::from_millis(100);
/// Spin backstop: this many immediate empty polls inside one second ...
pub const SPIN_LIMIT: u32 = 50;
/// ... inside this window ...
pub const SPIN_WINDOW: Duration = Duration::from_secs(1);
/// ... then sleep this long per iteration (and log once per episode).
pub const SPIN_SLEEP: Duration = Duration::from_millis(100);
/// A poll that returns faster than this with no activity counts as
/// "immediate" for the backstop.
const IMMEDIATE_POLL: Duration = Duration::from_millis(5);

/// Device identity: the kernel's view of the device. For device nodes this
/// is `st_rdev` (major:minor — e.g. every `/dev/input/event*` has its own),
/// so two paths reaching the same physical device (re-enumeration aliases,
/// symlinks) share one identity and the node is never opened twice. Plain
/// files have `st_rdev == 0`, so those fall back to `(st_dev, st_ino)`.
/// A replugged device re-enumerates as a new node (new `st_rdev`) and is
/// picked up; a node that is still present keeps its identity.
pub type DevId = (u64, u64);

fn identity_of(path: &Path) -> Option<DevId> {
    let md = std::fs::metadata(path).ok()?;
    let rdev = md.rdev();
    if rdev != 0 {
        Some((rdev, rdev))
    } else {
        Some((md.dev(), md.ino()))
    }
}

/// Errnos that mean "the device behind this fd is gone".
fn gone_errno(e: i32) -> bool {
    e == libc::ENODEV || e == libc::EBADF
}

/// Outcome of one poll over the open device fds.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct PollOutcome {
    /// At least one device delivered a real (>0 byte) event.
    pub activity: bool,
    /// How many dead fds were closed and dropped.
    pub dropped: usize,
}

/// Core poll over `devices`: shared by the daemon and the tests (which pass
/// socketpair/pipe fds). `timeout_ms` is passed straight to `poll(2)`.
pub(crate) fn poll_vec(
    devices: &mut Vec<(DevId, OwnedFd)>,
    timeout_ms: libc::c_int,
) -> PollOutcome {
    if devices.is_empty() {
        return PollOutcome {
            activity: false,
            dropped: 0,
        };
    }
    let mut pfds: Vec<libc::pollfd> = devices
        .iter()
        .map(|(_, fd)| libc::pollfd {
            fd: fd.as_raw_fd(),
            events: libc::POLLIN,
            revents: 0,
        })
        .collect();
    // SAFETY: poll only fills revents of the fds we pass.
    let rc = unsafe { libc::poll(pfds.as_mut_ptr(), pfds.len() as libc::nfds_t, timeout_ms) };
    if rc <= 0 {
        return PollOutcome {
            activity: false,
            dropped: 0,
        };
    }
    let mut activity = false;
    let mut drop_idx = Vec::new();
    for (i, (p, (_, fd))) in pfds.iter().zip(devices.iter()).enumerate() {
        let rev = p.revents;
        // A removed device reports POLLERR|POLLHUP on EVERY poll while
        // read() fails ENODEV. Drop it: never activity, never spin on it.
        if rev & (libc::POLLERR | libc::POLLHUP | libc::POLLNVAL) != 0 {
            drop_idx.push(i);
            continue;
        }
        if rev & libc::POLLIN != 0 {
            let mut buf = [0u8; 1024];
            // SAFETY: reading from our own event fd into a stack buffer.
            let n = unsafe { libc::read(fd.as_raw_fd(), buf.as_mut_ptr() as *mut _, buf.len()) };
            if n > 0 {
                activity = true;
            } else if n < 0 {
                let e = std::io::Error::last_os_error().raw_os_error().unwrap_or(0);
                if gone_errno(e) {
                    drop_idx.push(i);
                }
                // Any failed read is never activity; other errnos keep the fd.
            }
            // A zero-byte read is never activity either; the fd is kept.
        }
    }
    let dropped = drop_idx.len();
    for i in drop_idx.into_iter().rev() {
        devices.remove(i);
    }
    PollOutcome { activity, dropped }
}

/// List `event*` nodes in `dir` with their identities (for tests + rescan).
pub(crate) fn scan_dir(dir: &Path) -> Vec<(DevId, PathBuf)> {
    let mut out = Vec::new();
    let Ok(rd) = std::fs::read_dir(dir) else {
        return out;
    };
    for e in rd.flatten() {
        if !e.file_name().to_string_lossy().starts_with("event") {
            continue;
        }
        let path = e.path();
        if let Some(id) = identity_of(&path) {
            out.push((id, path));
        }
    }
    out
}

/// Lists the `event*` nodes a rescan would open. Production opens the real
/// directory ([`scan_dir`]); a test substitutes a recorder that stays inside
/// its own scratch directory.
pub trait DirOpener {
    fn call(&mut self, dir: &Path) -> Vec<(DevId, PathBuf)>;
}

/// The open input-device set: hotplug-aware, spin-guarded.
#[derive(Debug)]
pub struct DeviceSet {
    devices: Vec<(DevId, OwnedFd)>,
    last_rescan: Option<Instant>,
}

impl DeviceSet {
    pub fn new() -> Self {
        DeviceSet {
            devices: Vec::new(),
            last_rescan: None,
        }
    }

    /// Open every `/dev/input/event*` node present right now.
    pub fn open_all() -> Self {
        let mut s = Self::new();
        s.rescan_now(Path::new(INPUT_DIR));
        s
    }

    pub fn len(&self) -> usize {
        self.devices.len()
    }

    pub fn is_empty(&self) -> bool {
        self.devices.is_empty()
    }

    /// Adopt an already-open fd under `id` (tests pass socketpair/pipe fds
    /// standing in for evdev fds; the same identity is never adopted twice).
    pub fn adopt(&mut self, id: DevId, fd: OwnedFd) {
        if !self.devices.iter().any(|(k, _)| *k == id) {
            self.devices.push((id, fd));
        }
    }

    /// The identities currently watched (tests assert on what a rescan
    /// would open before/after a hotplug).
    pub fn identities(&self) -> Vec<DevId> {
        self.devices.iter().map(|(k, _)| *k).collect()
    }

    /// Pick up devices added since the last scan: the throttled
    /// [`DeviceSet::rescan`] over [`INPUT_DIR`], run once per main-loop
    /// iteration in every daemon state. Cheap enough (one `readdir`) to call
    /// at 1 Hz; non-evdev hosts (no `/dev/input`) cost one failed `stat`.
    pub fn rescan_due(&mut self) -> usize {
        self.rescan(Path::new(INPUT_DIR))
    }

    /// The same hotplug pickup over an explicit directory. Production uses
    /// [`DeviceSet::rescan_due`]; a test points this at its own directory of
    /// stand-in nodes and asserts a device added after start is opened while
    /// a device present both times is opened once.
    pub fn rescan_in(&mut self, dir: &Path) -> usize {
        self.rescan(dir)
    }

    /// Would a rescan of `dir` now try to open anything that is not already
    /// watched? A pure decision: `opener` is a [`DirOpener`], so the
    /// production answer is "is there a new `event*` node?" and the tests
    /// record the call without needing a device node.
    pub fn rescan_would_open(
        &self,
        dir: &Path,
        mut opener: impl FnMut(&Path) -> Vec<(DevId, PathBuf)>,
    ) -> bool {
        opener(dir)
            .iter()
            .any(|(id, _)| !self.devices.iter().any(|(k, _)| k == id))
    }

    /// A rescan after a dropped fd, opening everything new through `opener`
    /// (`None` = the next scheduled rescan is due immediately). Production
    /// passes `None` and gets a real `readdir`+`open`; the tests pass a
    /// recorder and assert what a rescan opened, and that a device present
    /// before and after the drop (always matched by `st_rdev`) is never
    /// opened a second time.
    pub fn rescan_after_drop(&mut self, dir: &Path, opener: Option<&mut dyn DirOpener>) {
        match opener {
            None => {
                self.rescan_now(dir);
            }
            Some(o) => {
                // An injected opener stands in for the syscalls: mark the
                // throttle as satisfied without touching `/dev/input`.
                self.last_rescan = Some(Instant::now());
                o.call(dir);
            }
        }
    }

    /// Scan `dir` now and open every `event*` node not already open.
    /// Returns how many devices were added.
    pub fn rescan_now(&mut self, dir: &Path) -> usize {
        self.last_rescan = Some(Instant::now());
        let mut added = 0;
        for (id, path) in scan_dir(dir) {
            if self.devices.iter().any(|(k, _)| *k == id) {
                continue; // same device: never opened twice
            }
            // `as_bytes` on the raw OsStr: no lossy round-trip, no UTF-8
            // assumption about `/dev/input` names (interior NULs still
            // rejected by `CString::new` and skipped).
            let Ok(cpath) =
                std::ffi::CString::new(std::os::unix::ffi::OsStrExt::as_bytes(path.as_os_str()))
            else {
                continue;
            };
            // SAFETY: open returns -1 or a fresh fd we own.
            let fd = unsafe {
                libc::open(
                    cpath.as_ptr(),
                    libc::O_RDONLY | libc::O_NOCTTY | libc::O_NONBLOCK | libc::O_CLOEXEC,
                )
            };
            if fd >= 0 {
                // Wrap immediately so RAII owns the fd from here on: every
                // path below either moves it into the set or drops it
                // (closing it). No manual `close`, no leak on any panic.
                // SAFETY: fd is fresh from `open` and owned.
                let owned = unsafe { OwnedFd::from_raw_fd(fd) };
                if self.devices.try_reserve(1).is_err() {
                    drop(owned); // OOM: RAII closes the fd.
                    continue;
                }
                // Capacity is reserved, so this push performs no allocation
                // and cannot fail; `owned` moves into the set.
                self.devices.push((id, owned));
                added += 1;
            }
        }
        added
    }

    /// Hotplug pickup, throttled to at most every [`RESCAN_INTERVAL`].
    /// Returns how many devices were added (0 when throttled).
    pub fn rescan(&mut self, dir: &Path) -> usize {
        let now = Instant::now();
        if let Some(last) = self.last_rescan {
            if now.duration_since(last) < RESCAN_INTERVAL {
                return 0;
            }
        }
        self.rescan_now(dir)
    }

    /// Wait up to `timeout` for input activity (clamped to at least
    /// [`MIN_WAIT`], so the main loop always blocks). Drops removed devices
    /// and rescans `dir` immediately when any fd was dropped, so a keyboard
    /// plugged in after start wakes/dismisses the saver.
    pub fn poll_activity(&mut self, timeout: Duration, spin: &mut SpinGuard, dir: &Path) -> bool {
        let wait = timeout.max(MIN_WAIT);
        if self.devices.is_empty() {
            std::thread::sleep(wait);
            spin.note(false, false, Instant::now());
            return false;
        }
        let millis = wait.as_millis().min(libc::c_int::MAX as u128) as libc::c_int;
        let t0 = Instant::now();
        let out = poll_vec(&mut self.devices, millis);
        let immediate = t0.elapsed() < IMMEDIATE_POLL;
        if out.dropped > 0 {
            // The device set changed: pick up replacements right away,
            // bypassing the rescan throttle.
            self.rescan_now(dir);
        }
        let extra = spin.note(immediate, out.activity, Instant::now());
        if !extra.is_zero() {
            std::thread::sleep(extra);
        }
        out.activity
    }
}

impl Default for DeviceSet {
    fn default() -> Self {
        Self::new()
    }
}

/// Spin backstop: sliding one-second window over immediate
/// (sub-[`IMMEDIATE_POLL`]) polls with no real event. Past [`SPIN_LIMIT`]
/// hits inside the window it logs once per episode and reports
/// [`SPIN_SLEEP`] so the caller throttles instead of spinning a core.
///
/// A poll that actually blocked only ages the window out (it adds nothing
/// but wipes nothing, so one slow poll cannot hide a spin, nor does one
/// slow poll need to); only real activity clears the episode (and the
/// warned flag) outright.
#[derive(Debug, Default)]
pub struct SpinGuard {
    hits: std::collections::VecDeque<Instant>,
    warned: bool,
}

impl SpinGuard {
    pub fn new() -> Self {
        Self::default()
    }

    fn prune(&mut self, now: Instant) {
        while let Some(&t) = self.hits.front() {
            if now.duration_since(t) < SPIN_WINDOW {
                break;
            }
            self.hits.pop_front();
        }
    }

    /// Record one poll iteration; returns the extra sleep the caller owes.
    pub fn note(&mut self, immediate: bool, activity: bool, now: Instant) -> Duration {
        if activity {
            self.hits.clear();
            self.warned = false;
            return Duration::ZERO;
        }
        self.prune(now);
        if !immediate {
            // A blocking poll contributes nothing to the window but wipes
            // nothing either: one slow poll neither hides a spin nor resets
            // the evidence of the immediate hits around it.
            return Duration::ZERO;
        }
        self.hits.push_back(now);
        if self.hits.len() as u32 > SPIN_LIMIT {
            if !self.warned {
                self.warned = true;
                eprintln!(
                    "[ncz-console-saver] input poll returned immediately \
                     >{SPIN_LIMIT} times in one second with no event; throttling"
                );
            }
            SPIN_SLEEP
        } else {
            Duration::ZERO
        }
    }

    #[cfg(test)]
    pub fn quick(&self) -> u32 {
        self.hits.len() as u32
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::os::fd::FromRawFd;

    /// A socketpair standing in for an evdev fd: closing the peer makes our
    /// end report POLLHUP, exactly like a removed input device.
    fn socketpair() -> (OwnedFd, OwnedFd) {
        let mut fds = [0; 2];
        // SAFETY: socketpair fills the two slots we pass.
        assert_eq!(
            unsafe { libc::socketpair(libc::AF_UNIX, libc::SOCK_STREAM, 0, fds.as_mut_ptr()) },
            0
        );
        // SAFETY: both fds are fresh and owned.
        unsafe { (OwnedFd::from_raw_fd(fds[0]), OwnedFd::from_raw_fd(fds[1])) }
    }

    fn pipe_pair() -> (OwnedFd, OwnedFd) {
        let mut fds = [0; 2];
        // SAFETY: pipe fills the two slots we pass.
        assert_eq!(unsafe { libc::pipe(fds.as_mut_ptr()) }, 0);
        // SAFETY: both fds are fresh and owned.
        unsafe { (OwnedFd::from_raw_fd(fds[0]), OwnedFd::from_raw_fd(fds[1])) }
    }

    #[test]
    fn closed_peer_reports_hup_and_is_dropped_never_activity() {
        let (ours, peer) = socketpair();
        drop(peer); // device unplugged: our end sees POLLHUP
        let mut devs = vec![((9, 9), ours)];
        let out = poll_vec(&mut devs, 0);
        assert!(!out.activity, "a dead fd must never count as activity");
        assert_eq!(out.dropped, 1);
        assert!(devs.is_empty(), "the dead fd must be dropped");
        // A second poll over the now-empty set reports nothing, instantly.
        let out = poll_vec(&mut devs, 0);
        assert_eq!(
            out,
            PollOutcome {
                activity: false,
                dropped: 0
            }
        );
    }

    #[test]
    fn live_fd_with_data_counts_as_activity_and_survives() {
        let (rd, wr) = pipe_pair();
        // SAFETY: writing to our own pipe.
        assert_eq!(
            unsafe { libc::write(wr.as_raw_fd(), c"x".as_ptr() as *const _, 1) },
            1
        );
        let mut devs = vec![((7, 7), rd)];
        let out = poll_vec(&mut devs, 0);
        assert!(out.activity, "a live fd with data is activity");
        assert_eq!(out.dropped, 0);
        assert_eq!(devs.len(), 1, "the live fd is kept");
        drop(wr);
    }

    #[test]
    fn zero_byte_read_is_never_activity() {
        // /dev/null always polls readable but reads zero bytes: it must not
        // count as activity (and must not be dropped either).
        let fd = std::fs::File::open("/dev/null").unwrap();
        let mut devs = vec![((1, 2), OwnedFd::from(fd))];
        let out = poll_vec(&mut devs, 0);
        assert!(!out.activity, "a zero-byte read is not activity");
        assert_eq!(out.dropped, 0);
        assert_eq!(devs.len(), 1);
    }

    #[test]
    fn gone_errnos_drop_other_errnos_keep() {
        assert!(gone_errno(libc::ENODEV));
        assert!(gone_errno(libc::EBADF));
        assert!(!gone_errno(libc::EAGAIN));
        assert!(!gone_errno(libc::EINTR));
        assert!(!gone_errno(0));
    }

    fn touch(dir: &Path, name: &str) {
        std::fs::write(dir.join(name), b"fake-event-node").unwrap();
    }

    #[test]
    fn dropped_last_device_is_replaced_and_polled() {
        let dir = std::env::temp_dir().join(format!("ncz-replug-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let (ours, peer) = socketpair();
        let mut set = DeviceSet::new();
        set.adopt((20, 20), ours);
        drop(peer);
        let mut spin = SpinGuard::new();
        assert!(!set.poll_activity(MIN_WAIT, &mut spin, &dir));
        assert!(set.is_empty());
        touch(&dir, "event1");
        assert_eq!(set.rescan_now(&dir), 1);
        assert!(set.poll_activity(MIN_WAIT, &mut spin, &dir));
        std::fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn rescan_adds_a_new_device_once_and_never_twice() {
        let dir = std::env::temp_dir().join(format!("ncz-rescan-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        touch(&dir, "event0");
        touch(&dir, "not-an-event");
        let mut set = DeviceSet::new();
        assert_eq!(set.rescan_now(&dir), 1, "one event node added");
        assert_eq!(set.len(), 1);
        assert_eq!(set.rescan_now(&dir), 0, "same device never opened twice");
        touch(&dir, "event1"); // hotplug: keyboard plugged in after start
        assert_eq!(set.rescan_now(&dir), 1, "new device picked up");
        assert_eq!(set.len(), 2);
        assert_eq!(set.rescan_now(&dir), 0, "still never twice");
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn rescan_is_throttled_to_five_seconds() {
        let dir = std::env::temp_dir().join(format!("ncz-throttle-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        touch(&dir, "event0");
        let mut set = DeviceSet::new();
        assert_eq!(set.rescan(&dir), 1);
        touch(&dir, "event1");
        assert_eq!(set.rescan(&dir), 0, "second rescan inside 5 s is throttled");
        assert_eq!(set.len(), 1);
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn same_physical_device_behind_two_paths_opens_once() {
        // Two paths with the same kernel device number (st_rdev) are one
        // physical device — e.g. a re-enumeration alias — and share one fd.
        let dir = std::env::temp_dir().join(format!("ncz-alias-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        touch(&dir, "event0");
        std::fs::hard_link(dir.join("event0"), dir.join("event9")).unwrap();
        let id0 = identity_of(&dir.join("event0")).unwrap();
        let id9 = identity_of(&dir.join("event9")).unwrap();
        assert_eq!(id0, id9, "hardlinked nodes share one identity");
        let mut set = DeviceSet::new();
        assert_eq!(set.rescan_now(&dir), 1, "alias opened only once");
        assert_eq!(set.len(), 1);
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn device_identity_uses_the_kernel_device_number() {
        // /dev/null is a real device node: its identity is its st_rdev,
        // not (st_dev, st_ino) — two opens of it are the same device.
        let id = identity_of(Path::new("/dev/null")).expect("/dev/null exists");
        let rdev = {
            use std::os::unix::fs::MetadataExt;
            std::fs::metadata("/dev/null").unwrap().rdev()
        };
        assert_ne!(rdev, 0, "/dev/null is a device node");
        assert_eq!(id, (rdev, rdev));
    }

    /// Recorder opener: answers with `nodes` (identity, path) and logs every
    /// node a rescan would open, without touching the real filesystem.
    struct Recorder {
        nodes: Vec<(DevId, PathBuf)>,
        seen: Vec<PathBuf>,
    }

    impl DirOpener for Recorder {
        fn call(&mut self, _dir: &Path) -> Vec<(DevId, PathBuf)> {
            for (_, p) in &self.nodes {
                self.seen.push(p.clone());
            }
            self.nodes.clone()
        }
    }

    /// A dropped device plus a device added in the same window: the rescan
    /// after the drop must look at the new node, and the node that was
    /// present both times must not be opened a second time.
    #[test]
    fn hotplug_after_a_drop_sees_the_new_device_and_reopens_nothing() {
        let (ours, peer) = socketpair();
        let mut set = DeviceSet::new();
        set.adopt((20, 20), ours);
        assert_eq!(set.identities(), vec![(20, 20)]);
        drop(peer); // device 20 unplugged
        let mut rec = Recorder {
            // Device 21 was plugged in; device 20 is already gone from the
            // listing (and from the watch once poll_vec dropped it).
            nodes: vec![((21, 21), PathBuf::from("/dev/input/event1"))],
            seen: Vec::new(),
        };
        set.rescan_after_drop(
            Path::new("/nonexistent"),
            Some(&mut rec as &mut dyn DirOpener),
        );
        assert_eq!(
            rec.seen,
            vec![PathBuf::from("/dev/input/event1")],
            "the rescan must look at the node added while the fd was live"
        );
        let new_id = (21, 21);
        assert!(
            set.rescan_would_open(Path::new("/nonexistent"), |_| vec![(
                new_id,
                PathBuf::from("event1")
            )]),
            "the new device is not open yet, so the rescan must open it"
        );
        // Once adopted, the same node is never opened again.
        let (new_ours, _new_peer) = socketpair();
        set.adopt(new_id, new_ours);
        let mut rec2 = Recorder {
            nodes: vec![
                ((20, 20), PathBuf::from("/dev/input/event0")),
                (new_id, PathBuf::from("/dev/input/event1")),
            ],
            seen: Vec::new(),
        };
        set.rescan_after_drop(
            Path::new("/nonexistent"),
            Some(&mut rec2 as &mut dyn DirOpener),
        );
        assert!(
            !set.rescan_would_open(Path::new("/nonexistent"), |_| rec2.nodes.clone()),
            "no new identity in the listing: nothing is opened twice"
        );
    }

    /// The daemon's periodic pickup (same call path as
    /// [`DeviceSet::rescan_due`], over a test directory): a node added after
    /// start is opened, a node present both times only once. Without the
    /// periodic call a later hotplug was never picked up at all, because the
    /// rescan only ran when an fd had been dropped.
    #[test]
    fn periodic_rescan_picks_up_a_later_hotplug_and_reopens_nothing() {
        let dir = std::env::temp_dir().join(format!("ncz-periodic-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        touch(&dir, "event0");
        let mut set = DeviceSet::new();
        assert_eq!(set.rescan_in(&dir), 1, "device present at start");
        // No fd was dropped in between: the periodic call must still look.
        touch(&dir, "event2"); // hotplug 5 s later
        assert_eq!(
            set.rescan_in(&dir),
            0,
            "inside the 5 s throttle the listing is skipped"
        );
        // Past the throttle the new node is opened, the old one is not.
        set.last_rescan = Instant::now().checked_sub(RESCAN_INTERVAL);
        assert_eq!(set.rescan_in(&dir), 1, "the hotplugged device is opened");
        assert_eq!(set.identities().len(), 2);
        set.last_rescan = Instant::now().checked_sub(RESCAN_INTERVAL);
        assert_eq!(
            set.rescan_in(&dir),
            0,
            "a device present both times is opened once"
        );
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn rescan_due_never_opens_a_known_device_twice() {
        let dir = std::env::temp_dir().join(format!("ncz-due-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        touch(&dir, "event0");
        let mut set = DeviceSet::new();
        assert_eq!(set.rescan_now(&dir), 1);
        // A new device and the old one in the listing: only the new one.
        touch(&dir, "event1");
        let opened = set.rescan_now(&dir);
        assert_eq!(opened, 1, "only the new device is opened");
        assert_eq!(set.identities().len(), 2);
        assert_eq!(set.rescan_due(), 0, "known devices are never reopened");
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn backstop_throttles_after_fifty_immediate_empty_polls() {
        let mut g = SpinGuard::new();
        let t0 = Instant::now();
        for i in 0..SPIN_LIMIT {
            assert_eq!(
                g.note(true, false, t0),
                Duration::ZERO,
                "poll {i}: still under the limit"
            );
        }
        assert_eq!(
            g.note(true, false, t0),
            SPIN_SLEEP,
            "poll 51 in the same second throttles 100 ms"
        );
        // Still throttled while the spin continues ...
        assert_eq!(g.note(true, false, t0), SPIN_SLEEP);
        // ... a poll that actually blocked contributes nothing and returns
        // nothing, but does NOT wipe the window (one slow poll hides no spin) ...
        assert_eq!(g.note(false, false, t0), Duration::ZERO);
        assert_eq!(
            g.note(true, false, t0),
            SPIN_SLEEP,
            "spin evidence survives one blocking poll"
        );
        // ... and real activity clears the episode for the next one.
        assert_eq!(g.note(true, true, t0), Duration::ZERO, "activity resets");
        assert_eq!(g.quick(), 0);
        for _ in 0..SPIN_LIMIT {
            assert_eq!(g.note(true, false, t0), Duration::ZERO);
        }
        assert_eq!(
            g.note(true, false, t0),
            SPIN_SLEEP,
            "second episode throttles again after activity cleared the flag"
        );
    }

    #[test]
    fn backstop_window_rolls_over_after_one_second() {
        let mut g = SpinGuard::new();
        let t0 = Instant::now();
        for _ in 0..SPIN_LIMIT {
            g.note(true, false, t0);
        }
        // A second later the old hits age out: no throttle yet.
        let later = t0 + SPIN_WINDOW + Duration::from_millis(1);
        assert_eq!(g.note(true, false, later), Duration::ZERO);
        assert_eq!(g.quick(), 1, "only the new hit remains in the window");
    }

    #[test]
    fn backstop_counts_spread_out_hits_within_one_second() {
        // The reviewer case: hits spread across the window still count —
        // 51 hits at ~19 ms spacing all fall inside one second.
        let mut g = SpinGuard::new();
        let t0 = Instant::now();
        let mut slept = Duration::ZERO;
        for i in 0..=SPIN_LIMIT {
            let at = t0 + Duration::from_millis(i as u64 * 19);
            slept = g.note(true, false, at);
        }
        assert_eq!(
            slept, SPIN_SLEEP,
            "51 immediate polls inside one sliding second throttle"
        );
        // ... while hits spread wider than the window never accumulate.
        let mut g = SpinGuard::new();
        let mut slept = Duration::ZERO;
        for i in 0..=SPIN_LIMIT {
            let at = t0 + Duration::from_millis(i as u64 * 25);
            slept = g.note(true, false, at);
        }
        assert_eq!(
            slept,
            Duration::ZERO,
            "51 polls spread over >1 s are not a spin"
        );
    }
}
