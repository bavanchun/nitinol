//! The bar's weather, fetched from wttr.in like end-4's `Weather.qml`.
//!
//! - Off unless end-4's `bar.weather.enable` is true (its default is false).
//!   Settings come from the `config` service and are followed live:
//!   `city`, `useUSCS` and `fetchInterval` (minutes).
//! - Network policy: the only host ever contacted is `wttr.in` (a constant
//!   of `http`), and only while `shell.offline_mode` is off.
//!   Otherwise the status is `Blocked` and
//!   nothing is sent.
//! - A request runs on the service's own thread and never blocks the caller.
//!   It has connect, handshake and total time limits, a size limit, and
//!   redirects are not followed. After a failure the last data stays
//!   (`Stale`) and the next try comes after 30 s, doubling up to the normal
//!   interval.
//! - GPS: `Weather.qml` can ask Qt Positioning for coordinates. The core has
//!   no geoclue client, so `enableGPS` is ignored and the configured city is
//!   used, which is what `Weather.qml` itself does when no GPS backend
//!   exists. An empty city lets wttr.in locate the caller by IP, as in end-4.

mod http;
mod model;

#[cfg(test)]
mod tests;

use std::io;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, PoisonError, Weak};
use std::thread::JoinHandle;
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use serde_json::Value;
use tokio::sync::Notify;
use tokio::time::Instant;

use crate::config::{ConfigStore, Subscription};
use crate::thread::spawn_signal_blocked;
pub use http::{ENDPOINT_HOST, Fetch, FetchError, FetchFuture, Request, https_fetch, request_path};
pub use model::Data;
use model::parse_observation;

/// The data or the status changed.
pub const EVENT_CHANGED: u32 = 1;

/// `fetchInterval` bounds, in minutes. End-4 does not clamp; 0 would make it
/// request in a loop.
const MIN_INTERVAL_MINUTES: u64 = 1;
const MAX_INTERVAL_MINUTES: u64 = 24 * 60;
const DEFAULT_INTERVAL_MINUTES: u64 = 10;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Status {
    /// `bar.weather.enable` is false.
    Off,
    /// Enabled, but the network policy does not allow wttr.in.
    Blocked,
    /// Enabled and allowed; no data yet.
    Waiting,
    /// The last request succeeded.
    Ready,
    /// The last request failed; the previous data is still shown.
    Stale,
}

/// The `bar.weather.*` keys of end-4's config that matter here.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Settings {
    pub enable: bool,
    pub city: String,
    pub use_uscs: bool,
    pub interval_minutes: u64,
}

impl Settings {
    /// Reads the keys from an effective end-4 config; a key of the wrong type
    /// counts as its default.
    pub fn from_config(config: &Value) -> Self {
        let weather = config.pointer("/bar/weather");
        let get = |key: &str| weather.and_then(|w| w.get(key));
        let minutes = get("fetchInterval")
            .and_then(Value::as_f64)
            .filter(|m| m.is_finite())
            .map_or(DEFAULT_INTERVAL_MINUTES, |m| {
                (m.ceil().max(0.0) as u64).clamp(MIN_INTERVAL_MINUTES, MAX_INTERVAL_MINUTES)
            });
        Settings {
            enable: get("enable").and_then(Value::as_bool).unwrap_or(false),
            city: get("city").and_then(Value::as_str).unwrap_or_default().to_owned(),
            use_uscs: get("useUSCS").and_then(Value::as_bool).unwrap_or(false),
            interval_minutes: minutes,
        }
    }
}

/// The project's network policy, as `HttpClient` applies it.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Policy {
    allowed_hosts: Vec<String>,
    offline: bool,
}

/// Lower-cases and drops one trailing dot, like `HttpClient`'s `normalizeHost`.
fn normalize_host(host: &str) -> String {
    let mut out = host.to_ascii_lowercase();
    if out.len() > 1 && out.ends_with('.') {
        out.pop();
    }
    out
}

