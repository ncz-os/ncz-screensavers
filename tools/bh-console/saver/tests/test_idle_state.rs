//! Unit tests for the console-saver idle state machine and configuration:
//! fake clock (`now` is a plain parameter) and fake input (`on_input`).

use ncz_console_saver::config::{Colour, Config, Grid};
use ncz_console_saver::state::{rearm_delay_secs, Action, Inhibitors, Phase, SaverState};
use ncz_console_saver::vt::{pick_free_vt, VtLayer};

const INH_CLEAR: Inhibitors = Inhibitors {
    lease: false,
    graphics: false,
    suspend: false,
};

#[test]
fn config_defaults_are_the_shipped_values() {
    let c = Config::parse("").unwrap();
    assert!(c.enabled);
    assert_eq!(c.idle_seconds, 180);
    assert_eq!(c.grid, Grid::Auto);
    assert_eq!(c.colour, Colour::Auto);
    assert_eq!(c.scene, "blackhole");
    assert_eq!(c.max_failures, 3);
}

#[test]
fn config_parses_every_key_and_ignores_comments_and_blank_lines() {
    let text = "\n# comment\nenabled = 0\nidle_seconds = 10\ngrid = 192x60\ncolour = 24\nscene = blackhole\nmax_failures = 2\n";
    let c = Config::parse(text).unwrap();
    assert!(!c.enabled);
    assert_eq!(c.idle_seconds, 10);
    assert_eq!(c.grid, Grid::Fixed(192, 60));
    assert_eq!(c.colour, Colour::C24);
    assert_eq!(c.scene, "blackhole");
    assert_eq!(c.max_failures, 2);
}

#[test]
fn config_rejects_typos_bad_values_and_out_of_range() {
    assert!(Config::parse("enabledd = 1\n").is_err()); // unknown key
    assert!(Config::parse("enabled = maybe\n").is_err()); // bad bool
    assert!(Config::parse("idle_seconds = 0\n").is_err()); // out of range
    assert!(Config::parse("idle_seconds = 999999\n").is_err()); // out of range
    assert!(Config::parse("grid = wide\n").is_err()); // bad grid
    assert!(Config::parse("grid = 0x25\n").is_err()); // zero cols
    assert!(Config::parse("colour = 8\n").is_err()); // bad depth
    assert!(Config::parse("max_failures = 0\n").is_err());
    assert!(Config::parse("no equals sign\n").is_err());
}

#[test]
fn arms_only_after_the_idle_period() {
    let mut s = SaverState::new(180, 3);
    assert_eq!(s.tick(179, INH_CLEAR), vec![]);
    assert_eq!(s.tick(180, INH_CLEAR), vec![Action::StartSaver]);
    assert_eq!(s.phase, Phase::Savering);
    // Ticking while savering must not re-arm.
    assert_eq!(s.tick(400, INH_CLEAR), vec![]);
}

#[test]
fn input_resets_the_idle_timer() {
    let mut s = SaverState::new(180, 3);
    assert_eq!(s.tick(170, INH_CLEAR), vec![]);
    assert_eq!(s.on_input(170), vec![]); // watching: no kill
    assert_eq!(s.tick(349, INH_CLEAR), vec![]); // 179s since input
    assert_eq!(s.tick(350, INH_CLEAR), vec![Action::StartSaver]); // 180s
}

#[test]
fn input_while_savering_kills_and_restores() {
    let mut s = SaverState::new(10, 3);
    assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
    assert_eq!(s.on_input(11), vec![Action::KillSaver]);
    assert_eq!(s.phase, Phase::Watching);
}

#[test]
fn inhibitors_block_arming_and_hold_the_idle_timer_at_zero() {
    let mut s = SaverState::new(10, 3);
    let lease = Inhibitors {
        lease: true,
        ..INH_CLEAR
    };
    assert_eq!(s.tick(10, lease), vec![]);
    assert_eq!(s.tick(500, lease), vec![]);
    // Releasing the lease requires a FRESH idle period, not 500s of credit.
    assert_eq!(s.tick(505, INH_CLEAR), vec![]);
    assert_eq!(s.tick(510, INH_CLEAR), vec![Action::StartSaver]);

    for inh in [
        Inhibitors {
            graphics: true,
            ..INH_CLEAR
        },
        Inhibitors {
            suspend: true,
            ..INH_CLEAR
        },
    ] {
        let mut s = SaverState::new(10, 3);
        assert_eq!(s.tick(10, inh), vec![]);
        assert_eq!(s.tick(100, inh), vec![]);
    }
}

#[test]
fn crash_restores_retries_after_the_next_idle_period() {
    let mut s = SaverState::new(10, 3);
    assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
    // Crash at t=11: restore, retry gated on the fresh idle period (t>=21).
    assert_eq!(s.on_saver_exit(11, false), vec![Action::RestoreVt]);
    assert_eq!(s.tick(20, INH_CLEAR), vec![]);
    assert_eq!(s.tick(21, INH_CLEAR), vec![Action::StartSaver]);
}

