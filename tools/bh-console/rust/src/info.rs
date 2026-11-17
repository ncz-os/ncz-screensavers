//! The information panel: hostname, IPs, OS, kernel, uptime, load, memory, disk,
//! temperature and time. All of it is read straight from `/proc`, `/sys` and
//! `/etc/os-release`; addresses come from `getifaddrs(3)`, so nothing is
//! shelled out to.
//!
//! Every parser takes its text as an argument so the unit tests can run it
//! against fixture files; the thin `_from` wrappers read the real system.

use std::ffi::CStr;

/// What a panel line is: heading, address, or ordinary text.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Kind {
    Heading,
    Ip,
    Normal,
}

/// One line of the panel.
#[derive(Clone, PartialEq, Eq, Debug)]
pub struct InfoLine {
    pub text: String,
    pub kind: Kind,
}

/// Read a file, returning `default` on any error (the reference's `_read`).
fn read_or(path: &str, default: &str) -> String {
    std::fs::read_to_string(path).unwrap_or_else(|_| default.to_string())
}

/// Extract `PRETTY_NAME` from `/etc/os-release` contents.
pub fn pretty_name(os_release: &str) -> String {
    for line in os_release.lines() {
        if let Some(rest) = line.strip_prefix("PRETTY_NAME=") {
            return rest.trim().trim_matches('"').to_string();
        }
    }
    String::new()
}

/// Format uptime seconds as `Nd Nh` or `Nh Nm`.
pub fn format_uptime(seconds: f64) -> String {
    let up = if seconds.is_finite() && seconds > 0.0 {
        seconds
    } else {
        0.0
    };
    let d = (up / 86400.0).floor() as u64;
    let h = ((up % 86400.0) / 3600.0).floor() as u64;
    let m = ((up % 3600.0) / 60.0).floor() as u64;
    if d > 0 {
        format!("{d}d {h}h")
    } else {
        format!("{h}h {m}m")
    }
}

/// Parse `MemTotal` and `MemAvailable` (in kB) out of `/proc/meminfo` contents.
pub fn parse_meminfo(text: &str) -> (u64, u64) {
    let mut total = 0u64;
    let mut avail = 0u64;
    for line in text.lines() {
        let (k, v) = match line.split_once(':') {
            Some(kv) => kv,
            None => continue,
        };
        let key = k.trim();
        if key != "MemTotal" && key != "MemAvailable" {
            continue;
        }
        let n = v
            .split_whitespace()
            .next()
            .and_then(|s| s.parse::<u64>().ok())
            .unwrap_or(0);
        if key == "MemTotal" {
            total = n;
        } else {
            avail = n;
        }
    }
    (total, avail)
}

/// Parse the first number of `/proc/uptime` contents.
pub fn parse_uptime(text: &str) -> f64 {
    text.split_whitespace()
        .next()
        .and_then(|s| s.parse::<f64>().ok())
        .unwrap_or(0.0)
}

/// Parse a thermal-zone `temp` file (millidegrees), or `None` when it is not a
/// plausible reading (the reference requires a digit string above 1000).
pub fn parse_thermal(text: &str) -> Option<i64> {
    let v = text.trim();
    if v.is_empty() || !v.bytes().all(|b| b.is_ascii_digit()) {
        return None;
    }
    let n: i64 = v.parse().ok()?;
    if n > 1000 {
        Some(n / 1000)
    } else {
        None
    }
}

/// Render the `root used/total GB` string from `statvfs` numbers.
pub fn format_disk(f_blocks: u64, f_frsize: u64, f_bfree: u64) -> String {
    let total = f_blocks as f64 * f_frsize as f64 / 1e9;
    let used = (f_blocks - f_bfree) as f64 * f_frsize as f64 / 1e9;
    format!("root {used:.0}/{total:.0} GB")
}

/// The reference's `"%a %d %b %H:%M"` stamp for a UNIX timestamp, in **local**
/// time.
///
/// The reference calls `time.strftime`, which honours `TZ` and `/etc/localtime`.
/// `localtime_r` gives exactly that without dragging in a timezone database, and
/// falls back to UTC if the call fails.
pub fn format_stamp(unix: i64) -> String {
    // SAFETY: `localtime_r` writes a `struct tm` into the zeroed storage we hand
    // it and reads only its own timezone state; it is the thread-safe form.
    let tm = unsafe {
        let t = unix as libc::time_t;
        let mut out: libc::tm = std::mem::zeroed();
        if libc::localtime_r(&t, &mut out).is_null() {
            None
        } else {
            Some(out)
        }
    };
    match tm {
        Some(tm) => format_tm(tm.tm_wday, tm.tm_mon, tm.tm_mday, tm.tm_hour, tm.tm_min),
        None => {
            let (y, m, d) = civil_from_days(unix.div_euclid(86_400));
            let _ = y;
            let secs = unix.rem_euclid(86_400);
            let wd = (unix.div_euclid(86_400) + 4).rem_euclid(7) as i32;
            format_tm(
                wd,
                (m - 1) as i32,
                d as i32,
                (secs / 3600) as i32,
                ((secs % 3600) / 60) as i32,
            )
        }
    }
}

