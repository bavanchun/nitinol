//! Lifecycle tests of the bridge entry points (the same functions C++ calls,
//! minus the generated `cxx` shim).

use std::sync::Arc;
use std::sync::{Mutex, MutexGuard, PoisonError};
use std::thread;
use std::time::{Duration, Instant};

use nitinol_services::weather::{Fetch, Timing};

use super::config::{config_close, config_default_path, config_open, config_set, config_snapshot, config_take_events};
use super::ffi::{ConfigStatus, ThemeStatus, WeatherStatus};
use super::theme::{theme_close, theme_default_path, theme_open, theme_snapshot, theme_take_events};
use super::weather::{
    TEST_TRANSPORT, weather_close, weather_open, weather_request_refresh, weather_set_policy, weather_snapshot,
    weather_take_events,
};
use super::{START_PANICKED, core_start, core_stop, core_take_heartbeats, core_version};
use crate::runtime::{HEARTBEAT_PERIOD, test_hooks};

/// The core is process-global; tests touching it run one at a time.
static SERIAL: Mutex<()> = Mutex::new(());
static ARMED_FAULT: Mutex<Option<&'static str>> = Mutex::new(None);

fn serial() -> MutexGuard<'static, ()> {
    SERIAL.lock().unwrap_or_else(PoisonError::into_inner)
}

/// Makes the next call of `entry` panic inside its guard.
fn arm_fault(entry: &'static str) {
    *ARMED_FAULT.lock().unwrap_or_else(PoisonError::into_inner) = Some(entry);
}

pub(super) fn fault_point(entry: &str) {
    let mut armed = ARMED_FAULT.lock().unwrap_or_else(PoisonError::into_inner);
    if *armed == Some(entry) {
        *armed = None;
        drop(armed);
        panic!("injected test panic in {entry}");
    }
}

fn poll_readable(fd: i32, timeout: Duration) -> bool {
    let mut pfd = libc::pollfd {
        fd,
        events: libc::POLLIN,
        revents: 0,
    };
    let timeout_ms = i32::try_from(timeout.as_millis()).unwrap_or(i32::MAX);
    // SAFETY: one valid pollfd.
    let rc = unsafe { libc::poll(&raw mut pfd, 1, timeout_ms) };
    rc == 1 && (pfd.revents & libc::POLLIN) != 0
}

/// Reads (and so resets) the eventfd counter; None when nothing is pending.
fn drain(fd: i32) -> Option<u64> {
    let mut value: u64 = 0;
    // SAFETY: 8 writable bytes.
    let n = unsafe { libc::read(fd, (&raw mut value).cast(), size_of::<u64>()) };
    (n == 8).then_some(value)
}

fn fd_is_open(fd: i32) -> bool {
    // SAFETY: F_GETFD only queries.
    unsafe { libc::fcntl(fd, libc::F_GETFD) != -1 }
}

fn close(fd: i32) {
    // SAFETY: the test owns `fd`.
    unsafe {
        libc::close(fd);
    }
}

#[test]
fn version_is_crate_version() {
    let _serial = serial();
    assert_eq!(core_version(), env!("CARGO_PKG_VERSION"));
}

#[test]
fn start_wake_stop_in_order() {
    let _serial = serial();
    assert_eq!(test_hooks::live_threads(), 0);

    let fd = core_start();
    assert!(fd >= 0, "core_start failed: {fd}");
    let rust_fd = test_hooks::rust_wake_fd().expect("core running");
    assert_ne!(fd, rust_fd, "C++ must get a duplicate, not Rust's fd");
    // SAFETY: F_GETFD only queries.
    let flags = unsafe { libc::fcntl(fd, libc::F_GETFD) };
    assert!(flags & libc::FD_CLOEXEC != 0, "duplicate must be close-on-exec");
    assert!(test_hooks::live_threads() >= 1);

    // Wake: the heartbeat arrives on the duplicate.
    assert!(poll_readable(fd, Duration::from_secs(2)), "no heartbeat wake");
    assert!(drain(fd).unwrap_or(0) >= 1);
    assert!(core_take_heartbeats() >= 1);

    // Stop: returns only once every Rust thread is gone, then Rust's fd is closed.
    core_stop();
    assert_eq!(test_hooks::live_threads(), 0, "core_stop returned before joining");
    assert!(test_hooks::rust_wake_fd().is_none());
    assert!(!fd_is_open(rust_fd), "Rust's eventfd must be closed after stop");

    // The C++ duplicate stays valid and quiet: nothing writes after stop.
    assert!(fd_is_open(fd));
    let _ = drain(fd);
    let _ = core_take_heartbeats();
    thread::sleep(HEARTBEAT_PERIOD * 5);
    assert!(!poll_readable(fd, Duration::ZERO), "wake after core_stop");
    assert_eq!(core_take_heartbeats(), 0, "heartbeat after core_stop");
    close(fd);
}

