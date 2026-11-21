//! `/etc/ncz/console-saver.conf` — `key = value` lines, `#` comments.
//!
//! Keys (everything else is a hard error, so a typo cannot silently disable
//! the saver):
//!
//! ```text
//! enabled      = 1 | 0                (default 1)
//! idle_seconds = <seconds>            (default 180)
//! grid         = auto | COLSxROWS     (default auto; stty size at start)
//! colour       = auto | 16 | 256 | 24 (default auto; from $TERM)
//! scene        = <name>               (default blackhole)
//! max_failures = <n>                  (default 3; then stay off and log once)
//! ```

use std::fmt;
use std::path::Path;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Grid {
    Auto,
    Fixed(usize, usize),
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Colour {
    Auto,
    C16,
    C256,
    C24,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Config {
    pub enabled: bool,
    pub idle_seconds: u64,
    pub grid: Grid,
    pub colour: Colour,
    pub scene: String,
    pub max_failures: u32,
}

impl Default for Config {
    fn default() -> Self {
        Config {
            enabled: true,
            idle_seconds: 180,
            grid: Grid::Auto,
            colour: Colour::Auto,
            scene: "blackhole".to_string(),
            max_failures: 3,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ConfigError(pub String);

impl fmt::Display for ConfigError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "console-saver.conf: {}", self.0)
    }
}

impl std::error::Error for ConfigError {}

fn parse_bool(v: &str) -> Option<bool> {
    match v {
        "1" | "true" | "yes" | "on" => Some(true),
        "0" | "false" | "no" | "off" => Some(false),
        _ => None,
    }
}

impl Config {
    /// Parse the configuration text. Unknown keys and unparsable values are
    /// errors: a typo must never silently fall back to defaults.
    pub fn parse(text: &str) -> Result<Config, ConfigError> {
        let mut c = Config::default();
        for (lineno, raw) in text.lines().enumerate() {
            let line = raw.trim();
            if line.is_empty() || line.starts_with('#') {
                continue;
            }
            let Some((k, v)) = line.split_once('=') else {
                return Err(ConfigError(format!(
                    "line {}: not `key = value`",
                    lineno + 1
                )));
            };
            let (k, v) = (k.trim(), v.trim());
            match k {
                "enabled" => {
                    c.enabled = parse_bool(v).ok_or_else(|| {
                        ConfigError(format!("line {}: bad bool {v:?}", lineno + 1))
                    })?
                }
                "idle_seconds" => {
                    let n: u64 = v.parse().map_err(|_| {
                        ConfigError(format!("line {}: bad seconds {v:?}", lineno + 1))
                    })?;
                    if !(1..=86_400).contains(&n) {
                        return Err(ConfigError(format!(
                            "line {}: idle_seconds {n} out of range 1..86400",
                            lineno + 1
                        )));
                    }
                    c.idle_seconds = n;
                }
                "grid" => {
                    c.grid = if v == "auto" {
                        Grid::Auto
                    } else {
                        let (cols, rows) = v.split_once('x').ok_or_else(|| {
                            ConfigError(format!(
                                "line {}: grid must be auto or COLSxROWS",
                                lineno + 1
                            ))
                        })?;
                        let (cols, rows): (usize, usize) = (
                            cols.parse().map_err(|_| {
                                ConfigError(format!("line {}: bad grid {v:?}", lineno + 1))
                            })?,
                            rows.parse().map_err(|_| {
                                ConfigError(format!("line {}: bad grid {v:?}", lineno + 1))
                            })?,
                        );
                        if cols == 0 || rows == 0 || cols > 1000 || rows > 1000 {
                            return Err(ConfigError(format!(
                                "line {}: grid {v:?} out of range",
                                lineno + 1
                            )));
                        }
                        Grid::Fixed(cols, rows)
                    }
                }
                "colour" => {
                    c.colour = match v {
                        "auto" => Colour::Auto,
                        "16" => Colour::C16,
                        "256" => Colour::C256,
                        "24" => Colour::C24,
                        _ => {
                            return Err(ConfigError(format!(
                                "line {}: colour must be auto|16|256|24",
                                lineno + 1
                            )))
                        }
                    }
                }
                "scene" => {
                    if v.is_empty() || v.len() > 64 {
                        return Err(ConfigError(format!("line {}: bad scene {v:?}", lineno + 1)));
                    }
                    c.scene = v.to_string();
                }
                "max_failures" => {
                    let n: u32 = v.parse().map_err(|_| {
                        ConfigError(format!("line {}: bad max_failures {v:?}", lineno + 1))
                    })?;
                    if n == 0 {
                        return Err(ConfigError(format!(
                            "line {}: max_failures must be >= 1",
                            lineno + 1
                        )));
                    }
                    c.max_failures = n;
                }
                other => {
                    return Err(ConfigError(format!(
                        "line {}: unknown key {other:?}",
                        lineno + 1
                    )))
                }
            }
        }
        Ok(c)
    }

    /// Load and parse a configuration file. A missing file is not an error:
    /// the defaults are the documented shipped configuration.
    pub fn load(path: &Path) -> Result<Config, ConfigError> {
        match std::fs::read_to_string(path) {
            Ok(text) => Config::parse(&text),
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => Ok(Config::default()),
            Err(e) => Err(ConfigError(format!("{}: {e}", path.display()))),
        }
    }
}
