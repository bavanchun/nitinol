//! Watches one file through its parent directory, so the watch survives the
//! file being replaced by a rename (how `qs`, matugen and editors write).
//!
//! The watcher only calls `reload` (from its own thread): after the watch is
//! (re)established, and after every settled burst of changes to the file.

use std::ffi::OsString;
use std::io;
use std::os::fd::{AsRawFd, FromRawFd, OwnedFd};
use std::path::{Path, PathBuf};
use std::sync::Arc;
use std::thread::JoinHandle;

use inotify::{EventMask, Inotify, WatchMask};

use crate::thread::spawn_signal_blocked;

/// Quiet period after the last event before the file is re-read, so a writer
/// that truncates and writes in several steps is read once, complete.
const SETTLE_MS: i32 = 40;
/// How long to wait before retrying when the watched directory does not exist.
const RETRY_MS: i32 = 1000;

/// Called from the watcher thread to re-read the file.
pub(crate) type Reload = Arc<dyn Fn() + Send + Sync>;

pub(crate) struct Watcher {
    label: &'static str,
    stop: Arc<OwnedFd>,
    thread: Option<JoinHandle<()>>,
}

/// What the watcher thread works on.
struct Target {
    label: &'static str,
    path: PathBuf,
    reload: Reload,
}

impl Watcher {
    /// `label` names the thread and prefixes diagnostics.
    pub(crate) fn spawn(label: &'static str, path: PathBuf, reload: Reload) -> io::Result<Self> {
        // SAFETY: plain syscall wrapper.
        let raw = unsafe { libc::eventfd(0, libc::EFD_CLOEXEC | libc::EFD_NONBLOCK) };
        if raw < 0 {
            return Err(io::Error::last_os_error());
        }
        // SAFETY: `raw` was just created and is owned by nobody else.
        let stop = Arc::new(unsafe { OwnedFd::from_raw_fd(raw) });
        let thread_stop = Arc::clone(&stop);
        let target = Target { label, path, reload };
        let thread = spawn_signal_blocked(&format!("nitinol-{label}"), move || run(&target, &thread_stop))?;
        Ok(Watcher {
            label,
            stop,
            thread: Some(thread),
        })
    }
}

impl Drop for Watcher {
    fn drop(&mut self) {
        let one: u64 = 1;
        // SAFETY: `stop` is a live eventfd; the buffer is 8 readable bytes.
        let written = unsafe { libc::write(self.stop.as_raw_fd(), (&raw const one).cast(), size_of::<u64>()) };
        if written < 0 {
            crate::report(format_args!(
                "{} watcher stop signal failed: {}",
                self.label,
                io::Error::last_os_error()
            ));
        }
        if let Some(thread) = self.thread.take()
            && thread.join().is_err()
        {
            crate::report(format_args!("{} watcher thread panicked", self.label));
        }
    }
}

/// Waits until `fds` is readable or `timeout_ms` passes. Returns the revents
/// of each fd; `None` on an unrecoverable poll error.
fn poll(fds: &mut [libc::pollfd], timeout_ms: i32) -> Option<()> {
    loop {
        // SAFETY: `fds` is a valid slice of pollfd.
        let rc = unsafe { libc::poll(fds.as_mut_ptr(), fds.len() as libc::nfds_t, timeout_ms) };
        if rc >= 0 {
            return Some(());
        }
        if io::Error::last_os_error().kind() != io::ErrorKind::Interrupted {
            return None;
        }
    }
}

fn pollfd(fd: i32) -> libc::pollfd {
    libc::pollfd {
        fd,
        events: libc::POLLIN,
        revents: 0,
    }
}

/// Sleeps up to `ms`; returns false when asked to stop meanwhile.
fn sleep_or_stop(stop: &OwnedFd, ms: i32) -> bool {
    let mut fds = [pollfd(stop.as_raw_fd())];
    poll(&mut fds, ms).is_some() && fds[0].revents == 0
}

fn target_path(path: &Path) -> Option<std::path::PathBuf> {
    std::fs::canonicalize(path).ok().or_else(|| {
        let link = std::fs::read_link(path).ok()?;
        Some(if link.is_absolute() {
            link
        } else {
            path.parent()?.join(link)
        })
    })
}

