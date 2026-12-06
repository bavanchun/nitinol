//! Lifecycle tests of the bridge entry points (the same functions C++ calls,
//! minus the generated `cxx` shim).

use std::sync::{Mutex, MutexGuard, PoisonError};
use std::thread;
use std::time::Duration;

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
    assert!(after >= before + 2, "runtime and blocking threads must both record their mask");
    assert!(!unblocked_seen, "a Rust thread ran with a signal unblocked");
}

#[test]
fn caller_signal_mask_is_restored() {
    let _serial = serial();
    let query = || {
        let mut set = std::mem::MaybeUninit::<libc::sigset_t>::uninit();
        // SAFETY: query only; initialised on success.
        unsafe {
            assert_eq!(libc::pthread_sigmask(libc::SIG_BLOCK, std::ptr::null(), set.as_mut_ptr()), 0);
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
    assert!(test_hooks::rust_wake_fd().is_none(), "a panicked start must not leave a runtime");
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
