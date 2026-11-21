//! Free-VT selection and verification.
//!
//! The kernel's `VT_OPENQRY` reports the first *unused* VT, but "unused by
//! the kernel" is not the same as "safe for us": logind `autovt`/`NAutoVTs`
//! spawns `agetty` on those consoles, and `agetty` holds them as its
//! controlling terminal — so `setsid`/`TIOCSCTTY` from our spawned saver
//! fails with EPERM. We therefore verify each candidate against the utmp
//! database (`/run/utmp`, `/var/run/utmp` as a fallback; a getty/login
//! session owns it) and with an `open` + `TIOCSCTTY` probe (any other open
//! owner holds it), skipping VTs that fail.
//!
//! The selection is driven by the state machine at **arm time**: every
//! attempt asks the layer for a fresh candidate, and a failure on one VT
//! moves to the next before counting toward `max_failures`.
//!
//! The layer is fake-able (`FakeVtLayer`) so the integration tests can point
//! it at a scratch root with a fake `/dev/tty0` (ioctl-backed) and a fake
//! `/run/utmp`.

use std::os::fd::{AsRawFd, FromRawFd, OwnedFd};
use std::path::Path;
use std::path::PathBuf;

/// How far past `VT_OPENQRY` to walk for candidates (`VT_MAX` = 63).
pub const MAX_VT_CANDIDATES: usize = 8;

/// The utmp database, in search order. `/etc/utmp` does not exist on modern
/// Linux (it is a historical BSD path): systemd/glibc keep the records in
/// `/run/utmp` (tmpfs), with `/var/run/utmp` as the legacy symlink target.
pub const UTMP_PATHS: [&str; 2] = ["/run/utmp", "/var/run/utmp"];

/// The kernel `VT_OPENQRY` ioctl (`linux/vt.h`).
const VT_OPENQRY: libc::c_ulong = 0x5600;

/// `linux/utmp.h`: `UT_LINESIZE`, `UT_NAMESIZE` are both 32.
const UT_LINESIZE: usize = 32;
const UT_NAMESIZE: usize = 32;

/// Linux `struct utmp` as glibc lays it out on the 64-bit targets we ship
/// (x86_64 and aarch64; `sizeof(struct utmp)` = 384):
///
/// ```text
/// offset  field          size
///      0  ut_type         i16 short   (4 bytes incl. padding to ut_pid)
///      4  ut_pid          pid_t
///      8  ut_line         32          <- the tty name ("tty2")
///     40  ut_id           [c_char; 4]
///     44  ut_user         32          <- the login name
///     76  ut_host         256
///    332  ut_exit         4
///    336  ut_session      int32_t
///    340  ut_tv            8          (two int32_t: tv_sec, tv_usec)
///    348  ut_addr_v6      [u32; 4]    (16)
///    364  __glibc_reserved [i8; 20]
/// ```
///
/// The historical record size was 256 (the BSD layout without
/// `ut_host`'s full width and the reserved tail); reading the modern file
/// with 256-byte strides misaligns every record after the first, so the
/// size and the two field offsets below are the load-bearing constants.
/// A test pins each one against the C ABI.
const UTMP_SIZE: usize = 384;
const UT_TYPE_OFF: usize = 0;
const UT_LINE_OFF: usize = 8;
const UT_USER_OFF: usize = 44;
/// `INIT_PROCESS` (`linux/utmp.h`): a process spawned by init.
const INIT_PROCESS: i16 = 5;
/// `LOGIN_PROCESS`: a process waiting for a login.
const LOGIN_PROCESS: i16 = 6;
/// `USER_PROCESS`: a logged-in session.
const USER_PROCESS: i16 = 7;
/// `DEAD_PROCESS` = 8: the session ended; the record is stale and must NOT
/// keep a VT out of the free list. Named here for the tests that pin it.
#[cfg(test)]
const DEAD_PROCESS: i16 = 8;

/// The first readable utmp database (see [`UTMP_PATHS`]).
fn utmp_db() -> Option<PathBuf> {
    UTMP_PATHS
        .iter()
        .map(PathBuf::from)
        .find(|p| std::fs::metadata(p).map(|m| m.is_file()).unwrap_or(false))
}

/// The result of one arm-time selection: the chosen VT plus every other
/// verified-free candidate still available (the bounded failover list).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct FreeVt {
    pub vt: u8,
    pub remaining: Vec<u8>,
}

