//! Bridge entry points of the `theme` service (see `nitinol_services::theme`).

use std::path::PathBuf;
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};

use nitinol_services::theme::{Snapshot, Status, ThemeService};

use super::ffi::{ThemeRole, ThemeSnapshot, ThemeStatus};
use super::{fault_point, guard::guard};
use crate::runtime;

const PANICKED: i32 = -libc::ENOTRECOVERABLE;

static SERVICE: Mutex<Option<ThemeService>> = Mutex::new(None);

fn service() -> MutexGuard<'static, Option<ThemeService>> {
    // The slot is only ever replaced whole, so a poisoned lock is still valid.
    SERVICE.lock().unwrap_or_else(PoisonError::into_inner)
}

fn status_code(status: Status) -> ThemeStatus {
    match status {
        Status::Defaults => ThemeStatus::Defaults,
        Status::Loaded => ThemeStatus::Loaded,
        Status::Malformed => ThemeStatus::Malformed,
    }
}

fn closed() -> ThemeSnapshot {
    ThemeSnapshot {
        generation: 0,
        status: ThemeStatus::Closed,
        dark_mode: true,
        roles: Vec::new(),
    }
}

pub(super) fn theme_default_path() -> String {
    guard("theme_default_path", String::new, || {
        fault_point("theme_default_path");
        nitinol_services::theme::default_path().map_or_else(String::new, |p| p.to_string_lossy().into_owned())
    })
}

pub(super) fn theme_open(path: &str) -> i32 {
    guard(
        "theme_open",
        || PANICKED,
        || {
            fault_point("theme_open");
            if path.is_empty() {
                return -libc::EINVAL;
            }
            let mut slot = service();
            if slot.is_some() {
                return -libc::EALREADY;
            }
            let wake: nitinol_services::theme::Wake = Arc::new(runtime::wake_main_loop);
            match ThemeService::start(PathBuf::from(path), wake) {
                Ok(started) => {
                    *slot = Some(started);
                    0
                }
                Err(err) => {
                    crate::report(format_args!("theme_open failed: {err}"));
                    -err.raw_os_error().unwrap_or(libc::EIO)
                }
            }
        },
    )
}

pub(super) fn has_events() -> bool {
    service().as_ref().is_some_and(|running| running.store().has_events())
}

/// Also called by `core_stop`.
pub(super) fn close() {
    // Dropping the service joins the watcher; take it out of the lock first so
    // the join does not run under it.
    let taken = service().take();
    drop(taken);
}

pub(super) fn theme_close() {
    guard(
        "theme_close",
        || (),
        || {
            fault_point("theme_close");
            close();
        },
    );
}

pub(super) fn theme_snapshot() -> ThemeSnapshot {
    guard("theme_snapshot", closed, || {
        fault_point("theme_snapshot");
        match service().as_ref() {
            Some(running) => {
                let Snapshot {
                    generation,
                    status,
                    dark_mode,
                    roles,
                } = running.store().snapshot();
                ThemeSnapshot {
                    generation,
                    status: status_code(status),
                    dark_mode,
                    roles: roles
                        .into_iter()
                        .map(|role| ThemeRole {
                            name: role.name,
                            argb: role.argb,
                        })
                        .collect(),
                }
            }
            None => closed(),
        }
    })
}

pub(super) fn theme_take_events() -> u32 {
    guard(
        "theme_take_events",
        || 0,
        || {
            fault_point("theme_take_events");
            service().as_ref().map_or(0, |running| running.store().take_events())
        },
    )
}
