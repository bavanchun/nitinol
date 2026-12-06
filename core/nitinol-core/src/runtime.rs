//! Runtime lifecycle: one tokio runtime on one dedicated thread.
//!
//! Ownership rules:
//!
//! - Rust creates the eventfd and keeps the original. C++ receives a `dup`
//!   (close-on-exec, sharing the same non-blocking file description) and owns
//!   it. The two lifetimes are independent, so neither side can close a
//!   descriptor the other one still uses.
//! - The original is held in an `Arc` by the tasks that write to it. It is
//!   closed only after the runtime thread has been joined, so a write can never
//!   land on a recycled fd number.
//! - Every Rust thread (the runtime thread and the blocking pool) runs with
//!   all signals blocked, so process signals keep going to the C++ main
//!   thread's handlers.

use std::io;
use std::mem::MaybeUninit;
use std::os::fd::{AsRawFd, FromRawFd, OwnedFd};
use std::sync::atomic::{AtomicU64, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, PoisonError, mpsc};
use std::thread::{self, JoinHandle};
use std::time::Duration;

use tokio::sync::oneshot;
use tokio::time::{Instant, MissedTickBehavior};

/// Period of the demo heartbeat task. Shorter under `cargo test` so the
/// lifecycle tests do not spend seconds waiting.
pub(crate) const HEARTBEAT_PERIOD: Duration = if cfg!(test) {
    Duration::from_millis(20)
} else {
    Duration::from_secs(1)
};

#[derive(Debug)]
pub(crate) enum StartError {
    AlreadyRunning,
    Io(io::Error),
}

impl StartError {
    /// Positive errno describing the failure.
    pub(crate) fn errno(&self) -> i32 {
        match self {
            StartError::AlreadyRunning => libc::EALREADY,
            StartError::Io(err) => err.raw_os_error().unwrap_or(libc::EIO),
        }
    }
}

impl std::fmt::Display for StartError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            StartError::AlreadyRunning => f.write_str("core is already running"),
            StartError::Io(err) => write!(f, "{err}"),
        }
    }
}

impl From<io::Error> for StartError {
    fn from(err: io::Error) -> Self {
        StartError::Io(err)
    }
}

static STATE: Mutex<Option<Running>> = Mutex::new(None);
static HEARTBEATS: AtomicU64 = AtomicU64::new(0);
static LIVE_THREADS: AtomicUsize = AtomicUsize::new(0);

fn state() -> MutexGuard<'static, Option<Running>> {
    // A panic while the lock was held must not wedge start/stop forever; the
    // state itself is always consistent (it is only ever replaced whole).
    STATE.lock().unwrap_or_else(PoisonError::into_inner)
}

/// A started core. Dropping it stops the runtime and joins its thread, so an
/// early return or a panic anywhere in `start` cannot leak a running thread.
struct Running {
    stop_tx: Option<oneshot::Sender<()>>,
    thread: Option<JoinHandle<()>>,
    /// Rust's own eventfd. Dropped after `Drop::drop` has joined the thread.
    #[allow(dead_code, reason = "held only so the fd is closed after the join")]
    wake: Arc<OwnedFd>,
}

impl Drop for Running {
    fn drop(&mut self) {
        if let Some(stop_tx) = self.stop_tx.take() {
            // Err only if the runtime already finished; joining is still right.
            let _ = stop_tx.send(());
        }
        if let Some(thread) = self.thread.take()
            && thread.join().is_err()
        {
            crate::report(format_args!("runtime thread panicked; it has exited"));
        }
        // `self.wake` is released after this body returns. The runtime (and
        // with it every task holding a clone) is gone, so this closes the fd.
    }
}

/// Starts the runtime and returns the C++ side's duplicate of the eventfd.
pub(crate) fn start() -> Result<OwnedFd, StartError> {
    let mut state = state();
    if state.is_some() {
        return Err(StartError::AlreadyRunning);
    }

    let wake = Arc::new(new_eventfd()?);
    // `try_clone` is `fcntl(F_DUPFD_CLOEXEC)`.
    let for_cpp = wake.try_clone()?;

    HEARTBEATS.store(0, Ordering::Relaxed);
    let (stop_tx, stop_rx) = oneshot::channel();
    let (ready_tx, ready_rx) = mpsc::sync_channel(1);
    let thread_wake = Arc::clone(&wake);
    let thread = spawn_signal_blocked("nitinol-core", move || run(thread_wake, stop_rx, ready_tx))?;
    let running = Running {
        stop_tx: Some(stop_tx),
        thread: Some(thread),
        wake,
    };

    // Wait until the runtime exists, so `core_start` reports a failure to
    // build it. Returning early drops `running`, which joins the thread.
    match ready_rx.recv() {
        Ok(Ok(())) => {}
        Ok(Err(err)) => return Err(StartError::Io(err)),
        Err(_) => return Err(StartError::Io(io::Error::other("runtime thread exited during startup"))),
    }

    *state = Some(running);
    Ok(for_cpp)
}

