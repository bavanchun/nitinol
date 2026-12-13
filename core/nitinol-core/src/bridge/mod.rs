//! The `cxx` bridge: the only Rust functions C++ can call.
//!
//! `cxxbridge` reads this file to generate the C++ header and source
//! (core/meson.build), so the `#[cxx::bridge]` module must stay here.
//!
//! Panic policy: every entry point runs inside `guard::guard`, which catches
//! any panic, logs it to stderr (`nitinol-core: panic in <entry>: <message>`)
//! and returns the entry point's documented error value. A panic never unwinds
//! into C++ (cxx would abort the process if it did).

mod config;
mod guard;
#[cfg(test)]
mod tests;
mod theme;
mod weather;

use std::os::fd::IntoRawFd;

use crate::runtime;
use config::{config_close, config_default_path, config_is_open, config_open, config_set, config_snapshot, config_take_events};
use guard::guard;
use theme::{theme_close, theme_default_path, theme_open, theme_snapshot, theme_take_events};
use weather::{
    weather_close, weather_open, weather_request_refresh, weather_set_policy, weather_snapshot,
    weather_take_events,
};

#[cxx::bridge(namespace = "noctalia::core_bridge")]
mod ffi {
    /// Where the config stands (see `nitinol_services::config::Status`).
    #[derive(Debug)]
    #[repr(u8)]
    enum ConfigStatus {
        /// No config file: the end-4 defaults are in effect.
        Defaults = 0,
        /// The file was read and merged over the defaults.
        Loaded = 1,
        /// The file is unusable; the last good configuration is in effect.
        Malformed = 2,
        /// `config_open` was not called, or failed.
        Closed = 3,
    }

    /// The effective configuration (end-4 defaults with the file merged on
    /// top) as one JSON object, which C++ parses with nlohmann.
    struct ConfigSnapshot {
        /// Bumped on every change; 0 while `status` is `Closed`.
        generation: u64,
        status: ConfigStatus,
        json: String,
    }

    /// Where the matugen palette stands (see `nitinol_services::theme::Status`).
    #[derive(Debug)]
    #[repr(u8)]
    enum ThemeStatus {
        /// No colors file: end-4's built-in dark palette is in effect.
        Defaults = 0,
        /// The file was read and laid over the built-in palette.
        Loaded = 1,
        /// The file is unusable; the last good palette is in effect.
        Malformed = 2,
        /// `theme_open` was not called, or failed.
        Closed = 3,
    }

    /// One palette role.
    struct ThemeRole {
        /// snake_case name as matugen writes it, without end-4's `m3` prefix
        /// (`surface_container_low`, `on_primary`, ...).
        name: String,
        /// `0xAARRGGBB`.
        argb: u32,
    }

    /// The effective palette: end-4's built-in colors with the file laid over them.
    struct ThemeSnapshot {
        /// Bumped on every change; 0 while `status` is `Closed`.
        generation: u64,
        status: ThemeStatus,
        /// end-4's `m3colors.darkmode`: HSL lightness of `background` < 0.5.
        dark_mode: bool,
        roles: Vec<ThemeRole>,
    }

    /// Where the weather stands (see `nitinol_services::weather::Status`).
    #[derive(Debug)]
    #[repr(u8)]
    enum WeatherStatus {
        /// `bar.weather.enable` is false (end-4's default).
        Off = 0,
        /// Enabled, but the network policy does not allow wttr.in.
        Blocked = 1,
        /// Enabled and allowed; no data yet.
        Waiting = 2,
        /// The last request succeeded.
        Ready = 3,
        /// The last request failed; the previous data is still there.
        Stale = 4,
        /// `weather_open` was not called, or failed.
        Closed = 5,
    }

    /// The fields of end-4's `Weather.data`, as text, units applied.
    #[derive(Default)]
    struct WeatherData {
        uv: String,
        humidity: String,
        sunrise: String,
        sunset: String,
        wind_dir: String,
        w_code: String,
        city: String,
        wind: String,
        precip: String,
        visib: String,
        press: String,
        temp: String,
        temp_feels_like: String,
    }

    struct WeatherSnapshot {
        /// Bumped on every change; 0 while `status` is `Closed`.
        generation: u64,
        status: WeatherStatus,
        /// Unix time of the last successful request; 0 when there is none.
        fetched_unix: u64,
        data: WeatherData,
    }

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

        /// `$XDG_CONFIG_HOME/illogical-impulse/config.json` (else under
        /// `$HOME/.config`); empty when neither names an absolute directory.
        fn config_default_path() -> String;

