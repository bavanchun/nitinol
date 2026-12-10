//! Thread helpers shared by the runtime and the services.

use std::io;
use std::mem::MaybeUninit;
use std::thread::{self, JoinHandle};

/// Blocks every signal on the calling thread and returns the previous mask.
pub fn block_all_signals() -> io::Result<libc::sigset_t> {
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
pub fn spawn_signal_blocked<F>(name: &str, body: F) -> io::Result<JoinHandle<()>>
where
    F: FnOnce() + Send + 'static,
{
    let previous = block_all_signals()?;
    let spawned = thread::Builder::new().name(name.to_owned()).spawn(body);
    restore_signal_mask(&previous);
    spawned
}