/// Stops the runtime and joins every Rust thread. Returns whether it was
/// running. The lock is held across the join so a concurrent `start` cannot
/// create a second runtime while the first is still shutting down.
pub(crate) fn stop() -> bool {
    let mut state = state();
    match state.take() {
        Some(running) => {
            drop(running);
            true
        }
        None => false,
    }
}

/// Heartbeats since the previous call (resets the counter).
pub(crate) fn take_heartbeats() -> u64 {
    HEARTBEATS.swap(0, Ordering::AcqRel)
}

fn run(wake: Arc<OwnedFd>, stop_rx: oneshot::Receiver<()>, ready_tx: mpsc::SyncSender<io::Result<()>>) {
    let _live = LiveThread::enter();
    // Already inherited from `spawn_signal_blocked`; set again so the
    // guarantee does not depend on how this thread was created.
    if let Err(err) = block_all_signals() {
        let _ = ready_tx.send(Err(err));
        return;
    }
    #[cfg(test)]
    test_hooks::record_signal_mask();

    let runtime = tokio::runtime::Builder::new_current_thread()
        .enable_time()
        .thread_name("nitinol-core-blk")
        .on_thread_start(|| {
            LIVE_THREADS.fetch_add(1, Ordering::AcqRel);
            // Inherited from this thread too; explicit for the same reason.
            let _ = block_all_signals();
            #[cfg(test)]
            test_hooks::record_signal_mask();
        })
        .on_thread_stop(|| {
            LIVE_THREADS.fetch_sub(1, Ordering::AcqRel);
        })
        .build();
    let runtime = match runtime {
        Ok(runtime) => runtime,
        Err(err) => {
            let _ = ready_tx.send(Err(err));
            return;
        }
    };
    let _ = ready_tx.send(Ok(()));

    runtime.block_on(async move {
        #[cfg(test)]
        test_hooks::spawn_blocking_probe();
        let heartbeat = tokio::spawn(heartbeat(wake));
        // A dropped sender means stop as well.
        let _ = stop_rx.await;
        heartbeat.abort();
        let _ = heartbeat.await;
    });
    // Waits for (and joins) the blocking pool threads.
    drop(runtime);
}

/// Demo task: bumps the heartbeat counter and wakes C++ once per period.
async fn heartbeat(wake: Arc<OwnedFd>) {
    let mut ticker = tokio::time::interval_at(Instant::now() + HEARTBEAT_PERIOD, HEARTBEAT_PERIOD);
    ticker.set_missed_tick_behavior(MissedTickBehavior::Delay);
    loop {
        ticker.tick().await;
        HEARTBEATS.fetch_add(1, Ordering::AcqRel);
        signal_wake(&wake);
    }
}

fn signal_wake(fd: &OwnedFd) {
    let one: u64 = 1;
    loop {
        // SAFETY: `fd` is a live eventfd; the buffer is 8 readable bytes.
        let written = unsafe { libc::write(fd.as_raw_fd(), (&raw const one).cast(), size_of::<u64>()) };
        if written >= 0 {
            return;
        }
        let err = io::Error::last_os_error();
        match err.raw_os_error() {
            Some(libc::EINTR) => continue,
            // Counter saturated: a wake is already pending on the C++ side.
            Some(libc::EAGAIN) => return,
            _ => {
                crate::report(format_args!("eventfd write failed: {err}"));
                return;
            }
        }
    }
}

fn new_eventfd() -> io::Result<OwnedFd> {
    // SAFETY: plain syscall wrapper.
    let fd = unsafe { libc::eventfd(0, libc::EFD_CLOEXEC | libc::EFD_NONBLOCK) };
    if fd < 0 {
        return Err(io::Error::last_os_error());
    }
    // SAFETY: `fd` was just created and is owned by nobody else.
    Ok(unsafe { OwnedFd::from_raw_fd(fd) })
}