#[test]
fn repeated_crashes_back_off_then_stay_off_and_log_once() {
    let mut s = SaverState::new(10, 3);
    assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
    assert_eq!(s.on_saver_exit(11, false), vec![Action::RestoreVt]); // failure 1
    assert_eq!(s.tick(21, INH_CLEAR), vec![Action::StartSaver]); // retry
                                                                 // Failure 2 backs off: next attempt no earlier than 2x idle after exit.
    assert_eq!(s.on_saver_exit(22, false), vec![Action::RestoreVt]);
    assert_eq!(s.tick(41, INH_CLEAR), vec![]); // 19s after exit < 20s backoff
    assert_eq!(s.tick(42, INH_CLEAR), vec![Action::StartSaver]); // 20s backoff elapsed
                                                                 // Failure 3 hits max_failures: restore, stay off, log exactly once.
    assert_eq!(
        s.on_saver_exit(43, false),
        vec![Action::RestoreVt, Action::LogOff]
    );
    assert_eq!(s.phase, Phase::Off);
    // Off is silent until the cool-down (30s) and a fresh idle period elapse
    // (retry at 43 + 30 + 10 = 83); recovery is covered by
    // global_failures_back_off_then_recover_after_cooldown.
    assert_eq!(s.tick(50, INH_CLEAR), vec![]);
    assert_eq!(s.on_input(60), vec![]); // input while off does not re-arm
    assert_eq!(s.tick(70, INH_CLEAR), vec![]);
    assert_eq!(s.phase, Phase::Off);
}

#[test]
fn clean_exit_resets_the_failure_count() {
    let mut s = SaverState::new(10, 3);
    assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
    assert_eq!(s.on_saver_exit(11, false), vec![Action::RestoreVt]); // failure 1
    assert_eq!(s.tick(21, INH_CLEAR), vec![Action::StartSaver]);
    // Clean exit (the saver ate the keypress itself): counter resets.
    assert_eq!(s.on_saver_exit(30, true), vec![Action::RestoreVt]);
    assert_eq!(s.tick(40, INH_CLEAR), vec![Action::StartSaver]);
    assert_eq!(s.on_saver_exit(41, false), vec![Action::RestoreVt]); // failure 1 again
    assert_eq!(s.tick(51, INH_CLEAR), vec![Action::StartSaver]); // not backed off
}

/// Scripted VT layer for the failover tests: `openqry` is the kernel answer,
/// `busy` VTs fail verification exactly like getty-owned consoles.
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

#[test]
fn start_failure_fails_over_to_next_verified_vt_immediately() {
    // Stock install: VT_OPENQRY says vt2, agetty owns tty2.
    let mut layer = ScriptedVts {
        openqry: Some(2),
        busy: vec![2],
        current: None,
    };
    let pick = pick_free_vt(&mut layer).expect("vt3 is verified-free");
    assert_eq!(pick.vt, 3);
    // The spawn on the chosen VT fails with EPERM; another candidate
    // remains, so the state machine reports a LOCAL failure that counts
    // nothing toward max_failures and the executor retries vt3 at once.
    let mut s = SaverState::new(10, 1);
    assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
    let acts = s.on_start_failed(
        11,
        pick.vt,
        &pick.remaining,
        "Operation not permitted (os error 1)",
    );
    assert_eq!(acts.len(), 1, "local failover: no LogOff, no global count");
    assert!(matches!(acts[0], Action::StartFailed { .. }));
    assert_eq!(s.failures_for_test(), 0);
    assert_ne!(s.phase, Phase::Off);
}

#[test]
fn last_candidate_failure_counts_globally_then_rearms() {
    // Only vt2 is free and its spawn fails: no remainder, so the failure
    // counts globally toward max_failures (=1): straight to Off with LogOff.
    let mut s = SaverState::new(10, 1);
    assert_eq!(s.tick(10, INH_CLEAR), vec![Action::StartSaver]);
    let acts = s.on_start_failed(11, 2, &[], "Operation not permitted (os error 1)");
    assert_eq!(acts.len(), 2);
    assert!(matches!(acts[0], Action::StartFailed { vt: 2, .. }));
    assert_eq!(acts[1], Action::LogOff);
    assert_eq!(s.phase, Phase::Off);
    // Automatic re-arm after the base 10-minute back-off, no restart needed.
    assert_eq!(s.tick(610, INH_CLEAR), Vec::<Action>::new());
    assert_eq!(s.tick(611, INH_CLEAR), vec![Action::StartSaver]);
}

#[test]
fn rearm_schedule_doubles_to_one_hour() {
    assert_eq!(rearm_delay_secs(0), 600);
    assert_eq!(rearm_delay_secs(1), 1200);
    assert_eq!(rearm_delay_secs(2), 2400);
    assert_eq!(rearm_delay_secs(3), 3600);
    assert_eq!(rearm_delay_secs(99), 3600);
}