impl FreeVt {
    /// Drop `failed` from the head of the failover list: the next candidate
    /// (and everything after it) is what the executor may still try after a
    /// start failure on the current VT.
    pub fn without_first(&self) -> Vec<u8> {
        let mut rest = self.remaining.clone();
        rest.retain(|&v| v != self.vt);
        rest
    }
}

/// The abstraction the executor and tests talk to.
pub trait VtLayer {
    /// The kernel `VT_OPENQRY` answer (`None` = no VTs / probe failed).
    fn openqry_count(&mut self) -> Option<u8>;
    /// `true` when `vt` has no getty/login session and no other open owner.
    fn vt_available(&mut self, vt: u8) -> bool;
    /// The VT we currently run the saver on (`None` = never / not yet).
    fn current_vt(&mut self) -> Option<u8>;
    /// Remember the VT we are running on now.
    fn set_current_vt(&mut self, vt: u8);
    /// Give up on the current VT after an unrecoverable failure.
    fn clear_current_vt(&mut self);
}

/// The system layer: probes the real `/dev/tty0` and the utmp database.
#[derive(Default)]
pub struct SystemVtLayer {
    current_vt: Option<u8>,
}

/// The fake layer used by the integration tests; `with_root` points the
/// probes at a scratch directory (`root/dev/tty0`, `root/run/utmp`).
pub struct FakeVtLayer {
    pub tty0_path: PathBuf,
    pub utmp_path: PathBuf,
    current_vt: Option<u8>,
}

impl Default for FakeVtLayer {
    fn default() -> Self {
        FakeVtLayer {
            tty0_path: PathBuf::from("/dev/tty0"),
            utmp_path: PathBuf::from(UTMP_PATHS[0]),
            current_vt: None,
        }
    }
}

impl FakeVtLayer {
    /// Point the probe at a fake root (tests build `fake_root/dev/tty0` and
    /// `fake_root/run/utmp`).
    pub fn with_root(&mut self, root: &Path) -> &mut Self {
        self.tty0_path = root.join("dev/tty0");
        self.utmp_path = root.join("run/utmp");
        self
    }
}

/// Open a character device for the daemon: non-blocking, never the
/// controlling terminal (`O_NOCTTY`), and never inherited by a spawned
/// child (`O_CLOEXEC`).
fn open_dev(path: &Path, flags: libc::c_int) -> Option<OwnedFd> {
    let cpath =
        std::ffi::CString::new(std::os::unix::ffi::OsStrExt::as_bytes(path.as_os_str())).ok()?;
    // SAFETY: `open` returns -1 or a fresh fd we own.
    let fd = unsafe {
        libc::open(
            cpath.as_ptr(),
            flags | libc::O_NOCTTY | libc::O_CLOEXEC,
            0 as libc::c_uint,
        )
    };
    if fd < 0 {
        None
    } else {
        // SAFETY: fd is fresh from `open` and owned (closed on drop).
        Some(unsafe { OwnedFd::from_raw_fd(fd) })
    }
}

/// `VT_OPENQRY` against the layer's `/dev/tty0`.
fn vt_openqry_count(tty0_path: &Path) -> Option<u8> {
    let fd = open_dev(tty0_path, libc::O_RDWR | libc::O_NONBLOCK)?;
    // SAFETY: `ioctl` writes exactly one `int` through our pointer.
    let mut n: libc::c_int = 0;
    let rc = unsafe { libc::ioctl(fd.as_raw_fd(), VT_OPENQRY, &mut n) };
    (rc == 0 && n > 0).then_some(n as u8)
}

/// The `ut_type` of one `struct utmp` record.
fn probe_ut_type(entry: &[u8; UTMP_SIZE]) -> i16 {
    let b = &entry[UT_TYPE_OFF..UT_TYPE_OFF + 2];
    i16::from_ne_bytes([b[0], b[1]])
}

/// Parse one NUL-padded C string field.
fn probe_cstr(field: &[u8]) -> String {
    let n = field.iter().position(|&b| b == 0).unwrap_or(field.len());
    String::from_utf8_lossy(&field[..n]).into_owned()
}