/// Assemble the stamp from broken-down fields.
fn format_tm(wday: i32, mon0: i32, mday: i32, hour: i32, min: i32) -> String {
    const MONTHS: [&str; 12] = [
        "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    ];
    const WDAYS: [&str; 7] = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"];
    format!(
        "{} {:02} {} {:02}:{:02}",
        WDAYS[(wday.rem_euclid(7)) as usize],
        mday,
        MONTHS[(mon0.rem_euclid(12)) as usize],
        hour,
        min
    )
}

/// Howard Hinnant's days-to-civil algorithm.
fn civil_from_days(z: i64) -> (i64, u32, u32) {
    let z = z + 719_468;
    let era = if z >= 0 { z } else { z - 146_096 } / 146_097;
    let doe = (z - era * 146_097) as u64;
    let yoe = (doe - doe / 1460 + doe / 36_524 - doe / 146_096) / 365;
    let y = yoe as i64 + era * 400;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = (doy - (153 * mp + 2) / 5 + 1) as u32;
    let m = if mp < 10 { mp + 3 } else { mp - 9 } as u32;
    (if m <= 2 { y + 1 } else { y }, m, d)
}

/// Global IPv4 addresses from `getifaddrs(3)`, in interface order, de-duped.
pub fn local_ipv4() -> Vec<String> {
    let mut ips: Vec<String> = Vec::new();
    // SAFETY: `getifaddrs` fills a malloc'd linked list that we walk read-only
    // and release with `freeifaddrs` once, after the walk.
    unsafe {
        let mut head: *mut libc::ifaddrs = std::ptr::null_mut();
        if libc::getifaddrs(&mut head) != 0 {
            return ips;
        }
        let mut cur = head;
        while !cur.is_null() {
            let ifa = &*cur;
            if !ifa.ifa_addr.is_null() && (*ifa.ifa_addr).sa_family as i32 == libc::AF_INET {
                let sin = &*(ifa.ifa_addr as *const libc::sockaddr_in);
                let addr = u32::from_be(sin.sin_addr.s_addr);
                // Skip loopback and link-local (169.254/16), which `ip ... scope
                // global` also excludes.
                let is_loopback = (addr >> 24) == 127;
                let is_link_local = (addr >> 16) == 0xA9FE;
                if !is_loopback && !is_link_local {
                    let s = format!(
                        "{}.{}.{}.{}",
                        (addr >> 24) & 0xFF,
                        (addr >> 16) & 0xFF,
                        (addr >> 8) & 0xFF,
                        addr & 0xFF
                    );
                    if !ips.contains(&s) {
                        ips.push(s);
                    }
                }
            }
            cur = ifa.ifa_next;
        }
        libc::freeifaddrs(head);
    }
    ips
}

/// Hostname without the trailing NUL.
pub fn hostname() -> String {
    // SAFETY: `gethostname` writes at most `buf.len()` bytes into `buf`; the
    // buffer is zero-initialised, so the `CStr` scan stays in bounds.
    unsafe {
        let mut buf = [0i8; 256];
        if libc::gethostname(buf.as_mut_ptr(), buf.len() - 1) != 0 {
            return String::new();
        }
        CStr::from_ptr(buf.as_ptr()).to_string_lossy().into_owned()
    }
}

/// Read `statvfs` for `/` as `(f_blocks, f_frsize, f_bfree)`, or `None`.
pub fn root_statvfs() -> Option<(u64, u64, u64)> {
    let path = std::ffi::CString::new("/").ok()?;
    // SAFETY: `statvfs` is all-zeroed here and only written by the call.
    unsafe {
        let mut st: libc::statvfs = std::mem::zeroed();
        if libc::statvfs(path.as_ptr(), &mut st) != 0 {
            return None;
        }
        Some((st.f_blocks as u64, st.f_frsize as u64, st.f_bfree as u64))
    }
}

/// Load averages, or zeros when unavailable.
pub fn loadavg() -> (f64, f64, f64) {
    let mut a = [0f64; 3];
    // SAFETY: `getloadavg` writes at most 3 doubles into `a`.
    unsafe {
        if libc::getloadavg(a.as_mut_ptr(), 3) != 3 {
            return (0.0, 0.0, 0.0);
        }
    }
    (a[0], a[1], a[2])
}

/// Everything the panel needs, read from one root prefix.
///
/// `root` is `"/"` in production and a fixture directory in tests; `ip_provider`
/// supplies the address list so tests are hermetic.
pub struct Sources<'a> {
    pub root: String,
    pub ips: &'a dyn Fn() -> Vec<String>,
    pub unix_time: i64,
}