#[test]
fn stop_joins_blocking_pool_threads() {
    let _serial = serial();
    test_hooks::arm_blocking_probe();
    let fd = core_start();
    assert!(fd >= 0);
    // Let the probe's blocking thread start.
    thread::sleep(Duration::from_millis(10));
    core_stop();
    assert_eq!(test_hooks::live_threads(), 0, "blocking pool thread outlived core_stop");
    close(fd);
}

#[test]
fn rust_threads_block_all_signals() {
    let _serial = serial();
    test_hooks::arm_blocking_probe();
    let (before, _) = test_hooks::signal_masks();
    let fd = core_start();
    assert!(fd >= 0);
    thread::sleep(Duration::from_millis(10));
    core_stop();
    close(fd);
    let (after, unblocked_seen) = test_hooks::signal_masks();
    assert!(
        after >= before + 2,
        "runtime and blocking threads must both record their mask"
    );
    assert!(!unblocked_seen, "a Rust thread ran with a signal unblocked");
}

#[test]
fn caller_signal_mask_is_restored() {
    let _serial = serial();
    let query = || {
        let mut set = std::mem::MaybeUninit::<libc::sigset_t>::uninit();
        // SAFETY: query only; initialised on success.
        unsafe {
            assert_eq!(
                libc::pthread_sigmask(libc::SIG_BLOCK, std::ptr::null(), set.as_mut_ptr()),
                0
            );
            (1..libc::SIGRTMIN())
                .map(|sig| libc::sigismember(set.as_ptr(), sig))
                .collect::<Vec<_>>()
        }
    };
    let before = query();
    let fd = core_start();
    assert!(fd >= 0);
    assert_eq!(query(), before, "core_start changed the caller's signal mask");
    core_stop();
    close(fd);
}

#[test]
fn double_start_and_stop_are_safe() {
    let _serial = serial();
    // Stop without start: no-op.
    core_stop();
    core_stop();

    let fd = core_start();
    assert!(fd >= 0);
    assert_eq!(core_start(), -libc::EALREADY, "second start must be rejected");
    assert!(fd_is_open(fd), "a rejected start must not disturb the running core");

    core_stop();
    core_stop();
    assert_eq!(test_hooks::live_threads(), 0);
    close(fd);

    // Restart after stop works and wakes again.
    let fd = core_start();
    assert!(fd >= 0);
    assert!(poll_readable(fd, Duration::from_secs(2)));
    core_stop();
    close(fd);
}

#[test]
fn panics_never_escape_entry_points() {
    let _serial = serial();

    arm_fault("core_start");
    assert_eq!(core_start(), START_PANICKED);
    assert!(
        test_hooks::rust_wake_fd().is_none(),
        "a panicked start must not leave a runtime"
    );
    assert_eq!(test_hooks::live_threads(), 0);

    arm_fault("core_version");
    assert_eq!(core_version(), "");

    arm_fault("core_take_heartbeats");
    assert_eq!(core_take_heartbeats(), 0);

    arm_fault("core_stop");
    core_stop();

    // The core is still usable after every panic above.
    let fd = core_start();
    assert!(fd >= 0);
    arm_fault("core_stop");
    core_stop(); // panics before stopping: the core keeps running
    assert!(test_hooks::rust_wake_fd().is_some());
    core_stop(); // a later stop still works
    assert_eq!(test_hooks::live_threads(), 0);
    close(fd);
    assert_eq!(core_version(), env!("CARGO_PKG_VERSION"));
}

