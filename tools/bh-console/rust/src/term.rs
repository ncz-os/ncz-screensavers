//! Terminal plumbing: size, cbreak stdin, the alternate screen, and clean
//! restoration on any exit path (including SIGINT, SIGTERM and SIGHUP).
//!
//! The Python reference does this with `termios`/`tty`/`select` plus a `finally`
//! block. A `finally` block does not run when a signal kills the process, so
//! here the restore path is driven by a self-pipe instead: the signal handler
//! only writes one byte, and the main loop notices it, leaves, and restores the
//! terminal from `Drop`.

use std::os::fd::RawFd;
use std::sync::atomic::{AtomicBool, AtomicI32, Ordering};

static QUIT: AtomicBool = AtomicBool::new(false);
static RESIZE: AtomicBool = AtomicBool::new(false);
static WAKE_W: AtomicI32 = AtomicI32::new(-1);

/// Default terminal size when stdout is not a tty (the reference's
/// `shutil.get_terminal_size((110, 40))` fallback).
const DEFAULT_SIZE: (usize, usize) = (110, 40);

fn is_tty(fd: RawFd) -> bool {
    // SAFETY: `isatty` takes a file descriptor and has no memory effects.
    unsafe { libc::isatty(fd) == 1 }
}

/// Terminal size from `TIOCGWINSZ`, falling back to `$COLUMNS`/`$LINES` and then
/// to the reference's default.
pub fn terminal_size() -> (usize, usize) {
    let mut ws: libc::winsize = unsafe { std::mem::zeroed() };
    for fd in [libc::STDOUT_FILENO, libc::STDIN_FILENO, libc::STDERR_FILENO] {
        // SAFETY: `ioctl` writes a `winsize` into `&mut ws`.
        let rc = unsafe { libc::ioctl(fd, libc::TIOCGWINSZ, &mut ws) };
        if rc == 0 && ws.ws_col > 0 && ws.ws_row > 0 {
            return (ws.ws_col as usize, ws.ws_row as usize);
        }
    }
    let env = |k: &str| std::env::var(k).ok().and_then(|v| v.parse::<usize>().ok());
    match (env("COLUMNS"), env("LINES")) {
        (Some(c), Some(l)) if c > 0 && l > 0 => (c, l),
        _ => DEFAULT_SIZE,
    }
}

/// Write a byte to the wake pipe, ignoring errors (a full pipe already means
/// "wake up").
fn wake() {
    let fd = WAKE_W.load(Ordering::Relaxed);
    if fd >= 0 {
        let b = [1u8];
        // SAFETY: `write` to a pipe we own; a short write only loses a redundant wake.
        unsafe {
            libc::write(fd, b.as_ptr() as *const libc::c_void, 1);
        }
    }
}

extern "C" fn on_term_signal(_sig: libc::c_int) {
    QUIT.store(true, Ordering::SeqCst);
    wake();
}

extern "C" fn on_winch(_sig: libc::c_int) {
    RESIZE.store(true, Ordering::SeqCst);
    wake();
}

/// Install the handlers once.
fn install_signals() {
    // SAFETY: `sigaction` is handed a fully initialised struct whose `sa_sigaction`
    // is our own `extern "C" fn`; the handlers touch only atomics and `write(2)`,
    // both async-signal-safe.
    unsafe {
        let mut sa: libc::sigaction = std::mem::zeroed();
        sa.sa_sigaction = on_term_signal as *const () as usize;
        libc::sigemptyset(&mut sa.sa_mask);
        sa.sa_flags = 0;
        for sig in [libc::SIGINT, libc::SIGTERM, libc::SIGHUP] {
            libc::sigaction(sig, &sa, std::ptr::null_mut());
        }
        sa.sa_sigaction = on_winch as *const () as usize;
        libc::sigaction(libc::SIGWINCH, &sa, std::ptr::null_mut());
        // A closed stdout should end the program, not kill it mid-restore.
        let mut ign: libc::sigaction = std::mem::zeroed();
        ign.sa_sigaction = libc::SIG_IGN;
        libc::sigemptyset(&mut ign.sa_mask);
        libc::sigaction(libc::SIGPIPE, &ign, std::ptr::null_mut());
    }
}