/// Parse the utmp database bytes and return every active login's
/// `(line, user)`, in file order. `INIT_PROCESS`, `LOGIN_PROCESS` and `USER_PROCESS` records count: a
/// `DEAD_PROCESS` (or `BOOT_TIME`, `RUN_LVL`, ...) record is history, not
/// an occupant, and must never keep a VT out of the free list.
pub(crate) fn parse_utmp(data: &[u8]) -> Vec<(String, String)> {
    let mut out = Vec::new();
    // `as_chunks` couples the chunking to `UTMP_SIZE` at the type level
    // (clippy `chunks_exact_to_as_chunks`); a trailing partial record is
    // ignored.
    let (chunks, _) = data.as_chunks::<UTMP_SIZE>();
    for entry in chunks {
        if !matches!(
            probe_ut_type(entry),
            INIT_PROCESS | LOGIN_PROCESS | USER_PROCESS
        ) {
            continue;
        }
        let line = probe_cstr(&entry[UT_LINE_OFF..UT_LINE_OFF + UT_LINESIZE]);
        let user = probe_cstr(&entry[UT_USER_OFF..UT_USER_OFF + UT_NAMESIZE]);
        out.push((line, user));
    }
    out
}

/// Read the utmp database for an occupied process on
/// `tty{vt}`. Returns the recorded user name, including `Some("")` for an
/// empty name. Idle agetty INIT/LOGIN records may have an empty or `LOGIN`
/// name; these still count as occupied so the VT is conservatively skipped.
pub(crate) fn utmp_active_user(utmp_path: &Path, vt: u8) -> Option<String> {
    let data = std::fs::read(utmp_path).ok()?;
    let want = format!("tty{vt}");
    parse_utmp(&data)
        .into_iter()
        .find(|(line, _)| *line == want)
        .map(|(_, user)| user)
}

/// Non-blocking `open` + `TIOCSCTTY` probe. If another process holds the VT
/// as its controlling terminal, the kernel refuses us with EPERM/EBUSY.
/// Returns `true` when we could take control; `false` when the probe failed
/// (occupied) or the device cannot be opened at all.
pub(crate) fn can_take_ctty(dev_path: &Path) -> bool {
    // `O_NOCTTY` keeps a successful open from stealing control before the
    // explicit probe; `O_CLOEXEC` keeps the probe fd out of a child.
    let Some(fd) = open_dev(dev_path, libc::O_RDWR | libc::O_NONBLOCK) else {
        return false;
    };
    // The probe must run in a separate session, never in the daemon.
    // The child uses only async-signal-safe syscalls before exiting.
    let pid = unsafe { libc::fork() };
    if pid < 0 {
        return false;
    }
    if pid == 0 {
        let ok =
            unsafe { libc::setsid() >= 0 && libc::ioctl(fd.as_raw_fd(), libc::TIOCSCTTY, 0) == 0 };
        unsafe { libc::_exit(if ok { 0 } else { 1 }) }
    }
    let mut status = 0;
    loop {
        let result = unsafe { libc::waitpid(pid, &mut status, 0) };
        if result == pid {
            return libc::WIFEXITED(status) && libc::WEXITSTATUS(status) == 0;
        }
        if result < 0 && std::io::Error::last_os_error().raw_os_error() != Some(libc::EINTR) {
            return false;
        }
    }
}

/// Choose a free VT at **arm time**, skipping any that is claimed by
/// getty/login or that cannot be taken over. Starts at `current_vt` when it
/// is still available, then walks `VT_OPENQRY..=VT_OPENQRY+MAX_VT_CANDIDATES-1`
/// (the kernel already told us the first unused one; anything below it is
/// active or reserved).
pub fn pick_free_vt(layer: &mut impl VtLayer) -> Option<FreeVt> {
    let count = layer.openqry_count()?;
    let start = count.max(2); // vt1 is always the active/primary console
    let max = {
        // Stay in `u16` throughout: no narrowing cast until the final clamp
        // to `u8::MAX`, so a future `MAX_VT_CANDIDATES > 255` cannot wrap.
        let span = MAX_VT_CANDIDATES.saturating_sub(1).min(u8::MAX as usize) as u16;
        (start as u16).saturating_add(span).min(u8::MAX as u16) as u8
    };
    let mut remaining = Vec::new();
    for vt in start..=max {
        if layer.vt_available(vt) {
            remaining.push(vt);
        }
    }
    if remaining.is_empty() {
        return None;
    }
    let idx = if let Some(cur) = layer.current_vt() {
        remaining.iter().position(|&v| v == cur).unwrap_or(0)
    } else {
        0
    };
    let rest = remaining[idx + 1..].to_vec();
    Some(FreeVt {
        vt: remaining[idx],
        remaining: rest,
    })
}

impl VtLayer for SystemVtLayer {
    fn openqry_count(&mut self) -> Option<u8> {
        vt_openqry_count(Path::new("/dev/tty0"))
    }