impl Policy {
    /// `hosts` is `shell.allowed_https_hosts`. Entries that are not a bare
    /// host name are skipped, as `HttpClient::setAllowedHttpsHosts` does.
    pub fn new(hosts: impl IntoIterator<Item = String>, offline: bool) -> Self {
        let allowed_hosts = hosts
            .into_iter()
            .map(|entry| normalize_host(&entry))
            .filter(|host| {
                let bracketed = host.starts_with('[') && host.ends_with(']');
                !host.is_empty()
                    && host != "."
                    && !host
                        .chars()
                        .any(|c| c == '/' || c.is_whitespace() || (c == ':' && !bracketed))
            })
            .collect();
        Policy { allowed_hosts, offline }
    }

    /// Whether `host` may be contacted at all.
    pub fn permits(&self, host: &str) -> bool {
        !self.offline && self.allowed_hosts.contains(&normalize_host(host))
    }
}

#[derive(Clone, Debug)]
pub struct Snapshot {
    /// Bumped on every change of `status`, `data` or `fetched_unix`; starts at 1.
    pub generation: u64,
    pub status: Status,
    /// Default (empty text) while `status` is `Off`, `Blocked` or `Waiting`.
    pub data: Data,
    /// Unix time of the last successful request; 0 when there is none.
    pub fetched_unix: u64,
}

/// Wait times; tests shorten them.
#[derive(Clone, Copy, Debug)]
pub struct Timing {
    /// What one `fetchInterval` minute lasts.
    pub minute: Duration,
    /// Wait before the first retry; doubles per failure up to the interval.
    pub retry_base: Duration,
    /// Limit for one whole request.
    pub fetch_timeout: Duration,
}

impl Default for Timing {
    fn default() -> Self {
        Timing {
            minute: Duration::from_secs(60),
            retry_base: Duration::from_secs(30),
            fetch_timeout: Duration::from_secs(20),
        }
    }
}

/// Called (from the service thread) when an event is pending.
pub type Wake = Arc<dyn Fn() + Send + Sync>;

fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    mutex.lock().unwrap_or_else(PoisonError::into_inner)
}

#[derive(Clone, PartialEq, Eq)]
struct Inputs {
    settings: Settings,
    policy: Policy,
}

struct State {
    generation: u64,
    status: Status,
    data: Data,
    fetched_unix: u64,
    events: u32,
}

struct Shared {
    inputs: Mutex<Inputs>,
    state: Mutex<State>,
    /// Wakes the worker: inputs changed or stop requested. `notify_one`
    /// stores a permit, so a notification before the wait is not lost.
    changed: Notify,
    stop: AtomicBool,
    /// A request was asked for out of schedule (`request_refresh`).
    refresh: AtomicBool,
    wake: Wake,
}

impl Shared {
    fn inputs(&self) -> Inputs {
        lock(&self.inputs).clone()
    }

    fn update_inputs(&self, change: impl FnOnce(&mut Inputs)) {
        let mut inputs = lock(&self.inputs);
        let before = inputs.clone();
        change(&mut inputs);
        let differs = *inputs != before;
        drop(inputs);
        if differs {
            self.changed.notify_one();
        }
    }

    fn stopping(&self) -> bool {
        self.stop.load(Ordering::Acquire)
    }

    fn publish(&self, status: Status, data: &Data, fetched_unix: u64) {
        let mut state = lock(&self.state);
        if state.status == status && state.data == *data && state.fetched_unix == fetched_unix {
            return;
        }
        state.status = status;
        state.data = data.clone();
        state.fetched_unix = fetched_unix;
        state.generation += 1;
        state.events |= EVENT_CHANGED;
        drop(state);
        (self.wake)();
    }
}

/// The weather worker and its subscription to the configuration. Dropping it
/// stops the worker and joins its thread.
pub struct WeatherService {
    shared: Arc<Shared>,
    thread: Option<JoinHandle<()>>,
    _subscription: Subscription,
}

impl WeatherService {
    /// Starts the service on the production transport (HTTPS to wttr.in).
    pub fn start(config: &Arc<ConfigStore>, policy: Policy, wake: Wake) -> io::Result<Self> {
        Self::start_with(config, policy, wake, https_fetch(), Timing::default())
    }

