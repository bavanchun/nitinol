//! Bridge entry points of the `weather` service (see `nitinol_services::weather`).

use std::sync::{Arc, Mutex, MutexGuard, PoisonError};

#[cfg(test)]
use nitinol_services::weather::{Fetch, Timing};
use nitinol_services::weather::{Policy, Snapshot, Status, WeatherService};

use super::ffi::{WeatherData, WeatherSnapshot, WeatherStatus};
use super::{config, fault_point, guard::guard};
use crate::runtime;

const PANICKED: i32 = -libc::ENOTRECOVERABLE;

static SERVICE: Mutex<Option<WeatherService>> = Mutex::new(None);

/// Transport used instead of HTTPS by the tests, which must not use the network.
#[cfg(test)]
pub(super) static TEST_TRANSPORT: Mutex<Option<(Fetch, Timing)>> = Mutex::new(None);

fn service() -> MutexGuard<'static, Option<WeatherService>> {
    // The slot is only ever replaced whole, so a poisoned lock is still valid.
    SERVICE.lock().unwrap_or_else(PoisonError::into_inner)
}

fn status_code(status: Status) -> WeatherStatus {
    match status {
        Status::Off => WeatherStatus::Off,
        Status::Blocked => WeatherStatus::Blocked,
        Status::Waiting => WeatherStatus::Waiting,
        Status::Ready => WeatherStatus::Ready,
        Status::Stale => WeatherStatus::Stale,
    }
}

fn closed() -> WeatherSnapshot {
    WeatherSnapshot {
        generation: 0,
        status: WeatherStatus::Closed,
        fetched_unix: 0,
        data: WeatherData::default(),
    }
}

fn policy(allowed_hosts: &[String], offline: bool) -> Policy {
    Policy::new(allowed_hosts.iter().cloned(), offline)
}

#[allow(clippy::ptr_arg, reason = "the cxx bridge signature is `&Vec<String>`")]
pub(super) fn weather_open(allowed_hosts: &Vec<String>, offline: bool) -> i32 {
    guard(
        "weather_open",
        || PANICKED,
        || {
            fault_point("weather_open");
            // The settings come from the config service, which must be open.
            let Some(store) = config::shared_store() else {
                return -libc::ENODEV;
            };
            let mut slot = service();
            if slot.is_some() {
                return -libc::EALREADY;
            }
            let wake: nitinol_services::weather::Wake = Arc::new(runtime::wake_main_loop);
            let policy = policy(allowed_hosts, offline);
            #[cfg(test)]
            let injected = TEST_TRANSPORT.lock().unwrap_or_else(PoisonError::into_inner).clone();
            #[cfg(test)]
            let started = match injected {
                Some((fetch, timing)) => WeatherService::start_with(&store, policy, wake, fetch, timing),
                None => WeatherService::start(&store, policy, wake),
            };
            #[cfg(not(test))]
            let started = WeatherService::start(&store, policy, wake);
            match started {
                Ok(started) => {
                    *slot = Some(started);
                    0
                }
                Err(err) => {
                    crate::report(format_args!("weather_open failed: {err}"));
                    -err.raw_os_error().unwrap_or(libc::EIO)
                }
            }
        },
    )
}

#[allow(clippy::ptr_arg, reason = "the cxx bridge signature is `&Vec<String>`")]
pub(super) fn weather_set_policy(allowed_hosts: &Vec<String>, offline: bool) -> i32 {
    guard(
        "weather_set_policy",
        || PANICKED,
        || {
            fault_point("weather_set_policy");
            match service().as_ref() {
                Some(running) => {
                    running.set_policy(policy(allowed_hosts, offline));
                    0
                }
                None => -libc::ENODEV,
            }
        },
    )
}

pub(super) fn weather_request_refresh() -> i32 {
    guard(
        "weather_request_refresh",
        || PANICKED,
        || {
            fault_point("weather_request_refresh");
            match service().as_ref() {
                Some(running) => {
                    running.request_refresh();
                    0
                }
                None => -libc::ENODEV,
            }
        },
    )
}

pub(super) fn has_events() -> bool {
    service().as_ref().is_some_and(WeatherService::has_events)
}

/// Also called by `core_stop` and when the config service closes.
pub(super) fn close() {
    // Dropping the service joins its thread; take it out of the lock first so
    // the join does not run under it.
    let taken = service().take();
    drop(taken);
}

pub(super) fn weather_close() {
    guard(
        "weather_close",
        || (),
        || {
            fault_point("weather_close");
            close();
        },
    );
}

pub(super) fn weather_snapshot() -> WeatherSnapshot {
    guard("weather_snapshot", closed, || {
        fault_point("weather_snapshot");
        match service().as_ref() {
            Some(running) => {
                let Snapshot {
                    generation,
                    status,
                    data,
                    fetched_unix,
                } = running.snapshot();
                WeatherSnapshot {
                    generation,
                    status: status_code(status),
                    fetched_unix,
                    data: WeatherData {
                        uv: data.uv,
                        humidity: data.humidity,
                        sunrise: data.sunrise,
                        sunset: data.sunset,
                        wind_dir: data.wind_dir,
                        w_code: data.w_code,
                        city: data.city,
                        wind: data.wind,
                        precip: data.precip,
                        visib: data.visib,
                        press: data.press,
                        temp: data.temp,
                        temp_feels_like: data.temp_feels_like,
                    },
                }
            }
            None => closed(),
        }
    })
}

pub(super) fn weather_take_events() -> u32 {
    guard(
        "weather_take_events",
        || 0,
        || {
            fault_point("weather_take_events");
            service().as_ref().map_or(0, WeatherService::take_events)
        },
    )
}
