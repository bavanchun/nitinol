//! Bridge entry points of the `config` service (see `nitinol_services::config`).

use std::path::PathBuf;
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};

use nitinol_services::config::{ConfigService, ConfigStore, SetError, Snapshot, Status};

use super::ffi::{ConfigSnapshot, ConfigStatus};
use super::{fault_point, guard::guard};
use crate::runtime;

const PANICKED: i32 = -libc::ENOTRECOVERABLE;

static SERVICE: Mutex<Option<ConfigService>> = Mutex::new(None);

fn service() -> MutexGuard<'static, Option<ConfigService>> {
    // The slot is only ever replaced whole, so a poisoned lock is still valid.
    SERVICE.lock().unwrap_or_else(PoisonError::into_inner)
}

fn status_code(status: Status) -> ConfigStatus {
    match status {
        Status::Defaults => ConfigStatus::Defaults,
        Status::Loaded => ConfigStatus::Loaded,
        Status::Malformed => ConfigStatus::Malformed,
    }
}

fn closed() -> ConfigSnapshot {
    ConfigSnapshot {
        generation: 0,
        status: ConfigStatus::Closed,
        json: String::new(),
    }
}

fn set_errno(err: &SetError) -> i32 {
    -match err {
        SetError::NotOwned => libc::EPERM,
        SetError::InvalidValue => libc::EINVAL,
        SetError::FileMalformed => libc::EBADMSG,
        SetError::Contended => libc::EAGAIN,
        SetError::Io(err) => err.raw_os_error().unwrap_or(libc::EIO),
    }
}

pub(super) fn config_default_path() -> String {
    guard("config_default_path", String::new, || {
        fault_point("config_default_path");
        nitinol_services::config::default_path().map_or_else(String::new, |p| p.to_string_lossy().into_owned())
    })
}

pub(super) fn config_open(path: &str) -> i32 {
    guard(
        "config_open",
        || PANICKED,
        || {
            fault_point("config_open");
            if path.is_empty() {
                return -libc::EINVAL;
            }
            let mut slot = service();
            if slot.is_some() {
                return -libc::EALREADY;
            }
            let wake: nitinol_services::config::Wake = Arc::new(runtime::wake_main_loop);
            match ConfigService::start(PathBuf::from(path), wake) {
                Ok(started) => {
                    *slot = Some(started);
                    0
                }
                Err(err) => {
                    crate::report(format_args!("config_open failed: {err}"));
                    -err.raw_os_error().unwrap_or(libc::EIO)
                }
            }
        },
    )
}

pub(super) fn has_events() -> bool {
    service().as_ref().is_some_and(|running| running.store().has_events())
}

/// The store of the open service, for services that follow the configuration.
pub(super) fn shared_store() -> Option<Arc<ConfigStore>> {
    service().as_ref().map(ConfigService::shared_store)
}

/// Also called by `core_stop`. The weather service follows this one, so it
/// stops first.
pub(super) fn close() {
    super::weather::close();
    // Dropping the service joins the watcher; take it out of the lock first so
    // the join does not run under it.
    let taken = service().take();
    drop(taken);
}

pub(super) fn config_close() {
    guard(
        "config_close",
        || (),
        || {
            fault_point("config_close");
            close();
        },
    );
}

pub(super) fn config_is_open() -> bool {
    guard("config_is_open", || false, || service().is_some())
}

pub(super) fn config_snapshot() -> ConfigSnapshot {
    guard("config_snapshot", closed, || {
        fault_point("config_snapshot");
        match service().as_ref() {
            Some(running) => {
                let Snapshot {
                    generation,
                    status,
                    json,
                } = running.store().snapshot();
                ConfigSnapshot {
                    generation,
                    status: status_code(status),
                    json,
                }
            }
            None => closed(),
        }
    })
}

pub(super) fn config_take_events() -> u32 {
    guard(
        "config_take_events",
        || 0,
        || {
            fault_point("config_take_events");
            service().as_ref().map_or(0, |running| running.store().take_events())
        },
    )
}

pub(super) fn config_set(key: &str, value_json: &str) -> i32 {
    guard(
        "config_set",
        || PANICKED,
        || {
            fault_point("config_set");
            let slot = service();
            let Some(running) = slot.as_ref() else {
                return -libc::ENODEV;
            };
            match running.store().set(key, value_json) {
                Ok(()) => 0,
                Err(err) => {
                    crate::report(format_args!("config_set {key} failed: {err}"));
                    set_errno(&err)
                }
            }
        },
    )
}