/// A cbreak terminal on the alternate screen that restores itself on drop.
pub struct RawTerm {
    fd: RawFd,
    orig: Option<libc::termios>,
    wake_r: RawFd,
    /// Set once a key has been seen, so `wait` keeps returning `true`.
    quit: bool,
    resize: Option<(usize, usize)>,
}

impl RawTerm {
    /// Enter raw-ish (cbreak) mode with a hidden cursor on the alternate screen.
    pub fn enter() -> std::io::Result<Self> {
        let fd = libc::STDIN_FILENO;
        if !is_tty(fd) {
            return Err(std::io::Error::new(
                std::io::ErrorKind::NotConnected,
                "stdin is not a terminal",
            ));
        }
        install_signals();
        QUIT.store(false, Ordering::SeqCst);
        RESIZE.store(false, Ordering::SeqCst);

        // A self-pipe so a signal can interrupt the `poll` below.
        let mut fds = [0 as libc::c_int; 2];
        // SAFETY: `pipe` writes two descriptors into `fds`.
        if unsafe { libc::pipe(fds.as_mut_ptr()) } != 0 {
            return Err(std::io::Error::last_os_error());
        }
        for f in fds {
            // SAFETY: both descriptors are ours; CLOEXEC is advisory.
            unsafe {
                libc::fcntl(f, libc::F_SETFL, libc::O_NONBLOCK);
                libc::fcntl(f, libc::F_SETFD, libc::FD_CLOEXEC);
            }
        }
        WAKE_W.store(fds[1], Ordering::SeqCst);

        let mut orig = unsafe { std::mem::zeroed::<libc::termios>() };
        // SAFETY: `tcgetattr` writes the current settings into `orig`.
        if unsafe { libc::tcgetattr(fd, &mut orig) } != 0 {
            return Err(std::io::Error::last_os_error());
        }
        let mut raw = orig;
        // cbreak: no line buffering, no echo, but ISIG stays on so Ctrl-C and
        // friends still reach the handlers; IXON off so Ctrl-S cannot freeze us.
        raw.c_lflag &= !(libc::ICANON | libc::ECHO);
        raw.c_iflag &= !(libc::IXON | libc::ICRNL);
        raw.c_cc[libc::VMIN] = 0;
        raw.c_cc[libc::VTIME] = 0;
        // SAFETY: `tcsetattr` applies the settings we just derived.
        if unsafe { libc::tcsetattr(fd, libc::TCSADRAIN, &raw) } != 0 {
            return Err(std::io::Error::last_os_error());
        }

        let mut t = RawTerm {
            fd,
            orig: Some(orig),
            wake_r: fds[0],
            quit: false,
            resize: None,
        };
        // Alternate screen + hidden cursor, when the terminal supports it.
        t.write_all(b"\x1b[?1049h\x1b[?25l");
        Ok(t)
    }

    /// Write raw bytes to stdout.
    pub fn write_all(&mut self, bytes: &[u8]) {
        let mut off = 0;
        while off < bytes.len() {
            // SAFETY: `write` into an fd we do not own exclusively; std stdout is
            // not in use here because we never touch `println!` in the loop.
            let n = unsafe {
                libc::write(
                    libc::STDOUT_FILENO,
                    bytes[off..].as_ptr() as *const libc::c_void,
                    bytes.len() - off,
                )
            };
            if n <= 0 {
                // EINTR or a closed terminal: give up rather than spin.
                if n < 0
                    && std::io::Error::last_os_error().kind() == std::io::ErrorKind::Interrupted
                {
                    continue;
                }
                return;
            }
            off += n as usize;
        }
    }

