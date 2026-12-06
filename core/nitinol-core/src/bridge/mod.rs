//! The `cxx` bridge: the only Rust functions C++ can call.
//!
//! `cxxbridge` reads this file to generate the C++ header and source
//! (core/meson.build), so the `#[cxx::bridge]` module must stay here.
//!
//! Panic policy: every entry point runs inside `guard::guard`, which catches
//! any panic, logs it to stderr (`nitinol-core: panic in <entry>: <message>`)
//! and returns the entry point's documented error value. A panic never unwinds
//! into C++ (cxx would abort the process if it did).

mod guard;
#[cfg(test)]
mod tests;

use std::os::fd::IntoRawFd;

use crate::runtime;
use guard::guard;

#[cxx::bridge(namespace = "noctalia::core_bridge")]
mod ffi {
    extern "Rust" {
        /// Starts the Rust core: one tokio runtime on a dedicated thread with
        /// all signals blocked. Returns a readable fd (an eventfd duplicate,
        /// close-on-exec, non-blocking) that C++ owns, polls for POLLIN and
        /// drains by reading 8 bytes. Returns a negative errno on failure:
        /// -EALREADY if already started, -ENOTRECOVERABLE if Rust panicked.
        fn core_start() -> i32;

        /// Stops the runtime and joins every Rust thread before returning.
        /// Safe to call when not started, and more than once.
        fn core_stop();

        /// Version of the Rust core (crate version). Empty string on panic.
        fn core_version() -> String;

        /// Heartbeats counted since the previous call (demo snapshot; the
        /// counter is reset by each call). 0 on panic.
        fn core_take_heartbeats() -> u64;
    }
}

/// `core_start` result when Rust panicked.
pub(crate) const START_PANICKED: i32 = -libc::ENOTRECOVERABLE;

fn core_start() -> i32 {
    guard(
        "core_start",
        || START_PANICKED,
        || {
            fault_point("core_start");
            match runtime::start() {
                Ok(fd) => fd.into_raw_fd(),
                Err(err) => {
                    crate::report(format_args!("core_start failed: {err}"));
                    -err.errno()
                }
            }
        },
    )
}

fn core_stop() {
    guard(
        "core_stop",
        || (),
        || {
            fault_point("core_stop");
            runtime::stop();
        },
    );
}

fn core_version() -> String {
    guard("core_version", String::new, || {
        fault_point("core_version");
        env!("CARGO_PKG_VERSION").to_owned()
    })
}

fn core_take_heartbeats() -> u64 {
    guard(
        "core_take_heartbeats",
        || 0,
        || {
            fault_point("core_take_heartbeats");
            runtime::take_heartbeats()
        },
    )
}

#[cfg(not(test))]
#[inline(always)]
fn fault_point(_entry: &str) {}

#[cfg(test)]
use tests::fault_point;
