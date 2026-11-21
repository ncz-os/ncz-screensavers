//! Pure idle → saver lifecycle state machine (fake clock + fake input in the
//! tests drive `now` and the event calls; nothing here touches the system).
//!
//! Failure accounting is per-VT: a bad start on one console must not poison
//! another, and consecutive Off rounds double the automatic re-arm wait
//! (10 min, 20 min, ... capped at 1 h) so the daemon recovers on its own
//! instead of needing a manual restart. The counter is reset by a clean
//! exit and by a re-arm, after which the daemon retries with a fresh
//! selection.

/// Where the daemon is in the saver lifecycle.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Phase {
    /// Accumulating idle time, waiting to arm the saver.
    Watching,
    /// The saver is (being) run on the free VT.
    Savering,
    /// Gave up after `max_failures` failures; retries once the cool-down
    /// expires (and logs exactly once when entering).
    Off,
}

/// Conditions that must all be clear before the saver may be armed.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct Inhibitors {
    /// An ncz test lease is held (fleet-ops lease-aware blanking contract).
    pub lease: bool,
    /// The active VT is in KD_GRAPHICS (an application owns the console).
    pub graphics: bool,
    /// A sleep/suspend inhibitor is held.
    pub suspend: bool,
}

/// Re-arm back-off after entering [`Phase::Off`]: the first retry waits the
/// base cool-down, then each consecutive Off round doubles it so a
/// permanently broken console does not churn, capped at one hour.
pub const REARM_BASE_SECS: u64 = 600; // 10 minutes
pub const REARM_MAX_SECS: u64 = 3600; // 1 hour

/// Wait before the `n`-th re-arm attempt (`n` = 0 for the first re-arm).
/// Doubling, capped at [`REARM_MAX_SECS`].
pub fn rearm_delay_secs(round: u32) -> u64 {
    REARM_BASE_SECS
        .saturating_mul(1u64 << round.min(16))
        .min(REARM_MAX_SECS)
}

impl Inhibitors {
    pub fn any(&self) -> bool {
        self.lease || self.graphics || self.suspend
    }
}

/// What the executor (main.rs) must do in response to a state transition.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Action {
    /// Spawn the saver on the free VT and chvt to it.
    StartSaver,
    /// Kill the saver by its exact PID, chvt back and restore the console.
    KillSaver,
    /// Restore the VT/console state (used after a saver exit or crash).
    RestoreVt,
    /// Staying off for the cool-down: log exactly one message.
    LogOff,
    /// A spawn/start failed on the current VT (`vt` carries the errno
    /// message). The failure counts for that VT only; the executor then
    /// selects the next free VT — or, if none remain, the failure counts
    /// globally and the cool-down applies.
    StartFailed { vt: u8, reason: String },
}

/// The lifecycle. Time is always passed in (`now`, monotonic seconds) so the
/// tests can use a fake clock; input arrives through [`SaverState::on_input`]
/// so the tests can use fake input.
#[derive(Debug)]
pub struct SaverState {
    pub phase: Phase,
    idle_seconds: u64,
    max_failures: u32,
    /// Seconds after entering `Off` before the daemon retries with a fresh
    /// VT selection; the failure counter is also reset then, so one bad
    /// boot cannot disable the saver permanently.
    cool_down_seconds: u64,
    /// The VT the saver is (or was) running on; `None` when the failure
    /// applies globally (no free VT was left).
    current_vt: u8,
    failures: u32,
    last_input: u64,
    next_attempt_at: u64,
    off_logged: bool,
    /// How many times the daemon has entered [`Phase::Off`] without an
    /// intervening success. Drives the doubling re-arm back-off
    /// ([`rearm_delay_secs`]).
    off_rounds: u32,
}

impl SaverState {
    pub fn new(idle_seconds: u64, max_failures: u32) -> Self {
        SaverState {
            phase: Phase::Watching,
            idle_seconds: idle_seconds.max(1),
            max_failures: max_failures.max(1),
            // One full idle period per failure: default 3 × 180 s = 9 min.
            cool_down_seconds: idle_seconds
                .max(1)
                .saturating_mul(max_failures.max(1) as u64),
            current_vt: 0,
            failures: 0,
            last_input: 0,
            next_attempt_at: 0,
            off_logged: false,
            off_rounds: 0,
        }
    }

    /// Consecutive Off rounds so far (drives the re-arm back-off).
    /// The configured failure limit.
    pub fn max_failures(&self) -> u32 {
        self.max_failures
    }

    /// Seconds of cool-down after entering [`Phase::Off`].
    pub fn cool_down_seconds(&self) -> u64 {
        self.cool_down_seconds
    }