    /// `start` with another transport and other wait times: the injection
    /// point for tests that must not use the network.
    pub fn start_with(
        config: &Arc<ConfigStore>,
        policy: Policy,
        wake: Wake,
        fetch: Fetch,
        timing: Timing,
    ) -> io::Result<Self> {
        Self::start_with_hook(config, policy, wake, fetch, timing, || {})
    }

    fn start_with_hook(
        config: &Arc<ConfigStore>,
        policy: Policy,
        wake: Wake,
        fetch: Fetch,
        timing: Timing,
        before_subscribe: impl FnOnce(),
    ) -> io::Result<Self> {
        let shared = Arc::new(Shared {
            inputs: Mutex::new(Inputs {
                settings: config.with_effective(Settings::from_config),
                policy,
            }),
            state: Mutex::new(State {
                generation: 1,
                status: Status::Off,
                data: Data::default(),
                fetched_unix: 0,
                events: 0,
            }),
            changed: Notify::new(),
            stop: AtomicBool::new(false),
            refresh: AtomicBool::new(false),
            wake,
        });

        before_subscribe();
        // A weak reference: the store must not be kept alive by its own listener.
        let store: Weak<ConfigStore> = Arc::downgrade(config);
        let following = Arc::clone(&shared);
        let subscription = config.subscribe(Arc::new(move || {
            if let Some(store) = store.upgrade() {
                store.with_effective(|config| {
                    following.update_inputs(|inputs| inputs.settings = Settings::from_config(config));
                });
            }
        }));

        config.with_effective(|config| {
            shared.update_inputs(|inputs| inputs.settings = Settings::from_config(config));
        });

        let runtime = tokio::runtime::Builder::new_current_thread().enable_all().build()?;
        let worker = Arc::clone(&shared);
        let thread = spawn_signal_blocked("nitinol-weather", move || {
            runtime.block_on(run(&worker, &fetch, timing));
            // A name lookup in flight cannot be interrupted; do not wait for it.
            runtime.shutdown_background();
        })?;
        Ok(WeatherService {
            shared,
            thread: Some(thread),
            _subscription: subscription,
        })
    }

    /// Replaces the network policy (after `shell.allowed_https_hosts` or
    /// `shell.offline_mode` changed).
    pub fn set_policy(&self, policy: Policy) {
        self.shared.update_inputs(|inputs| inputs.policy = policy);
    }

    /// Asks for a request now, out of schedule, like `Weather.getData()`
    /// (the bar's right click). Ignored while the weather is off or offline;
    /// a request already in flight answers it.
    pub fn request_refresh(&self) {
        self.shared.refresh.store(true, Ordering::Release);
        self.shared.changed.notify_one();
    }

    pub fn snapshot(&self) -> Snapshot {
        let state = lock(&self.shared.state);
        Snapshot {
            generation: state.generation,
            status: state.status,
            data: state.data.clone(),
            fetched_unix: state.fetched_unix,
        }
    }

    /// Pending `EVENT_*` bits since the previous call.
    pub fn take_events(&self) -> u32 {
        std::mem::take(&mut lock(&self.shared.state).events)
    }

    /// Whether events are waiting for a consumer.
    pub fn has_events(&self) -> bool {
        lock(&self.shared.state).events != 0
    }
}

impl Drop for WeatherService {
    fn drop(&mut self) {
        self.shared.stop.store(true, Ordering::Release);
        self.shared.changed.notify_one();
        if let Some(thread) = self.thread.take()
            && thread.join().is_err()
        {
            crate::report(format_args!("weather thread panicked"));
        }
    }
}

fn unix_now() -> u64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |d| d.as_secs())
}

/// What the worker knows between two passes of its loop.
#[derive(Default)]
struct Worker {
    /// City of the request schedule; a change of it means "fetch now".
    scheduled_city: Option<String>,
    next_due: Option<Instant>,
    last_attempt: Option<Instant>,
    failures: u32,
    observation: Option<model::Observation>,
    fetched_unix: u64,
}