#[test]
fn config_entry_points_follow_the_documented_contract() {
    let _serial = serial();
    let dir = tempfile::tempdir().unwrap();
    let path = dir.path().join("config.json");
    let path_str = path.to_str().unwrap();

    // Closed: harmless defaults.
    assert_eq!(config_snapshot().status, ConfigStatus::Closed);
    assert_eq!(config_snapshot().generation, 0);
    assert_eq!(config_take_events(), 0);
    assert_eq!(config_set("tray.pinnedItems", "[]"), -libc::ENODEV);
    assert_eq!(config_open(""), -libc::EINVAL);
    config_close(); // not open: no-op

    let fd = core_start();
    assert!(fd >= 0);
    assert_eq!(config_open(path_str), 0);
    assert_eq!(config_open(path_str), -libc::EALREADY);
    let snap = config_snapshot();
    assert_eq!(snap.status, ConfigStatus::Defaults);
    assert!(snap.generation >= 1 && snap.json.starts_with('{'));

    assert_eq!(config_set("tray.pinnedItems", r#"["a"]"#), 0);
    assert_eq!(config_set("bar.bottom", "true"), -libc::EPERM);
    assert_eq!(config_set("tray.pinnedItems", "{oops"), -libc::EINVAL);
    assert!(
        poll_readable(fd, Duration::from_secs(2)),
        "a change wakes the main loop"
    );
    assert!(drain(fd).is_some());
    assert_eq!(config_take_events(), 1);
    assert_eq!(config_snapshot().status, ConfigStatus::Loaded);

    // A broken file keeps the last good snapshot and is refused for writes.
    let good = config_snapshot().json;
    std::fs::write(&path, "{ broken").unwrap();
    let deadline = std::time::Instant::now() + Duration::from_secs(5);
    while config_snapshot().status != ConfigStatus::Malformed {
        assert!(std::time::Instant::now() < deadline, "malformed file was not noticed");
        thread::sleep(Duration::from_millis(10));
    }
    assert_eq!(config_snapshot().json, good);
    assert_eq!(config_set("osk.layout", r#""us""#), -libc::EBADMSG);
    assert_eq!(std::fs::read(&path).unwrap(), b"{ broken");

    // Panics never escape.
    arm_fault("config_snapshot");
    assert_eq!(config_snapshot().status, ConfigStatus::Closed);
    arm_fault("config_set");
    assert_eq!(config_set("osk.layout", r#""us""#), -libc::ENOTRECOVERABLE);
    arm_fault("config_open");
    assert_eq!(config_open(path_str), -libc::ENOTRECOVERABLE);
    arm_fault("config_take_events");
    assert_eq!(config_take_events(), 0);
    arm_fault("config_default_path");
    assert_eq!(config_default_path(), "");

    // core_stop closes the config service too.
    core_stop();
    assert_eq!(config_snapshot().status, ConfigStatus::Closed);
    assert_eq!(test_hooks::live_threads(), 0);
    close(fd);
}

fn wait_for(what: &str, mut done: impl FnMut() -> bool) {
    let deadline = Instant::now() + Duration::from_secs(5);
    while !done() {
        assert!(Instant::now() < deadline, "timed out waiting for {what}");
        thread::sleep(Duration::from_millis(10));
    }
}

fn role(snapshot: &super::ffi::ThemeSnapshot, name: &str) -> Option<u32> {
    snapshot.roles.iter().find(|r| r.name == name).map(|r| r.argb)
}

#[test]
fn theme_entry_points_follow_the_documented_contract() {
    let _serial = serial();
    let dir = tempfile::tempdir().unwrap();
    // Neither the directory nor the file exists yet.
    let path = dir.path().join("generated").join("colors.json");
    let path_str = path.to_str().unwrap();

    assert_eq!(theme_snapshot().status, ThemeStatus::Closed);
    assert_eq!(theme_snapshot().generation, 0);
    assert!(theme_snapshot().roles.is_empty());
    assert_eq!(theme_take_events(), 0);
    assert_eq!(theme_open(""), -libc::EINVAL);
    theme_close(); // not open: no-op

    let fd = core_start();
    assert!(fd >= 0);
    assert_eq!(theme_open(path_str), 0);
    assert_eq!(theme_open(path_str), -libc::EALREADY);
    let snap = theme_snapshot();
    assert_eq!(snap.status, ThemeStatus::Defaults);
    assert!(snap.dark_mode);
    assert!(snap.roles.len() >= 60);
    assert_eq!(role(&snap, "background"), Some(0xff14_1313));
    let before = snap.generation;
    let _ = drain(fd);

    std::fs::create_dir_all(path.parent().unwrap()).unwrap();
    let temporary = path.with_extension("tmp");
    std::fs::write(&temporary, r##"{"background": "#fef7ff", "primary": "#6750a4"}"##).unwrap();
    std::fs::rename(&temporary, &path).unwrap();
    wait_for("the palette", || theme_snapshot().status == ThemeStatus::Loaded);
    assert!(
        poll_readable(fd, Duration::from_secs(2)),
        "a change wakes the main loop"
    );
    assert!(drain(fd).is_some());
    assert_eq!(theme_take_events(), 1);
    assert_eq!(theme_take_events(), 0);
    let snap = theme_snapshot();
    assert!(snap.generation > before);
    assert!(!snap.dark_mode);
    assert_eq!(role(&snap, "primary"), Some(0xff67_50a4));

    // A broken file keeps the last good palette.
    std::fs::write(&path, "{ broken").unwrap();
    wait_for("malformed file", || theme_snapshot().status == ThemeStatus::Malformed);
    assert_eq!(role(&theme_snapshot(), "primary"), Some(0xff67_50a4));
    assert_eq!(theme_take_events(), 2);

    arm_fault("theme_snapshot");
    assert_eq!(theme_snapshot().status, ThemeStatus::Closed);
    arm_fault("theme_open");
    assert_eq!(theme_open(path_str), -libc::ENOTRECOVERABLE);
    arm_fault("theme_take_events");
    assert_eq!(theme_take_events(), 0);
    arm_fault("theme_default_path");
    assert_eq!(theme_default_path(), "");

    core_stop();
    assert_eq!(theme_snapshot().status, ThemeStatus::Closed);
    close(fd);
}

const J1: &str = r#"{"current_condition": [{"temp_C": "24", "temp_F": "75", "humidity": "78"}],
  "nearest_area": [{"areaName": [{"value": "Testville"}]}]}"#;

fn canned_transport() -> (Fetch, Timing) {
    let fetch: Fetch = Arc::new(|_request| Box::pin(async { Ok(J1.as_bytes().to_vec()) }));
    (fetch, Timing::default())
}

#[test]
fn weather_entry_points_follow_the_documented_contract() {
    let _serial = serial();
    let dir = tempfile::tempdir().unwrap();
    let config_path = dir.path().join("config.json");
    let hosts = vec!["wttr.in".to_owned()];
    let none: Vec<String> = Vec::new();

    // Closed: harmless defaults.
    assert_eq!(weather_snapshot().status, WeatherStatus::Closed);
    assert_eq!(weather_snapshot().generation, 0);
    assert_eq!(weather_take_events(), 0);
    assert_eq!(weather_set_policy(&hosts, false), -libc::ENODEV);
    assert_eq!(weather_request_refresh(), -libc::ENODEV);
    assert_eq!(weather_open(&hosts, false), -libc::ENODEV, "needs the config service");
    weather_close(); // not open: no-op

    let fd = core_start();
    assert!(fd >= 0);
    // Weather is off unless end-4's config enables it.
    assert_eq!(config_open(config_path.to_str().unwrap()), 0);
    *TEST_TRANSPORT.lock().unwrap() = Some(canned_transport());
    assert_eq!(weather_open(&hosts, false), 0);
    assert_eq!(weather_open(&hosts, false), -libc::EALREADY);
    thread::sleep(Duration::from_millis(100));
    assert_eq!(weather_snapshot().status, WeatherStatus::Off);
    assert_eq!(weather_snapshot().data.temp, "");

    // Enabling in the config file is followed live.
    let _ = drain(fd);
    std::fs::write(
        &config_path,
        r#"{"bar": {"weather": {"enable": true, "city": "Rome"}}}"#,
    )
    .unwrap();
    wait_for("data", || weather_snapshot().status == WeatherStatus::Ready);
    let snap = weather_snapshot();
    assert_eq!(snap.data.temp, "24°C");
    assert_eq!(snap.data.city, "Testville");
    assert_eq!(snap.data.humidity, "78%");
    assert!(snap.fetched_unix > 1_700_000_000);
    assert!(
        poll_readable(fd, Duration::from_secs(2)),
        "a change wakes the main loop"
    );
    assert!(drain(fd).is_some());
    assert_eq!(weather_take_events(), 1);
    assert_eq!(weather_take_events(), 0);
    // A manual refresh is accepted while open; the canned answer leaves the data as it was.
    assert_eq!(weather_request_refresh(), 0);

    // An empty allowlist does not block weather; offline mode does.
    assert_eq!(weather_set_policy(&none, false), 0);
    assert_eq!(weather_snapshot().status, WeatherStatus::Ready);
    assert_eq!(weather_set_policy(&none, true), 0);
    wait_for("blocked", || weather_snapshot().status == WeatherStatus::Blocked);
    assert_eq!(weather_snapshot().data.temp, "");
    assert_eq!(weather_set_policy(&hosts, true), 0);
    thread::sleep(Duration::from_millis(50));
    assert_eq!(weather_snapshot().status, WeatherStatus::Blocked);
    assert_eq!(weather_set_policy(&hosts, false), 0);
    wait_for("data again", || weather_snapshot().status == WeatherStatus::Ready);

    // Panics never escape.
    arm_fault("weather_snapshot");
    assert_eq!(weather_snapshot().status, WeatherStatus::Closed);
    arm_fault("weather_set_policy");
    assert_eq!(weather_set_policy(&hosts, false), -libc::ENOTRECOVERABLE);
    arm_fault("weather_open");
    assert_eq!(weather_open(&hosts, false), -libc::ENOTRECOVERABLE);
    arm_fault("weather_request_refresh");
    assert_eq!(weather_request_refresh(), -libc::ENOTRECOVERABLE);
    arm_fault("weather_take_events");
    assert_eq!(weather_take_events(), 0);

    // Closing the config service closes weather, which follows it.
    config_close();
    assert_eq!(weather_snapshot().status, WeatherStatus::Closed);
    assert_eq!(weather_set_policy(&hosts, false), -libc::ENODEV);
    assert_eq!(weather_request_refresh(), -libc::ENODEV);

    // core_stop closes it as well.
    assert_eq!(config_open(config_path.to_str().unwrap()), 0);
    assert_eq!(weather_open(&hosts, false), 0);
    core_stop();
    assert_eq!(weather_snapshot().status, WeatherStatus::Closed);
    assert_eq!(config_snapshot().status, ConfigStatus::Closed);
    *TEST_TRANSPORT.lock().unwrap() = None;
    close(fd);
}

#[test]
fn weather_with_the_real_transport_stays_silent_when_blocked() {
    let _serial = serial();
    let dir = tempfile::tempdir().unwrap();
    let config_path = dir.path().join("config.json");
    std::fs::write(
        &config_path,
        r#"{"bar": {"weather": {"enable": true, "city": "Rome"}}}"#,
    )
    .unwrap();
    *TEST_TRANSPORT.lock().unwrap() = None;

    let fd = core_start();
    assert!(fd >= 0);
    assert_eq!(config_open(config_path.to_str().unwrap()), 0);
    // Offline mode prevents a request even though weather is enabled.
    assert_eq!(weather_open(&Vec::new(), true), 0);
    wait_for("blocked", || weather_snapshot().status == WeatherStatus::Blocked);
    thread::sleep(Duration::from_millis(100));
    assert_eq!(weather_snapshot().status, WeatherStatus::Blocked);
    core_stop();
    close(fd);
}