    /// Consecutive Off rounds so far (drives the re-arm back-off).
    pub fn off_rounds(&self) -> u32 {
        self.off_rounds
    }

    /// Global failure count (local per-VT failovers never increment this).
    /// Test accessor: the executor uses [`Action`] counts, not this.
    pub fn failures_for_test(&self) -> u32 {
        self.failures
    }

    /// Idle seconds since the last input event.
    pub fn idle_for(&self, now: u64) -> u64 {
        now.saturating_sub(self.last_input)
    }

    /// Any input event (key, mouse, evdev) at `now`.
    pub fn on_input(&mut self, now: u64) -> Vec<Action> {
        self.last_input = now;
        if self.phase == Phase::Savering {
            self.phase = Phase::Watching;
            vec![Action::KillSaver]
        } else {
            Vec::new()
        }
    }

    /// Periodic evaluation. While any inhibitor is active the idle timer is
    /// held at zero, so releasing a lease or leaving graphics mode always
    /// requires a fresh idle period before the saver arms.
    pub fn tick(&mut self, now: u64, inh: Inhibitors) -> Vec<Action> {
        if self.phase == Phase::Off {
            // Retry after the cool-down; the counter is reset so a run that
            // eventually succeeds (or fails freshly) starts from zero.
            if now >= self.next_attempt_at {
                self.phase = Phase::Watching;
                self.failures = 0;
                self.current_vt = 0;
                // The cool-down already served the wait; do not demand a
                // second full idle period before the fresh attempt.
                self.next_attempt_at = 0;
            } else {
                return Vec::new();
            }
        }
        if inh.any() {
            self.last_input = now;
            return Vec::new();
        }
        if self.phase == Phase::Savering {
            return Vec::new();
        }
        if now >= self.next_attempt_at && self.idle_for(now) >= self.idle_seconds {
            self.phase = Phase::Savering;
            return vec![Action::StartSaver];
        }
        Vec::new()
    }

    /// The saver process exited. `clean` = exited by itself (keypress or its
    /// own `--idle` cap); anything else is a crash.
    pub fn on_saver_exit(&mut self, now: u64, clean: bool) -> Vec<Action> {
        self.last_input = now;
        if clean {
            self.failures = 0;
            self.off_rounds = 0;
            self.phase = Phase::Watching;
            return vec![Action::RestoreVt];
        }
        let entered_off = self.apply_failure(now, self.current_vt);
        if entered_off {
            // The stay-off notice fires here (exactly once), alongside the
            // restore, so the executor logs it with the failure that caused
            // it — not later in the tick loop.
            vec![Action::RestoreVt, Action::LogOff]
        } else {
            vec![Action::RestoreVt]
        }
    }

    /// A spawn or VT switch failed for `vt`. The failure is recorded for that
    /// VT; if `remaining` is empty the executor tried every available free
    /// VT, so the failure counts globally (`vt = 0`).
    pub fn on_start_failed(
        &mut self,
        now: u64,
        vt: u8,
        remaining: &[u8],
        reason: &str,
    ) -> Vec<Action> {
        let global = remaining.is_empty();
        if !global {
            // Another free VT is available: this failure is local and does
            // NOT count toward the global failure limit — the executor
            // switches VT and retries immediately.
            self.current_vt = 0;
            return vec![Action::StartFailed {
                vt,
                reason: reason.to_string(),
            }];
        }
        let entered_off = self.apply_failure(now, vt);
        let mut acts = vec![Action::StartFailed {
            vt,
            reason: reason.to_string(),
        }];
        if entered_off {
            acts.push(Action::LogOff);
        }
        acts
    }