        /// Loads `path` (end-4's `config.json`), watches it and wakes the main
        /// loop (the `core_start` eventfd) on changes. Returns 0, or a
        /// negative errno: -EALREADY if open, -EINVAL for an empty path,
        /// -ENOTRECOVERABLE if Rust panicked. The file need not exist yet.
        fn config_open(path: &str) -> i32;

        /// Stops watching and joins the watcher thread. Idempotent.
        fn config_close();

        fn config_is_open() -> bool;

        /// Current effective configuration; status `Closed` and an empty
        /// `json` when not open.
        fn config_snapshot() -> ConfigSnapshot;

        /// Bit set of changes since the previous call, which resets it:
        /// 1 = the effective config changed, 2 = the file was unusable and the
        /// last good config stays. 0 when none or not open.
        fn config_take_events() -> u32;

        /// Sets one key nitinol owns (`tray.pinnedItems`, `osk.layout`) to the
        /// JSON text `value_json`, rewriting the file atomically and keeping
        /// every other key. Returns 0, or a negative errno: -ENODEV not open,
        /// -EPERM key not owned, -EINVAL value is not JSON, -EBADMSG the file
        /// is malformed (left untouched), -EAGAIN the file kept changing,
        /// other -errno on I/O failure, -ENOTRECOVERABLE if Rust panicked.
        fn config_set(key: &str, value_json: &str) -> i32;

        /// `$XDG_STATE_HOME/quickshell/user/generated/colors.json` (else under
        /// `$HOME/.local/state`), the file end-4 reads its colors from; empty
        /// when neither names an absolute directory.
        fn theme_default_path() -> String;

        /// Loads `path` (matugen's colors file), watches it and wakes the main
        /// loop (the `core_start` eventfd) on changes. Returns 0, or a
        /// negative errno: -EALREADY if open, -EINVAL for an empty path,
        /// -ENOTRECOVERABLE if Rust panicked. The file (or its directory)
        /// need not exist yet.
        fn theme_open(path: &str) -> i32;

        /// Stops watching and joins the watcher thread. Idempotent.
        fn theme_close();

        /// Current palette; status `Closed` and no roles when not open.
        fn theme_snapshot() -> ThemeSnapshot;

        /// Bit set of changes since the previous call, which resets it:
        /// 1 = the palette changed, 2 = the file was unusable and the last
        /// good palette stays. 0 when none or not open.
        fn theme_take_events() -> u32;

        /// Starts the weather service, which follows the config service's
        /// `bar.weather.*` keys (so `config_open` must come first) and wakes
        /// the main loop on changes. Weather uses the fixed wttr.in endpoint
        /// when `bar.weather.enable` is true and `offline` (shell.offline_mode)
        /// is false. The global allowlist does not apply to weather.
        /// `allowed_hosts` is retained for compatibility. Returns 0, or a
        /// negative errno: -ENODEV the config service is not open, -EALREADY
        /// if open, -ENOTRECOVERABLE if Rust panicked.
        #[allow(clippy::ptr_arg, reason = "cxx passes rust::Vec by reference")]
        fn weather_open(allowed_hosts: &Vec<String>, offline: bool) -> i32;

        /// Replaces the network policy of an open weather service. Returns 0,
        /// or -ENODEV when not open.
        #[allow(clippy::ptr_arg, reason = "cxx passes rust::Vec by reference")]
        fn weather_set_policy(allowed_hosts: &Vec<String>, offline: bool) -> i32;

        /// Asks an open weather service for a request now, out of schedule
        /// (end-4's `Weather.getData()`); ignored while the weather is off or
        /// offline. Returns 0, or -ENODEV when not open, -ENOTRECOVERABLE if
        /// Rust panicked.
        fn weather_request_refresh() -> i32;

        /// Stops the service and joins its thread. Idempotent. Closing the
        /// config service closes this one too.
        fn weather_close();

        /// Current weather; status `Closed` and empty data when not open.
        fn weather_snapshot() -> WeatherSnapshot;

        /// Bit set of changes since the previous call, which resets it:
        /// 1 = the data or the status changed. 0 when none or not open.
        fn weather_take_events() -> u32;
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
                Ok(fd) => {
                    // Events may have accumulated while the runtime was stopped.
                    if config::has_events() || theme::has_events() || weather::has_events() {
                        runtime::wake_main_loop();
                    }
                    fd.into_raw_fd()
                }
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
            // The watchers and the weather thread wake the runtime's eventfd, so
            // they go first; weather follows the config service, so it goes before it.
            weather::close();
            theme::close();
            config::close();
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
