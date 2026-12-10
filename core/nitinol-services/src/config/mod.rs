//! end-4's `config.json`, shared with a running Quickshell (`qs`).
//!
//! Two processes write this file while they run side by side, so:
//!
//! - Reading never fails hard. A missing file means the defaults; a file that
//!   is unreadable or not a JSON object keeps the last good configuration and
//!   raises `EVENT_MALFORMED`. The file itself is never touched in that case.
//! - Writing is restricted to the keys nitinol owns (`OWNED_KEYS`). Each write
//!   re-reads the file, changes only the owned key, and replaces the file
//!   atomically. If another writer got in between the read and the rename, the
//!   write is redone on top of its version. A writer can still race between
//!   the final identity check and rename because qs does not share a lock.
//!   A later qs save from its own stale copy can also overwrite our changes.
//! - Serialization preserves number digits, including large integers, but
//!   normalizes exponent E to e and adds + to unsigned exponents. It also
//!   reformats whitespace, collapses duplicate keys and may re-escape strings.
//!   Objects containing serde_json's reserved number marker are refused to
//!   prevent the parser from mistaking an ordinary object for a number.
//! - The content is only ever parsed as JSON data; nothing in it is executed,
//!   expanded or used as a command.
//!
//! The effective configuration is the embedded end-4 defaults with the file
//! deep-merged on top, which is what `qs` shows for keys missing from the file.

mod file;

#[cfg(test)]
mod tests;

use std::io;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};

use serde_json::{Map, Value};

use crate::watch::Watcher;

/// end-4's defaults (`tools/config-defaults-extract.py` regenerates them).
const DEFAULTS_JSON: &str = include_str!("../../../../reference/end4/defaults/config.json");

/// Keys (dotted paths) nitinol may write. Everything else belongs to `qs`.
pub const OWNED_KEYS: [&str; 2] = ["tray.pinnedItems", "osk.layout"];

/// The effective configuration changed.
pub const EVENT_CHANGED: u32 = 1;
/// The file could not be used; the previous configuration stays in effect.
pub const EVENT_MALFORMED: u32 = 2;

/// Rewrites tried when another writer replaces the file mid-write.
const WRITE_ATTEMPTS: usize = 8;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Status {
    /// No config file: the defaults are in effect.
    Defaults,
    /// The file was read and merged over the defaults.
    Loaded,
    /// The file is unusable; the last good configuration is in effect.
    Malformed,
}

#[derive(Clone, Debug)]
pub struct Snapshot {
    /// Bumped on every change of `json` or `status`; starts at 1.
    pub generation: u64,
    pub status: Status,
    /// The effective configuration as one JSON object.
    pub json: String,
}

#[derive(Debug)]
pub enum SetError {
    /// The key is not in `OWNED_KEYS`.
    NotOwned,
    /// The value is not valid JSON.
    InvalidValue,
    /// The file is not a JSON object; it is left untouched.
    FileMalformed,
    /// Another writer kept replacing the file; gave up without writing.
    Contended,
    Io(io::Error),
}

impl std::fmt::Display for SetError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            SetError::NotOwned => f.write_str("key is not owned by nitinol"),
            SetError::InvalidValue => f.write_str("value is not valid JSON"),
            SetError::FileMalformed => f.write_str("config file is malformed; not overwriting it"),
            SetError::Contended => f.write_str("config file kept changing; gave up"),
            SetError::Io(err) => write!(f, "{err}"),
        }
    }
}

impl From<io::Error> for SetError {
    fn from(err: io::Error) -> Self {
        SetError::Io(err)
    }
}

/// Called (from any thread) when an event is pending.
pub type Wake = Arc<dyn Fn() + Send + Sync>;

/// Called (from the thread that applied the change, with no lock of the store
/// held) after the effective configuration changed. It must be quick, and must
/// not call `reload` or `set`.
pub type Listener = Arc<dyn Fn() + Send + Sync>;

#[derive(Default)]
struct Listeners {
    next_id: u64,
    entries: Vec<(u64, Listener)>,
}

/// Keeps a listener registered; dropping it unregisters the listener.
pub struct Subscription {
    listeners: std::sync::Weak<Mutex<Listeners>>,
    id: u64,
}

impl Drop for Subscription {
    fn drop(&mut self) {
        if let Some(listeners) = self.listeners.upgrade() {
            lock(&listeners).entries.retain(|(id, _)| *id != self.id);
        }
    }
}

struct State {
    effective: Value,
    json: String,
    generation: u64,
    status: Status,
    events: u32,
}

pub struct ConfigStore {
    path: PathBuf,
    defaults: Value,
    wake: Wake,
    listeners: Arc<Mutex<Listeners>>,
    state: Mutex<State>,
    /// Serialises this process's writers; the other process is handled by
    /// the re-read and compare in `set`.
    write_lock: Mutex<()>,
    reload_lock: Mutex<()>,
    #[cfg(test)]
    before_commit: Mutex<Option<Box<dyn FnMut() + Send>>>,
    #[cfg(test)]
    before_publish: Mutex<Option<Box<dyn FnMut() + Send>>>,
}

