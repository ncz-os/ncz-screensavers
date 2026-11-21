//! ncz-console-saver: idle-driven console screen-saver daemon for the
//! Magnetar Server variant.
//!
//! The pure lifecycle logic lives in [`state`] (unit-tested with a fake clock
//! and fake input) and the configuration parser in [`config`]; the binary in
//! `main.rs` binds them to evdev / logind / tty-atime idle sources, inhibitor
//! probes, VT switching and process management around `ncz-bh-console`.
//!
//! Design contracts (docs/MAGNETAR-SERVER-VARIANT.md):
//!   * the saver runs on a FREE virtual console only (never ttyS*/ttyAMA*),
//!     never forces an occupied one, and the console is restored on any input;
//!   * the daemon owns kernel blanking: it raises `consoleblank` while armed
//!     so the kernel blank is a last-resort backstop behind the saver;
//!   * inhibitors suppress arming: an ncz test lease, KD_GRAPHICS on the
//!     active VT, or a sleep/suspend inhibitor.

pub mod config;
pub mod input;
pub mod state;
pub mod vt;