fn run(target: &Target, stop: &OwnedFd) {
    let Some(dir) = target.path.parent().map(Path::to_path_buf) else {
        return;
    };
    let dir = if dir.as_os_str().is_empty() { ".".into() } else { dir };
    let Some(name) = target.path.file_name().map(OsString::from) else {
        return;
    };

    loop {
        let inotify = match Inotify::init().and_then(|inotify| {
            inotify.watches().add(
                &dir,
                WatchMask::CLOSE_WRITE
                    | WatchMask::MOVED_TO
                    | WatchMask::MOVED_FROM
                    | WatchMask::CREATE
                    | WatchMask::DELETE
                    | WatchMask::DELETE_SELF
                    | WatchMask::MOVE_SELF,
            )?;
            if let Some(resolved) = target_path(&target.path)
                && let Some(parent) = resolved.parent()
                && parent != dir
            {
                inotify.watches().add(
                    parent,
                    WatchMask::CLOSE_WRITE
                        | WatchMask::MOVED_TO
                        | WatchMask::MOVED_FROM
                        | WatchMask::CREATE
                        | WatchMask::DELETE
                        | WatchMask::DELETE_SELF
                        | WatchMask::MOVE_SELF,
                )?;
            }
            Ok(inotify)
        }) {
            Ok(inotify) => inotify,
            Err(err) => {
                // Typically the directory does not exist yet: keep trying.
                if err.kind() != io::ErrorKind::NotFound {
                    crate::report(format_args!(
                        "{} watch on {} failed: {err}",
                        target.label,
                        dir.display()
                    ));
                }
                if !sleep_or_stop(stop, RETRY_MS) {
                    return;
                }
                continue;
            }
        };
        // Anything written between the initial load and the watch.
        (target.reload)();
        let target_name = target_path(&target.path).and_then(|p| p.file_name().map(OsString::from));
        if !watch_until_lost(target, stop, inotify, &name, target_name.as_ref()) {
            return;
        }
        (target.reload)();
    }
}

#[derive(Default)]
struct Drained {
    relevant: bool,
    lost: bool,
}

/// Reads every pending event without blocking.
fn drain(
    label: &str,
    inotify: &mut Inotify,
    buffer: &mut [u8],
    name: &OsString,
    target_name: Option<&OsString>,
) -> Drained {
    let mut drained = Drained::default();
    loop {
        let events = match inotify.read_events(buffer) {
            Ok(events) => events,
            Err(err) if err.kind() == io::ErrorKind::WouldBlock => return drained,
            Err(err) => {
                crate::report(format_args!("{label} watcher read failed: {err}"));
                drained.lost = true;
                return drained;
            }
        };
        for event in events {
            if event
                .mask
                .intersects(EventMask::DELETE_SELF | EventMask::MOVE_SELF | EventMask::IGNORED)
            {
                drained.lost = true;
            }
            // Overflow means events were dropped: re-read to be safe.
            if event.mask.contains(EventMask::Q_OVERFLOW)
                || event
                    .name
                    .is_some_and(|n| n == name.as_os_str() || target_name.is_some_and(|target| n == target.as_os_str()))
            {
                drained.relevant = true;
            }
        }
    }
}

/// Returns false when asked to stop, true when the watch was lost (directory
/// moved or removed) and must be re-established.
fn watch_until_lost(
    target: &Target,
    stop: &OwnedFd,
    mut inotify: Inotify,
    name: &OsString,
    target_name: Option<&OsString>,
) -> bool {
    let mut buffer = [0u8; 4096];
    loop {
        let mut fds = [pollfd(stop.as_raw_fd()), pollfd(inotify.as_raw_fd())];
        if poll(&mut fds, -1).is_none() {
            crate::report(format_args!("{} watcher poll failed; watcher stopped", target.label));
            return false;
        }
        if fds[0].revents != 0 {
            return false;
        }
        let mut seen = drain(target.label, &mut inotify, &mut buffer, name, target_name);
        // Let a multi-step writer finish: wait until the directory is quiet.
        while seen.relevant && !seen.lost {
            let mut quiet = [pollfd(stop.as_raw_fd()), pollfd(inotify.as_raw_fd())];
            if poll(&mut quiet, SETTLE_MS).is_none() || quiet[0].revents != 0 {
                return false;
            }
            if quiet[1].revents == 0 {
                break;
            }
            let more = drain(target.label, &mut inotify, &mut buffer, name, target_name);
            seen.lost |= more.lost;
        }
        if seen.lost {
            return true;
        }
        if seen.relevant {
            (target.reload)();
            return true; // Re-resolve the target after changes to the symlink.
        }
    }
}
