//! Service modules of the nitinol Rust core.
//!
//! Each service (D-Bus clients, system state readers, ...) lives in its own
//! module here and runs on the tokio runtime owned by `nitinol-core`. Services
//! never talk to C++ directly: they publish snapshots that `nitinol-core`
//! exposes through the `cxx` bridge, and wake the C++ main loop through the
//! core's eventfd.
//!
//! A service only moves into a crate of its own when it pulls in a heavy
//! dependency (zbus, bluer, pipewire); everything else stays in this crate.
//!
//! Services: `config` (end-4 `config.json`), `theme` (matugen colors) and
//! `weather` (wttr.in). Thread helpers live in `thread`.

pub mod config;
mod fsutil;
pub mod theme;
pub mod thread;
mod watch;
pub mod weather;

/// Writes one diagnostic line to stderr. Never panics (unlike `eprintln!`).
pub(crate) fn report(message: std::fmt::Arguments<'_>) {
    use std::io::Write as _;
    let _ = writeln!(std::io::stderr().lock(), "nitinol-services: {message}");
}