/// Blocks every signal on the calling thread and returns the previous mask.
fn block_all_signals() -> io::Result<libc::sigset_t> {
    let mut all = MaybeUninit::<libc::sigset_t>::uninit();
    let mut previous = MaybeUninit::<libc::sigset_t>::uninit();
    // SAFETY: both sets are valid out-pointers; sigfillset initialises `all`,
    // pthread_sigmask initialises `previous` on success.
    unsafe {
        libc::sigfillset(all.as_mut_ptr());
        let rc = libc::pthread_sigmask(libc::SIG_SETMASK, all.as_ptr(), previous.as_mut_ptr());
        if rc != 0 {
            return Err(io::Error::from_raw_os_error(rc));
        }
        Ok(previous.assume_init())
    }
}

fn restore_signal_mask(mask: &libc::sigset_t) {
    // SAFETY: `mask` is an initialised set obtained from pthread_sigmask.
    unsafe {
        libc::pthread_sigmask(libc::SIG_SETMASK, mask, std::ptr::null_mut());
    }
}

/// Spawns a thread that starts life with every signal blocked: the mask is
/// inherited at creation, so there is no window in which the new thread could
/// take a signal. The caller's mask is restored before returning.
fn spawn_signal_blocked<F>(name: &str, body: F) -> io::Result<JoinHandle<()>>
where
    F: FnOnce() + Send + 'static,
{
    let previous = block_all_signals()?;
    let spawned = thread::Builder::new().name(name.to_owned()).spawn(body);
    restore_signal_mask(&previous);
    spawned
}

/// Counts live Rust threads (runtime thread + blocking pool) for the tests.
struct LiveThread;

impl LiveThread {
    fn enter() -> Self {
        LIVE_THREADS.fetch_add(1, Ordering::AcqRel);
        LiveThread
    }
}

impl Drop for LiveThread {
    fn drop(&mut self) {
        LIVE_THREADS.fetch_sub(1, Ordering::AcqRel);
    }
}

#[cfg(test)]
pub(crate) mod test_hooks {
    use super::*;
    use std::sync::atomic::AtomicBool;

    static UNBLOCKED_SIGNAL_SEEN: AtomicBool = AtomicBool::new(false);
    static MASKS_RECORDED: AtomicUsize = AtomicUsize::new(0);
    static BLOCKING_PROBE: AtomicBool = AtomicBool::new(false);

    pub(crate) fn live_threads() -> usize {
        LIVE_THREADS.load(Ordering::Acquire)
    }

    pub(crate) fn rust_wake_fd() -> Option<i32> {
        state().as_ref().map(|running| running.wake.as_raw_fd())
    }

    /// Next `start` also runs one `spawn_blocking` job, so a blocking pool
    /// thread exists and must be joined by `stop`.
    pub(crate) fn arm_blocking_probe() {
        BLOCKING_PROBE.store(true, Ordering::Release);
    }

    pub(super) fn spawn_blocking_probe() {
        if BLOCKING_PROBE.swap(false, Ordering::AcqRel) {
            drop(tokio::task::spawn_blocking(|| thread::sleep(Duration::from_millis(50))));
        }
    }

    pub(super) fn record_signal_mask() {
        let mut current = MaybeUninit::<libc::sigset_t>::uninit();
        // SAFETY: query only (null new set); `current` is initialised on success.
        let all_blocked = unsafe {
            libc::pthread_sigmask(libc::SIG_BLOCK, std::ptr::null(), current.as_mut_ptr()) == 0
                // Standard signals and the real-time range; glibc reserves the
                // two in between for itself and never lets them be blocked.
                && (1..32).chain(libc::SIGRTMIN()..=libc::SIGRTMAX()).all(|sig| {
                    // SIGKILL/SIGSTOP cannot be blocked and never show up as such.
                    sig == libc::SIGKILL || sig == libc::SIGSTOP || libc::sigismember(current.as_ptr(), sig) == 1
                })
        };
        if !all_blocked {
            UNBLOCKED_SIGNAL_SEEN.store(true, Ordering::Release);
        }
        MASKS_RECORDED.fetch_add(1, Ordering::AcqRel);
    }

    /// (number of Rust threads that recorded their mask, whether any of them
    /// had a signal unblocked)
    pub(crate) fn signal_masks() -> (usize, bool) {
        (
            MASKS_RECORDED.load(Ordering::Acquire),
            UNBLOCKED_SIGNAL_SEEN.load(Ordering::Acquire),
        )
    }
}
