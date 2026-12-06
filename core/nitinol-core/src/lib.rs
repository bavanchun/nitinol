//! Rust core of the nitinol shell.
//!
//! This crate is the only `staticlib` the C++ executable links. It owns:
//!
//! - the `cxx` bridge (`bridge`), the only code C++ calls into;
//! - the runtime lifecycle (`runtime`): one tokio runtime on one dedicated
//!   thread, created by `core_start()` and joined by `core_stop()`;
//! - the eventfd used to wake the C++ main loop.
//!
//! Lifecycle contract (see `bridge` for the exact signatures):
//!
//! 1. `core_start()` creates the eventfd and the runtime thread, and returns a
//!    `dup` of the eventfd. The C++ side owns that duplicate and must close it.
//! 2. C++ polls the duplicate (level-triggered) and drains it on `POLLIN`, then
//!    pulls snapshots (`core_take_heartbeats()`, later the service stores).
//! 3. `core_stop()` stops the runtime and joins every Rust thread before it
//!    returns; only then does Rust close its own eventfd. After it returns no
//!    Rust code runs and nothing writes to any fd.

mod bridge;
mod runtime;

pub use nitinol_services as services;

/// Writes one diagnostic line to stderr.
///
/// Never panics (unlike `eprintln!`), so it is safe on the panic path of the
/// bridge guard, which must not unwind.
pub(crate) fn report(message: std::fmt::Arguments<'_>) {
    use std::io::Write as _;
    let _ = writeln!(std::io::stderr().lock(), "nitinol-core: {message}");
}