    fn vt_available(&mut self, vt: u8) -> bool {
        let db = utmp_db();
        if let Some(path) = db.as_deref() {
            if let Some(user) = utmp_active_user(path, vt) {
                eprintln!("[ncz-console-saver] vt{vt} skipped: getty/login session for {user:?}");
                return false;
            }
        }
        let dev = PathBuf::from(format!("/dev/tty{vt}"));
        if !can_take_ctty(&dev) {
            eprintln!(
                "[ncz-console-saver] vt{vt} skipped: controlling-terminal probe failed \
                 (an open owner holds it)"
            );
            return false;
        }
        true
    }

    fn current_vt(&mut self) -> Option<u8> {
        self.current_vt
    }

    fn set_current_vt(&mut self, vt: u8) {
        self.current_vt = Some(vt);
    }

    fn clear_current_vt(&mut self) {
        self.current_vt = None;
    }
}

fn fake_tty_path(tty0_path: &Path, vt: u8) -> PathBuf {
    tty0_path
        .parent()
        .unwrap_or(Path::new("/dev"))
        .join(format!("tty{vt}"))
}

impl VtLayer for FakeVtLayer {
    fn openqry_count(&mut self) -> Option<u8> {
        vt_openqry_count(&self.tty0_path)
    }

    fn vt_available(&mut self, vt: u8) -> bool {
        if utmp_active_user(&self.utmp_path, vt).is_some() {
            return false;
        }
        // The fake root keeps the tty devices beside the fake `/dev/tty0`.
        let dev = fake_tty_path(&self.tty0_path, vt);
        can_take_ctty(&dev)
    }

    fn current_vt(&mut self) -> Option<u8> {
        self.current_vt
    }

    fn set_current_vt(&mut self, vt: u8) {
        self.current_vt = Some(vt);
    }