impl Sources<'_> {
    fn read(&self, rel: &str, default: &str) -> String {
        // `root` is "/" in production and a fixture directory ending in "/".
        let joined = if self.root.ends_with('/') {
            format!("{}{}", self.root, rel)
        } else {
            format!("{}/{}", self.root, rel)
        };
        read_or(&joined, default)
    }
}

/// Build the panel lines, exactly like the reference's `system_lines()`.
pub fn system_lines(src: &Sources) -> Vec<InfoLine> {
    let mut lines: Vec<InfoLine> = Vec::new();

    let host = hostname();
    lines.push(InfoLine {
        text: host,
        kind: Kind::Heading,
    });

    let pretty = pretty_name(&src.read("etc/os-release", ""));
    if !pretty.is_empty() {
        lines.push(InfoLine {
            text: pretty,
            kind: Kind::Normal,
        });
    }

    let kernel = src.read("proc/sys/kernel/osrelease", "").trim().to_string();
    let kernel = if kernel.is_empty() {
        // `os.uname().release` has no /proc equivalent on some kernels.
        kernel_from_uname().unwrap_or_default()
    } else {
        kernel
    };

    let up = parse_uptime(&src.read("proc/uptime", "0 0"));
    let upt = format_uptime(up);

    let mut ips = (src.ips)();
    ips.truncate(3);
    if ips.is_empty() {
        lines.push(InfoLine {
            text: "IP  no address".to_string(),
            kind: Kind::Ip,
        });
    } else {
        for ip in ips {
            lines.push(InfoLine {
                text: format!("IP  {ip}"),
                kind: Kind::Ip,
            });
        }
    }

    lines.push(InfoLine {
        text: format!("kernel {kernel}   up {upt}"),
        kind: Kind::Normal,
    });

    let (la, lb, lc) = loadavg();
    let (mt, ma) = parse_meminfo(&src.read("proc/meminfo", ""));
    let mt = mt as f64 / 1_048_576.0;
    let ma = ma as f64 / 1_048_576.0;
    lines.push(InfoLine {
        text: format!(
            "load {la:.2} {lb:.2} {lc:.2}   mem {:.1}/{:.1} GB",
            mt - ma,
            mt
        ),
        kind: Kind::Normal,
    });

    let mut disk = root_statvfs()
        .map(|(b, fr, bf)| format_disk(b, fr, bf))
        .unwrap_or_default();
    let mut temp = String::new();
    for z in 0..4 {
        if let Some(t) =
            parse_thermal(&src.read(&format!("sys/class/thermal/thermal_zone{z}/temp"), ""))
        {
            temp = format!("  {t}C");
            break;
        }
    }
    disk.push_str(&temp);
    let disk = disk.trim().to_string();
    if !disk.is_empty() {
        lines.push(InfoLine {
            text: disk,
            kind: Kind::Normal,
        });
    }

    lines.push(InfoLine {
        text: format_stamp(src.unix_time),
        kind: Kind::Normal,
    });

    lines.retain(|l| !l.text.is_empty());
    lines
}

// `tzset(3)`: re-read `TZ` after the environment changes. Not exported by the
// `libc` crate, so it is declared here.
#[cfg(test)]
extern "C" {
    fn tzset();
}

/// Refresh libc's timezone state from the environment.
#[cfg(test)]
pub fn tz_refresh() {
    // SAFETY: `tzset` takes no arguments and mutates only libc's own state.
    unsafe {
        tzset();
    }
}

/// `uname(2)` release string, as `os.uname().release` gives it.
pub fn kernel_from_uname() -> Option<String> {
    // SAFETY: `uname` writes into a zeroed struct; `release` is a NUL-terminated
    // char array inside it.
    unsafe {
        let mut uts: libc::utsname = std::mem::zeroed();
        if libc::uname(&mut uts) != 0 {
            return None;
        }
        Some(
            CStr::from_ptr(uts.release.as_ptr())
                .to_string_lossy()
                .into_owned(),
        )
    }
}