    /// True once a key has been pressed or a fatal signal has arrived.
    pub fn should_quit(&self) -> bool {
        self.quit || QUIT.load(Ordering::SeqCst)
    }

    /// A pending resize from SIGWINCH, if any.
    pub fn take_resize(&mut self) -> Option<(usize, usize)> {
        self.resize.take()
    }

    /// Wait up to `timeout` for input; returns `true` when the loop should stop.
    pub fn wait(&mut self, timeout: std::time::Duration) -> bool {
        // SAFETY: `pollfd` is a plain struct we fully initialise.
        let mut pfds = [
            libc::pollfd {
                fd: self.fd,
                events: libc::POLLIN,
                revents: 0,
            },
            libc::pollfd {
                fd: self.wake_r,
                events: libc::POLLIN,
                revents: 0,
            },
        ];
        let ms = timeout.as_millis().min(i32::MAX as u128) as i32;
        // SAFETY: `poll` only reads and writes the array we pass.
        let rc = unsafe { libc::poll(pfds.as_mut_ptr(), 2, ms.max(1)) };
        if rc < 0 {
            let err = std::io::Error::last_os_error();
            if err.kind() == std::io::ErrorKind::Interrupted {
                return self.should_quit();
            }
            return true;
        }
        if pfds[1].revents & libc::POLLIN != 0 {
            // Drain the self-pipe.
            let mut buf = [0u8; 64];
            // SAFETY: draining a pipe we own.
            unsafe {
                while libc::read(
                    self.wake_r,
                    buf.as_mut_ptr() as *mut libc::c_void,
                    buf.len(),
                ) > 0
                {}
            }
            if RESIZE.swap(false, Ordering::SeqCst) {
                self.resize = Some(terminal_size());
            }
            if QUIT.load(Ordering::SeqCst) {
                return true;
            }
        }
        if pfds[0].revents & (libc::POLLIN | libc::POLLHUP | libc::POLLERR) != 0 {
            let mut buf = [0u8; 256];
            // SAFETY: reading from stdin into a local buffer.
            let n =
                unsafe { libc::read(self.fd, buf.as_mut_ptr() as *mut libc::c_void, buf.len()) };
            if n > 0 {
                // Any key exits (the reference breaks on any readable input).
                self.quit = true;
                return true;
            }
            if n == 0 && pfds[0].revents & libc::POLLHUP != 0 {
                self.quit = true;
                return true;
            }
        }
        self.should_quit()
    }
}

/// Restore the screen and the terminal settings.
fn restore(fd: RawFd, orig: &Option<libc::termios>) {
    let msg = b"\x1b[0m\x1b[?25h\x1b[?1049l";
    let mut off = 0;
    while off < msg.len() {
        // SAFETY: plain `write` to stdout.
        let n = unsafe {
            libc::write(
                libc::STDOUT_FILENO,
                msg[off..].as_ptr() as *const libc::c_void,
                msg.len() - off,
            )
        };
        if n <= 0 {
            if n < 0 && std::io::Error::last_os_error().kind() == std::io::ErrorKind::Interrupted {
                continue;
            }
            break;
        }
        off += n as usize;
    }
    if let Some(o) = orig {
        // SAFETY: `tcsetattr` restores settings we captured at entry.
        unsafe {
            libc::tcsetattr(fd, libc::TCSADRAIN, o);
        }
    }
}

impl Drop for RawTerm {
    fn drop(&mut self) {
        restore(self.fd, &self.orig);
        if self.wake_r >= 0 {
            // SAFETY: closing a descriptor we opened in `enter`.
            unsafe {
                libc::close(self.wake_r);
            }
            self.wake_r = -1;
        }
        let w = WAKE_W.swap(-1, Ordering::SeqCst);
        if w >= 0 {
            // SAFETY: closing the other end of the pipe we opened.
            unsafe {
                libc::close(w);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn size_fallback_is_sane() {
        let (c, r) = terminal_size();
        assert!(c > 0 && r > 0);
    }
}