/// `$XDG_CONFIG_HOME/illogical-impulse/config.json`, falling back to
/// `$HOME/.config/...`. `None` when neither variable names a usable directory.
pub fn default_path() -> Option<PathBuf> {
    let base = std::env::var_os("XDG_CONFIG_HOME")
        .map(PathBuf::from)
        .filter(|p| p.is_absolute())
        .or_else(|| {
            std::env::var_os("HOME")
                .map(PathBuf::from)
                .filter(|p| p.is_absolute())
                .map(|home| home.join(".config"))
        })?;
    Some(base.join("illogical-impulse").join("config.json"))
}

fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    // Every critical section leaves the data consistent, so a poisoned lock is
    // still safe to use.
    mutex.lock().unwrap_or_else(PoisonError::into_inner)
}

fn merge(base: &mut Value, over: Value) {
    match (base, over) {
        (Value::Object(base), Value::Object(over)) => {
            for (key, value) in over {
                match base.get_mut(&key) {
                    Some(slot) => merge(slot, value),
                    None => {
                        base.insert(key, value);
                    }
                }
            }
        }
        (slot, over) => *slot = over,
    }
}

fn set_path(root: &mut Map<String, Value>, path: &str, value: Value) -> Result<(), SetError> {
    let mut keys = path.split('.').peekable();
    let mut node = root;
    while let Some(key) = keys.next() {
        if keys.peek().is_none() {
            node.insert(key.to_owned(), value);
            return Ok(());
        }
        let child = node.entry(key.to_owned()).or_insert_with(|| Value::Object(Map::new()));
        let Value::Object(next) = child else {
            return Err(SetError::FileMalformed);
        };
        node = next;
    }
    Ok(())
}

fn contains_number_marker(raw: &serde_json::value::RawValue) -> bool {
    let text = raw.get().trim_start();
    if text.starts_with('{') {
        let Ok(map) =
            serde_json::from_str::<std::collections::BTreeMap<String, Box<serde_json::value::RawValue>>>(text)
        else {
            return true;
        };
        map.contains_key("$serde_json::private::Number") || map.values().any(|value| contains_number_marker(value))
    } else if text.starts_with('[') {
        let Ok(values) = serde_json::from_str::<Vec<Box<serde_json::value::RawValue>>>(text) else {
            return true;
        };
        values.iter().any(|value| contains_number_marker(value))
    } else {
        false
    }
}

fn parse_object(bytes: &[u8]) -> Option<Map<String, Value>> {
    let raw: &serde_json::value::RawValue = serde_json::from_slice(bytes).ok()?;
    if contains_number_marker(raw) {
        return None;
    }
    match serde_json::from_slice::<Value>(bytes) {
        Ok(Value::Object(map)) => Some(map),
        _ => None,
    }
}

impl ConfigStore {
    /// Loads `path` once. Does not watch it; see `ConfigService`.
    pub fn open(path: PathBuf, wake: Wake) -> io::Result<Arc<Self>> {
        let defaults: Value = serde_json::from_str(DEFAULTS_JSON)
            .map_err(|err| io::Error::new(io::ErrorKind::InvalidData, format!("embedded defaults: {err}")))?;
        let store = Arc::new(ConfigStore {
            path,
            state: Mutex::new(State {
                json: defaults.to_string(),
                effective: defaults.clone(),
                generation: 1,
                status: Status::Defaults,
                events: 0,
            }),
            defaults,
            wake,
            listeners: Arc::default(),
            write_lock: Mutex::new(()),
            reload_lock: Mutex::new(()),
            #[cfg(test)]
            before_commit: Mutex::new(None),
            #[cfg(test)]
            before_publish: Mutex::new(None),
        });
        store.reload();
        // The first load is not news to the caller, which takes a snapshot.
        lock(&store.state).events = 0;
        Ok(store)
    }

    pub fn path(&self) -> &Path {
        &self.path
    }

    pub fn snapshot(&self) -> Snapshot {
        let state = lock(&self.state);
        Snapshot {
            generation: state.generation,
            status: state.status,
            json: state.json.clone(),
        }
    }

    /// Pending `EVENT_*` bits since the previous call.
    pub fn take_events(&self) -> u32 {
        std::mem::take(&mut lock(&self.state).events)
    }

    /// Runs `read` on the effective configuration (an object) without copying it.
    pub fn with_effective<R>(&self, read: impl FnOnce(&Value) -> R) -> R {
        read(&lock(&self.state).effective)
    }

    /// Registers `listener` to be called after each change of the effective
    /// configuration. The first load is not a change.
    pub fn subscribe(&self, listener: Listener) -> Subscription {
        let mut listeners = lock(&self.listeners);
        let id = listeners.next_id;
        listeners.next_id += 1;
        listeners.entries.push((id, listener));
        Subscription {
            listeners: Arc::downgrade(&self.listeners),
            id,
        }
    }