/// Panel lines from the live system.
pub fn live_lines() -> Vec<InfoLine> {
    let ips = || local_ipv4();
    let src = Sources {
        root: "/".to_string(),
        ips: &ips,
        unix_time: unix_now(),
    };
    system_lines(&src)
}

/// Current UNIX time in whole seconds.
pub fn unix_now() -> i64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_secs() as i64)
        .unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;

    const MEMINFO: &str =
        "MemTotal:       16329432 kB\nMemFree:   2048 kB\nMemAvailable:    8388608 kB\n";

    #[test]
    fn meminfo_parses_total_and_available() {
        assert_eq!(parse_meminfo(MEMINFO), (16_329_432, 8_388_608));
        assert_eq!(parse_meminfo("garbage\n"), (0, 0));
    }

    #[test]
    fn uptime_parses_first_field() {
        assert_eq!(parse_uptime("12345.67 98765.43\n"), 12345.67);
        assert_eq!(parse_uptime(""), 0.0);
    }

    #[test]
    fn uptime_format_matches_reference() {
        assert_eq!(format_uptime(2.0 * 86400.0 + 3.0 * 3600.0), "2d 3h");
        assert_eq!(format_uptime(5.0 * 3600.0 + 42.0 * 60.0), "5h 42m");
        assert_eq!(format_uptime(0.0), "0h 0m");
    }

    #[test]
    fn pretty_name_strips_quotes() {
        let os = "NAME=\"NCZ-OS\"\nPRETTY_NAME=\"NCZ-OS 1.4 (sample)\"\nID=ncz\n";
        assert_eq!(pretty_name(os), "NCZ-OS 1.4 (sample)");
        assert_eq!(pretty_name("ID=foo\n"), "");
    }

    #[test]
    fn thermal_requires_plausible_millidegrees() {
        assert_eq!(parse_thermal("54000\n"), Some(54));
        assert_eq!(parse_thermal("1000\n"), None); // not > 1000
        assert_eq!(parse_thermal(" 70000 \n"), Some(70));
        assert_eq!(parse_thermal("abc\n"), None);
        assert_eq!(parse_thermal(""), None);
        assert_eq!(parse_thermal("-5000\n"), None);
    }

    #[test]
    fn disk_string_matches_reference() {
        // 500e9 bytes total, 200e9 used.
        let s = format_disk(500_000_000, 1000, 300_000_000);
        assert_eq!(s, "root 200/500 GB");
    }

    #[test]
    fn stamp_format() {
        // 2026-11-08 is a Sunday. Pin TZ so the assertion is host-independent;
        // `localtime_r` reads TZ through tzset, so setting the variable here is
        // enough for this process.
        std::env::set_var("TZ", "UTC");
        tz_refresh();
        let s = format_stamp(1_794_141_240);
        assert!(s.starts_with("Sun 08 Nov"), "got {s}");
        assert!(s.ends_with("12:34"), "got {s}");
        std::env::remove_var("TZ");
        tz_refresh();
    }

    #[test]
    fn system_lines_uses_fixtures() {
        let ips = || vec!["192.0.2.3".to_string(), "198.51.100.5".to_string()];
        let src = Sources {
            root: concat!(env!("CARGO_MANIFEST_DIR"), "/tests/fixtures/root/").to_string(),
            ips: &ips,
            unix_time: 1_794_141_240,
        };
        let lines = system_lines(&src);
        let texts: Vec<&str> = lines.iter().map(|l| l.text.as_str()).collect();
        // The hostname comes from `uname` (there is no fixture for it), so only
        // check that the heading is the first line and is non-empty.
        assert_eq!(lines[0].kind, Kind::Heading);
        assert!(!texts[0].is_empty());
        assert!(texts.contains(&"FixtureOS 9.9 (fixture)"), "{texts:?}");
        assert!(texts.contains(&"IP  192.0.2.3"));
        assert!(texts.contains(&"IP  198.51.100.5"));
        assert!(texts.iter().any(|t| t.starts_with("load ")), "{texts:?}");
        assert!(texts.iter().any(|t| t.starts_with("root ")), "{texts:?}");
        assert!(
            texts.iter().any(|t| t.ends_with("C") && t.contains("root")),
            "temperature should be appended to the disk line: {texts:?}"
        );
        assert!(texts.last().unwrap().starts_with("Sun 08 Nov"));
    }
}