    /// Record one failure (`vt` = the VT it applies to, `0` = every VT) and
    /// decide between backing off and entering [`Phase::Off`].
    /// Returns `true` when this failure put the daemon into [`Phase::Off`]
    /// (the caller emits the one-time [`Action::LogOff`]).
    /// Entering Off uses the re-arm back-off ([`rearm_delay_secs`],
    /// doubling per consecutive Off round, capped at one hour) instead of
    /// the old fixed cool-down, so the daemon re-arms on its own instead of
    /// needing a manual restart; recovery clears the round counter.
    fn apply_failure(&mut self, now: u64, vt: u8) -> bool {
        self.failures += 1;
        self.current_vt = vt;
        if self.failures >= self.max_failures {
            self.phase = Phase::Off;
            if !self.off_logged {
                self.off_logged = true;
            }
            // Off re-arms automatically after a doubling back-off (10 min,
            // 20 min, 40 min, ... capped at 1 h) instead of staying off
            // until a manual restart; recovery clears the round counter.
            self.next_attempt_at = now.saturating_add(rearm_delay_secs(self.off_rounds));
            self.off_rounds = self.off_rounds.saturating_add(1);
            true
        } else {
            self.phase = Phase::Watching;
            // Retry after the next idle period, backing off on repeated
            // failure: 1x, 2x, 4x ... the idle period.
            let backoff = self
                .idle_seconds
                .saturating_mul(1u64 << (self.failures - 1).min(16));
            self.next_attempt_at = now.saturating_add(backoff);
            false
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const INH_CLEAR: Inhibitors = Inhibitors {
        lease: false,
        graphics: false,
        suspend: false,
    };

    /// Fake VT table: the daemon's free-VT candidates are 2 and 3, but the
    /// executor's fake layer reports vt2 as busy (getty owns it), so the
    /// failure on vt2 must not count and the retry must land on vt3.
    struct FakeVts {
        vt2_busy: bool,
        current: u8,
    }

    impl FakeVts {
        fn pick_free_vt(&mut self) -> Option<u8> {
            if !self.vt2_busy && (self.current == 0 || self.current == 2) {
                self.current = 2;
                Some(2)
            } else if self.current != 3 && self.vt2_busy {
                self.current = 3;
                Some(3)
            } else {
                Some(self.current)
            }
        }
    }

    #[test]
    fn fake_vt_layer_getty_on_first_free_vt_fails_over_to_next() {
        let mut s = SaverState::new(10, 3);
        assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
        let mut f = FakeVts {
            vt2_busy: false,
            current: 0,
        };
        let vt = f.pick_free_vt().expect("vt2 is free in the fake table");
        assert_eq!(vt, 2);
        // getty grabbed vt2: spawn fails. Another free VT (vt3) remains, so
        // this must NOT count toward max_failures...
        let acts = s.on_start_failed(11, vt, &[3], "Operation not permitted (os error 1)");
        assert_eq!(acts.len(), 1);
        assert_eq!(s.failures, 0);
        assert_eq!(s.phase, Phase::Savering); // still attempting
                                              // ...and the immediate retry picks the next free VT.
        f.vt2_busy = true;
        let vt = f.pick_free_vt().expect("vt3 is free");
        assert_eq!(vt, 3);
    }

    #[test]
    fn all_vts_busy_counts_globally_and_logs_off_once() {
        let mut s = SaverState::new(10, 2);
        assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
        // Attempt 1: only vt2 is available; it fails; no remaining VTs.
        let acts = s.on_start_failed(11, 2, &[], "EBUSY");
        assert_eq!(
            acts,
            vec![Action::StartFailed {
                vt: 2,
                reason: "EBUSY".into()
            }]
        );
        assert_eq!(s.failures, 1);
        assert_eq!(s.phase, Phase::Watching);
        // Backoff: retry at 21.
        assert_eq!(s.tick(21, INH_CLEAR), vec![Action::StartSaver]);
        // Attempt 2: vt2 fails again; still the only VT. Entering Off emits
        // the one-time stay-off notice with the failure.
        let acts = s.on_start_failed(22, 2, &[], "EBUSY");
        assert_eq!(
            acts,
            vec![
                Action::StartFailed {
                    vt: 2,
                    reason: "EBUSY".into()
                },
                Action::LogOff
            ]
        );
        assert_eq!(s.failures, 2);
        assert_eq!(s.phase, Phase::Off);
        // ...and it never fires again (tick stays silent while off).
        assert_eq!(s.tick(50, INH_CLEAR), Vec::<Action>::new());
    }

    #[test]
    fn recovery_after_cooldown_resets_failures() {
        let mut s = SaverState::new(10, 1);
        assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
        s.on_start_failed(11, 2, &[], "EPERM");
        assert_eq!(s.phase, Phase::Off);
        assert_eq!(s.failures, 1);
        // Off re-arms automatically after the base back-off (10 min):
        // silent until 11 + 600 = 611, then a fresh idle period's wait is
        // already served, so the very next tick re-arms.
        assert_eq!(s.tick(610, INH_CLEAR), Vec::<Action>::new());
        assert_eq!(s.tick(611, INH_CLEAR), vec![Action::StartSaver]);
        assert_eq!(s.failures, 0);
        assert_eq!(s.phase, Phase::Savering);
    }

    #[test]
    fn local_failures_never_enter_off_even_repeatedly() {
        let mut s = SaverState::new(10, 3);
        assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
        for (t, vt) in [(11, 2), (12, 3), (13, 4)] {
            s.on_start_failed(t, vt, &[7], "EPERM"); // another VT is always free
        }
        assert_eq!(s.failures, 0, "local failures must not accumulate");
        assert_ne!(s.phase, Phase::Off);
    }

    #[test]
    fn global_failures_back_off_then_recover_after_cooldown() {
        let mut s = SaverState::new(10, 3);
        // Three global failures -> Off with the base re-arm back-off.
        assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
        s.on_start_failed(11, 2, &[], "EPERM");
        assert_eq!(s.tick(21, INH_CLEAR), vec![Action::StartSaver]); // 1x backoff
        s.on_start_failed(22, 2, &[], "EPERM");
        assert_eq!(s.tick(42, INH_CLEAR), vec![Action::StartSaver]); // 2x backoff
        let acts = s.on_start_failed(43, 2, &[], "EPERM");
        assert_eq!(
            acts,
            vec![
                Action::StartFailed {
                    vt: 2,
                    reason: "EPERM".into()
                },
                Action::LogOff
            ]
        );
        assert_eq!(s.phase, Phase::Off);
        assert_eq!(s.failures, 3);
        // Off round 0 re-arms after 10 min (43 + 600 = 643).
        assert_eq!(s.tick(642, INH_CLEAR), Vec::<Action>::new());
        assert_eq!(s.tick(643, INH_CLEAR), vec![Action::StartSaver]);
        assert_eq!(s.failures, 0);
    }

    #[test]
    fn rearm_delay_doubles_per_round_and_caps_at_one_hour() {
        assert_eq!(rearm_delay_secs(0), 600); // 10 min
        assert_eq!(rearm_delay_secs(1), 1200); // 20 min
        assert_eq!(rearm_delay_secs(2), 2400); // 40 min
        assert_eq!(rearm_delay_secs(3), 3600); // capped at 1 h
        assert_eq!(rearm_delay_secs(10), 3600);
        assert_eq!(rearm_delay_secs(u32::MAX), 3600);
    }

    #[test]
    fn consecutive_off_rounds_double_the_rearm_wait() {
        let mut s = SaverState::new(10, 1);
        // Round 0: Off at t=11 re-arms at 611.
        assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
        s.on_start_failed(11, 2, &[], "EPERM");
        assert_eq!(s.phase, Phase::Off);
        assert_eq!(s.off_rounds(), 1);
        // Re-armed at 611, fails globally again at once: round 1 waits
        // 20 min (611 + 1200 = 1811).
        assert_eq!(s.tick(611, INH_CLEAR), vec![Action::StartSaver]);
        s.on_start_failed(611, 2, &[], "EPERM");
        assert_eq!(s.phase, Phase::Off);
        assert_eq!(s.off_rounds(), 2);
        assert_eq!(s.tick(1810, INH_CLEAR), Vec::<Action>::new());
        assert_eq!(s.tick(1811, INH_CLEAR), vec![Action::StartSaver]);
    }

    #[test]
    fn clean_exit_clears_the_off_round_counter() {
        let mut s = SaverState::new(10, 1);
        assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
        s.on_start_failed(11, 2, &[], "EPERM");
        assert_eq!(s.off_rounds(), 1);
        assert_eq!(s.tick(611, INH_CLEAR), vec![Action::StartSaver]);
        assert_eq!(s.on_saver_exit(612, true), vec![Action::RestoreVt]);
        assert_eq!(s.off_rounds(), 0, "a clean run resets the back-off");
        // The next Off round starts again at the base 10-minute wait.
        assert_eq!(s.tick(622, INH_CLEAR), vec![Action::StartSaver]);
        s.on_start_failed(622, 2, &[], "EPERM");
        assert_eq!(s.off_rounds(), 1);
        assert_eq!(s.tick(1221, INH_CLEAR), Vec::<Action>::new());
        assert_eq!(s.tick(1222, INH_CLEAR), vec![Action::StartSaver]);
    }

    #[test]
    fn saver_exit_failure_counts_for_the_current_vt_only() {
        let mut s = SaverState::new(10, 3);
        assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
        assert_eq!(s.on_saver_exit(11, false), vec![Action::RestoreVt]);
        assert_eq!(s.failures, 1);
        assert_eq!(s.phase, Phase::Watching);
        // Clean exit still resets.
        assert_eq!(s.tick(21, INH_CLEAR), vec![Action::StartSaver]);
        assert_eq!(s.on_saver_exit(22, true), vec![Action::RestoreVt]);
        assert_eq!(s.failures, 0);
    }
}