impl Worker {
    fn forget(&mut self) {
        *self = Worker::default();
    }

    fn interval(settings: &Settings, timing: &Timing) -> Duration {
        timing
            .minute
            .saturating_mul(u32::try_from(settings.interval_minutes).unwrap_or(u32::MAX))
    }

    fn retry_delay(&self, settings: &Settings, timing: &Timing) -> Duration {
        let doubling = 1u32 << self.failures.saturating_sub(1).min(16);
        timing
            .retry_base
            .saturating_mul(doubling)
            .min(Self::interval(settings, timing))
    }
}

async fn run(shared: &Shared, fetch: &Fetch, timing: Timing) {
    let mut worker = Worker::default();
    loop {
        if shared.stopping() {
            return;
        }
        let Inputs { settings, policy } = shared.inputs();

        if !settings.enable {
            worker.forget();
            shared.refresh.store(false, Ordering::Release);
            shared.publish(Status::Off, &Data::default(), 0);
            shared.changed.notified().await;
            continue;
        }
        if policy.offline {
            worker.forget();
            shared.refresh.store(false, Ordering::Release);
            shared.publish(Status::Blocked, &Data::default(), 0);
            shared.changed.notified().await;
            continue;
        }

        let now = Instant::now();
        if worker.scheduled_city.as_ref() != Some(&settings.city) {
            // First pass after enabling, or the location changed: fetch now.
            worker.scheduled_city = Some(settings.city.clone());
            worker.next_due = Some(now);
            worker.failures = 0;
            worker.observation = None;
            worker.fetched_unix = 0;
        } else if worker.failures == 0
            && let Some(last) = worker.last_attempt
        {
            // The interval may have changed since the last request.
            worker.next_due = Some(last + Worker::interval(&settings, &timing));
        }
        if shared.refresh.swap(false, Ordering::AcqRel) {
            worker.next_due = Some(now);
        }

        // The units are applied to what is already known, without a request.
        let status = match (&worker.observation, worker.failures) {
            (None, _) => Status::Waiting,
            (Some(_), 0) => Status::Ready,
            (Some(_), _) => Status::Stale,
        };
        let data = worker
            .observation
            .as_ref()
            .map_or_else(Data::default, |observation| observation.refine(settings.use_uscs));
        shared.publish(status, &data, worker.fetched_unix);

        let due = worker.next_due.unwrap_or(now);
        if due > now {
            tokio::select! {
                () = tokio::time::sleep_until(due) => {}
                () = shared.changed.notified() => {}
            }
            continue;
        }

        let request = Request {
            host: ENDPOINT_HOST.to_owned(),
            path: request_path(&settings.city),
        };
        let attempt = {
            let future = tokio::time::timeout(timing.fetch_timeout, fetch(request));
            tokio::pin!(future);
            loop {
                tokio::select! {
                    result = &mut future => break Some(result),
                    () = shared.changed.notified() => {
                        let current = shared.inputs();
                        if shared.stopping() || !current.settings.enable || current.policy.offline
                            || current.settings.city != settings.city {
                            break None;
                        }
                    }
                }
            }
        };
        let Some(attempt) = attempt else { continue };
        // A refresh asked for while the request ran is answered by it.
        shared.refresh.store(false, Ordering::Release);
        worker.last_attempt = Some(Instant::now());
        let outcome = match attempt {
            Ok(Ok(body)) => parse_observation(&body),
            Ok(Err(err)) => Err(err),
            Err(_) => Err(FetchError::Timeout),
        };
        match outcome {
            Ok(observation) => {
                worker.observation = Some(observation);
                worker.fetched_unix = unix_now();
                worker.failures = 0;
                worker.next_due = Some(Instant::now() + Worker::interval(&settings, &timing));
            }
            Err(err) => {
                worker.failures = worker.failures.saturating_add(1);
                worker.next_due = Some(Instant::now() + worker.retry_delay(&settings, &timing));
                crate::report(format_args!("weather request failed: {err}"));
            }
        }
    }
}