    /// Whether events are waiting for a consumer.
    pub fn has_events(&self) -> bool {
        lock(&self.state).events != 0
    }

    /// Re-reads the file and publishes the result.
    pub fn reload(&self) {
        let _reload = lock(&self.reload_lock);
        let outcome = match file::read(&self.path) {
            Ok(contents) => match parse_object(&contents.bytes) {
                Some(map) => {
                    let mut effective = self.defaults.clone();
                    merge(&mut effective, Value::Object(map));
                    Ok((effective, Status::Loaded))
                }
                None => Err("not a JSON object".to_owned()),
            },
            Err(err) if err.kind() == io::ErrorKind::NotFound => Ok((self.defaults.clone(), Status::Defaults)),
            Err(err) => Err(err.to_string()),
        };

        #[cfg(test)]
        if let Some(hook) = lock(&self.before_publish).as_mut() {
            hook();
        }
        let mut state = lock(&self.state);
        let mut pending = false;
        let mut changed = false;
        match outcome {
            Ok((effective, status)) => {
                let json = effective.to_string();
                if json != state.json || status != state.status {
                    state.effective = effective;
                    state.json = json;
                    state.status = status;
                    state.generation += 1;
                    state.events |= EVENT_CHANGED;
                    pending = true;
                    changed = true;
                }
            }
            Err(reason) => {
                crate::report(format_args!(
                    "config {} unusable ({reason}); keeping the last good configuration",
                    self.path.display()
                ));
                if state.status != Status::Malformed {
                    state.status = Status::Malformed;
                    state.generation += 1;
                }
                state.events |= EVENT_MALFORMED;
                pending = true;
            }
        }
        drop(state);
        if pending {
            (self.wake)();
        }
        if changed {
            let listeners: Vec<Listener> = lock(&self.listeners)
                .entries
                .iter()
                .map(|(_, f)| Arc::clone(f))
                .collect();
            for listener in listeners {
                listener();
            }
        }
    }

    /// Sets one owned key (dotted path) to the JSON value `value_json`.
    pub fn set(&self, key: &str, value_json: &str) -> Result<(), SetError> {
        if !OWNED_KEYS.contains(&key) {
            return Err(SetError::NotOwned);
        }
        let value: Value = serde_json::from_str(value_json).map_err(|_| SetError::InvalidValue)?;
        let _writer = lock(&self.write_lock);

        for _ in 0..WRITE_ATTEMPTS {
            let (mut doc, seen, mode) = match file::read(&self.path) {
                Ok(contents) => {
                    let doc = parse_object(&contents.bytes).ok_or(SetError::FileMalformed)?;
                    (doc, Some(contents.id), Some(contents.mode))
                }
                Err(err) if err.kind() == io::ErrorKind::NotFound => (Map::new(), None, None),
                Err(err) => return Err(err.into()),
            };

            let unchanged = doc.clone();
            set_path(&mut doc, key, value.clone())?;
            if doc == unchanged {
                // Already what we want: no write, so no echo for `qs` to react to.
                self.reload();
                return Ok(());
            }
            let mut bytes = serde_json::to_vec_pretty(&Value::Object(doc))
                .map_err(|err| SetError::Io(io::Error::new(io::ErrorKind::InvalidData, err)))?;
            bytes.push(b'\n');

            let prepared = file::prepare_write(&file::write_target(&self.path), &bytes, mode)?;

            #[cfg(test)]
            if let Some(hook) = lock(&self.before_commit).as_mut() {
                hook();
            }

            // The other writer's window: if the file is not the one we read,
            // start over from its new content instead of overwriting it.
            if file::current_id(&self.path)? != seen {
                continue;
            }
            prepared.commit()?;
            self.reload();
            return Ok(());
        }
        Err(SetError::Contended)
    }
}

/// A store plus the watcher that keeps it current. Dropping it stops and joins
/// the watcher thread.
pub struct ConfigService {
    store: Arc<ConfigStore>,
    _watcher: Watcher,
}

impl ConfigService {
    pub fn start(path: PathBuf, wake: Wake) -> io::Result<Self> {
        let store = ConfigStore::open(path, wake)?;
        let reloading = Arc::clone(&store);
        let watcher = Watcher::spawn(
            "config",
            store.path().to_path_buf(),
            Arc::new(move || reloading.reload()),
        )?;
        Ok(ConfigService {
            store,
            _watcher: watcher,
        })
    }

    pub fn store(&self) -> &ConfigStore {
        &self.store
    }

    /// The store itself, for services that follow the configuration. It stays
    /// usable after the service stops, but is then no longer kept current.
    pub fn shared_store(&self) -> Arc<ConfigStore> {
        Arc::clone(&self.store)
    }
}