    fn clear_current_vt(&mut self) {
        self.current_vt = None;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Build a fake utmp record with an explicit type, line and user.
    /// The buffer is zero-initialised, so short values are NUL-padded exactly
    /// like glibc writes them; over-long values are truncated to the field
    /// width instead of panicking.
    fn utmp_record(ut_type: i16, line: &str, user: &str) -> [u8; UTMP_SIZE] {
        let mut e = [0u8; UTMP_SIZE];
        e[UT_TYPE_OFF..UT_TYPE_OFF + 2].copy_from_slice(&ut_type.to_ne_bytes());
        let line = line.as_bytes();
        let n = line.len().min(UT_LINESIZE);
        e[UT_LINE_OFF..UT_LINE_OFF + n].copy_from_slice(&line[..n]);
        let user = user.as_bytes();
        let m = user.len().min(UT_NAMESIZE);
        e[UT_USER_OFF..UT_USER_OFF + m].copy_from_slice(&user[..m]);
        e
    }

    /// A `USER_PROCESS` record for `tty{vt}`.
    fn utmp_entry(vt: u8, user: &str) -> [u8; UTMP_SIZE] {
        utmp_record(USER_PROCESS, &format!("tty{vt}"), user)
    }

    fn write_utmp(root: &Path, entries: &[[u8; UTMP_SIZE]]) {
        std::fs::create_dir_all(root.join("run")).unwrap();
        let mut buf = Vec::new();
        for e in entries {
            buf.extend_from_slice(e);
        }
        std::fs::write(root.join("run/utmp"), buf).unwrap();
    }

    fn scratch(name: &str) -> PathBuf {
        let dir = std::env::temp_dir().join(format!("ncz-vt-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        dir
    }

    #[test]
    fn fake_tty_path_stays_under_root() {
        assert_eq!(
            fake_tty_path(Path::new("root/dev/tty0"), 7),
            PathBuf::from("root/dev/tty7")
        );
    }

    #[test]
    fn occupied_utmp_types_include_empty_login_names() {
        let dir = scratch("types");
        write_utmp(
            &dir,
            &[
                utmp_record(INIT_PROCESS, "tty1", ""),
                utmp_record(LOGIN_PROCESS, "tty2", ""),
                utmp_record(USER_PROCESS, "tty3", "user"),
                utmp_record(DEAD_PROCESS, "tty4", "user"),
            ],
        );
        for vt in 1..=3 {
            assert!(utmp_active_user(&dir.join("run/utmp"), vt).is_some());
        }
        assert!(utmp_active_user(&dir.join("run/utmp"), 4).is_none());
        std::fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn probe_preserves_daemon_controlling_terminal() {
        fn tty_nr() -> i64 {
            let stat = std::fs::read_to_string("/proc/self/stat").unwrap();
            stat.rsplit_once(')')
                .unwrap()
                .1
                .split_whitespace()
                .nth(4)
                .unwrap()
                .parse()
                .unwrap()
        }
        let before = tty_nr();
        let mut master = -1;
        let mut slave = -1;
        assert_eq!(
            unsafe {
                libc::openpty(
                    &mut master,
                    &mut slave,
                    std::ptr::null_mut(),
                    std::ptr::null(),
                    std::ptr::null(),
                )
            },
            0
        );
        let mut name = [0 as libc::c_char; 256];
        assert_eq!(
            unsafe { libc::ttyname_r(slave, name.as_mut_ptr(), name.len()) },
            0
        );
        let path = unsafe { std::ffi::CStr::from_ptr(name.as_ptr()) }
            .to_str()
            .unwrap()
            .to_owned();
        assert!(can_take_ctty(Path::new(&path)));
        assert_eq!(tty_nr(), before);
        unsafe {
            libc::close(master);
            libc::close(slave);
        }
    }

    #[test]
    fn record_layout_matches_the_glibc_struct() {
        // The C ABI is the authority: take the real offsets and size from
        // libc and pin our constants to them.
        assert_eq!(
            std::mem::size_of::<libc::utmpx>(),
            UTMP_SIZE,
            "struct utmp/utmpx is 384 bytes on x86_64/aarch64"
        );
        let want_line = std::mem::offset_of!(libc::utmpx, ut_line);
        let want_user = std::mem::offset_of!(libc::utmpx, ut_user);
        let want_type = std::mem::offset_of!(libc::utmpx, ut_type);
        assert_eq!(UT_LINE_OFF, want_line);
        assert_eq!(UT_USER_OFF, want_user);
        assert_eq!(UT_TYPE_OFF, want_type);
        assert_eq!(want_line, 8);
        assert_eq!(want_user, 44);
    }

    #[test]
    fn synthetic_user_process_record_finds_tty2() {
        let dir = scratch("utmp3");
        write_utmp(&dir, &[utmp_entry(2, "root")]);
        assert_eq!(
            utmp_active_user(&dir.join("run/utmp"), 2),
            Some("root".to_string())
        );
        assert_eq!(utmp_active_user(&dir.join("run/utmp"), 3), None);
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn dead_process_record_is_ignored() {
        // A ended session leaves its DEAD_PROCESS record behind; it must not
        // keep the VT out of the free list.
        let dir = scratch("dead");
        write_utmp(&dir, &[utmp_record(DEAD_PROCESS, "tty2", "root")]);
        assert_eq!(utmp_active_user(&dir.join("run/utmp"), 2), None);
        assert!(parse_utmp(&std::fs::read(dir.join("run/utmp")).unwrap()).is_empty());
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn records_after_the_first_are_parsed_at_384_byte_stride() {
        // With the old 256-byte stride record #2 was read from the middle of
        // record #1 and never matched. The second record is the live one.
        let dir = scratch("stride");
        write_utmp(
            &dir,
            &[
                utmp_record(DEAD_PROCESS, "tty1", "root"),
                utmp_entry(2, "alice"),
                utmp_record(DEAD_PROCESS, "tty3", "bob"),
            ],
        );
        assert_eq!(
            utmp_active_user(&dir.join("run/utmp"), 2),
            Some("alice".to_string())
        );
        assert_eq!(utmp_active_user(&dir.join("run/utmp"), 3), None);
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn utmp_entry_truncates_overlong_fields() {
        // Must not panic, and the record must still parse (truncated).
        let long_user = "u".repeat(UT_NAMESIZE + 10);
        let dir = scratch("long");
        write_utmp(&dir, &[utmp_entry(2, &long_user)]);
        assert_eq!(
            utmp_active_user(&dir.join("run/utmp"), 2),
            Some("u".repeat(UT_NAMESIZE))
        );
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn utmp_entry_short_values_are_nul_padded() {
        // Short `line`/`user` leave trailing zeroes (kernel layout), so a
        // residue-free buffer parses to exactly the short value.
        let e = utmp_entry(3, "a");
        assert_eq!(&e[UT_LINE_OFF..UT_LINE_OFF + 4], b"tty3");
        assert_eq!(e[UT_LINE_OFF + 4], 0, "line must be NUL-terminated");
        assert_eq!(e[UT_USER_OFF], b'a');
        assert_eq!(e[UT_USER_OFF + 1], 0, "user must be NUL-terminated");
    }

    #[test]
    fn empty_and_short_files_are_harmless() {
        let dir = scratch("short");
        std::fs::create_dir_all(dir.join("run")).unwrap();
        std::fs::write(dir.join("run/utmp"), b"junk").unwrap();
        assert_eq!(utmp_active_user(&dir.join("run/utmp"), 2), None);
        assert_eq!(utmp_active_user(&dir.join("run/missing"), 2), None);
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn utmp_search_order_prefers_run_utmp() {
        // The historical /etc/utmp path is not in the search list at all.
        assert_eq!(UTMP_PATHS[0], "/run/utmp");
        assert_eq!(UTMP_PATHS[1], "/var/run/utmp");
        assert!(!UTMP_PATHS.iter().any(|p| p.starts_with("/etc/")));
    }

    #[test]
    fn fake_layer_skips_utmp_claimed_vt() {
        let dir = scratch("layer");
        std::fs::create_dir_all(dir.join("dev")).unwrap();
        // A regular file is openable; `TIOCSCTTY` fails on it (not a tty),
        // so without a utmp record the probe would report "busy". Give it a
        // utmp record so we exercise the getty-skip path deterministically.
        write_utmp(&dir, &[utmp_entry(2, "root")]);
        let mut layer = FakeVtLayer::default();
        layer.with_root(&dir);
        assert!(
            !layer.vt_available(2),
            "vt2 has a getty/login session in run/utmp"
        );
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn failover_remainder_drops_the_failed_head() {
        let pick = FreeVt {
            vt: 3,
            remaining: vec![4, 5],
        };
        assert_eq!(pick.without_first(), vec![4, 5]);
        let last = FreeVt {
            vt: 5,
            remaining: vec![],
        };
        assert!(last.without_first().is_empty());
    }

    /// Scripted layer: no filesystem, no ioctls. `busy` VTs fail the
    /// availability probe exactly like an agetty-owned console would
    /// (utmp session or a failed `TIOCSCTTY` probe).
    struct MockVtLayer {
        openqry: Option<u8>,
        busy: Vec<u8>,
        current: Option<u8>,
    }

    impl VtLayer for MockVtLayer {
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

    #[test]
    fn agetty_on_vt2_selects_vt3_with_failover_remainder() {
        // Stock install: `VT_OPENQRY` answers vt2, but agetty on tty2 owns
        // it, so vt2 must be skipped and vt3 chosen.
        let mut layer = MockVtLayer {
            openqry: Some(2),
            busy: vec![2],
            current: None,
        };
        let pick = pick_free_vt(&mut layer).expect("vt3 is free");
        assert_eq!(pick.vt, 3, "agetty-owned vt2 is skipped");
        assert!(
            !pick.remaining.contains(&2),
            "a busy VT never appears in the failover list"
        );
    }

    #[test]
    fn all_candidates_busy_is_a_global_failure() {
        let mut layer = MockVtLayer {
            openqry: Some(2),
            busy: (2..=9).collect(),
            current: None,
        };
        assert_eq!(
            pick_free_vt(&mut layer),
            None,
            "no verified-free VT left: the caller counts a global failure"
        );
    }

    #[test]
    fn probe_failure_fails_over_to_next_candidate() {
        // vt3's `TIOCSCTTY` probe fails (another open owner): vt4 wins and
        // the remainder still lists the VT after it.
        let mut layer = MockVtLayer {
            openqry: Some(3),
            busy: vec![3],
            current: None,
        };
        let pick = pick_free_vt(&mut layer).expect("vt4 is free");
        assert_eq!(pick.vt, 4);
        assert!(pick.remaining.contains(&5));
    }

    #[test]
    fn no_openqry_answer_means_no_selection() {
        let mut layer = MockVtLayer {
            openqry: None,
            busy: vec![],
            current: None,
        };
        assert_eq!(pick_free_vt(&mut layer), None);
    }

    #[test]
    fn sticky_current_vt_is_preferred_while_still_free() {
        let mut layer = MockVtLayer {
            openqry: Some(2),
            busy: vec![],
            current: Some(3),
        };
        let pick = pick_free_vt(&mut layer).expect("free VTs");
        assert_eq!(pick.vt, 3, "the running VT is kept while still free");
        // When the running VT goes busy, the next free candidate wins.
        layer.busy.push(3);
        let pick = pick_free_vt(&mut layer).expect("free VTs");
        assert_eq!(pick.vt, 2);
    }
}
