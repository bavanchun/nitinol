//! The Material colors end-4 generates with `matugen`, shared with a running
//! Quickshell (`qs`).
//!
//! end-4 reads `$XDG_STATE_HOME/quickshell/user/generated/colors.json`
//! (`~/.local/state/quickshell/...` by default), a flat object of snake_case
//! role names to `#rrggbb` strings that `switchwall.sh` rewrites on every
//! wallpaper or mode change. This service reads and watches that file; it
//! never writes it.
//!
//! - The effective palette is end-4's built-in dark palette (`defaults.rs`,
//!   what `Appearance.qml` shows before the file loads) with every valid
//!   entry of the file laid over it.
//! - An entry whose value is not a color is ignored. A file that cannot be
//!   read, is not a JSON object, or has no valid color at all (an empty or
//!   half-written file) keeps the last good palette and raises
//!   `EVENT_MALFORMED`.
//! - A missing file means the built-in palette.
//! - The content is only parsed as data.

mod defaults;

#[cfg(test)]
mod tests;

use std::ffi::OsString;
use std::io;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};

use serde_json::Value;

use crate::fsutil::read_regular;
use crate::watch::Watcher;
use defaults::DEFAULTS;

/// The palette changed.
pub const EVENT_CHANGED: u32 = 1;
/// The file could not be used; the previous palette stays in effect.
pub const EVENT_MALFORMED: u32 = 2;

/// A palette file larger than this is not matugen output.
const MAX_FILE_BYTES: u64 = 1024 * 1024;
/// Longest role name accepted from the file.
const MAX_NAME_LEN: usize = 64;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Status {
    /// No file: the built-in palette is in effect.
    Defaults,
    /// The file was read and laid over the built-in palette.
    Loaded,
    /// The file is unusable; the last good palette is in effect.
    Malformed,
}

/// One palette role.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Role {
    /// snake_case name as in the file, e.g. `surface_container_low`.
    pub name: String,
    /// `0xAARRGGBB`; opaque for every matugen color.
    pub argb: u32,
}

#[derive(Clone, Debug)]
pub struct Snapshot {
    /// Bumped on every change of the palette or the status; starts at 1.
    pub generation: u64,
    pub status: Status,
    /// end-4's `m3colors.darkmode`: HSL lightness of `background` below 0.5.
    pub dark_mode: bool,
    pub roles: Vec<Role>,
}

/// Called (from any thread) when an event is pending.
pub type Wake = Arc<dyn Fn() + Send + Sync>;

struct State {
    roles: Vec<Role>,
    generation: u64,
    status: Status,
    events: u32,
}

pub struct ThemeStore {
    path: PathBuf,
    wake: Wake,
    state: Mutex<State>,
    /// Serialises reads with their publication, so an older read can never
    /// replace a newer one.
    reload_lock: Mutex<()>,
}

/// `$XDG_STATE_HOME/quickshell/user/generated/colors.json`, falling back to
/// `$HOME/.local/state/...`. `None` when neither variable names an absolute
/// directory.
pub fn default_path() -> Option<PathBuf> {
    path_under(std::env::var_os("XDG_STATE_HOME"), std::env::var_os("HOME"))
}

fn path_under(xdg_state_home: Option<OsString>, home: Option<OsString>) -> Option<PathBuf> {
    let base = xdg_state_home
        .map(PathBuf::from)
        .filter(|p| p.is_absolute())
        .or_else(|| {
            home.map(PathBuf::from)
                .filter(|p| p.is_absolute())
                .map(|home| home.join(".local").join("state"))
        })?;
    Some(
        base.join("quickshell")
            .join("user")
            .join("generated")
            .join("colors.json"),
    )
}

fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    // Every critical section leaves the data consistent, so a poisoned lock is
    // still safe to use.
    mutex.lock().unwrap_or_else(PoisonError::into_inner)
}

/// Parses `#rgb`, `#rrggbb` or Qt's `#aarrggbb`.
pub fn parse_color(text: &str) -> Option<u32> {
    let digits = text.strip_prefix('#')?;
    if !digits.bytes().all(|b| b.is_ascii_hexdigit()) {
        return None;
    }
    let value = u32::from_str_radix(digits, 16).ok()?;
    match digits.len() {
        3 => {
            let (r, g, b) = ((value >> 8) & 0xf, (value >> 4) & 0xf, value & 0xf);
            Some(0xff00_0000 | ((r * 0x11) << 16) | ((g * 0x11) << 8) | (b * 0x11))
        }
        6 => Some(0xff00_0000 | value),
        8 => Some(value),
        _ => None,
    }
}

fn valid_name(name: &str) -> bool {
    !name.is_empty()
        && name.len() <= MAX_NAME_LEN
        && name
            .bytes()
            .all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_')
}

/// HSL lightness of an opaque color, as QML's `color.hslLightness`.
fn lightness(argb: u32) -> f64 {
    let channel = |shift: u32| f64::from((argb >> shift) & 0xff) / 255.0;
    let (r, g, b) = (channel(16), channel(8), channel(0));
    (r.max(g).max(b) + r.min(g).min(b)) / 2.0
}

fn builtin() -> Vec<Role> {
    DEFAULTS
        .iter()
        .map(|&(name, argb)| Role {
            name: name.to_owned(),
            argb,
        })
        .collect()
}

/// The built-in palette with the valid entries of `bytes` laid over it, or
/// `None` when the content is not a usable palette file.
fn parse_palette(bytes: &[u8]) -> Option<Vec<Role>> {
    let Value::Object(entries) = serde_json::from_slice::<Value>(bytes).ok()? else {
        return None;
    };
    let mut roles = builtin();
    let indices: std::collections::HashMap<String, usize> = roles
        .iter()
        .enumerate()
        .map(|(index, role)| (role.name.clone(), index))
        .collect();
    let mut valid = 0usize;
    for (name, value) in &entries {
        let Some(argb) = value.as_str().and_then(parse_color) else {
            continue;
        };
        if !valid_name(name) {
            continue;
        }
        valid += 1;
        match indices.get(name) {
            Some(&index) => roles[index].argb = argb,
            None => roles.push(Role {
                name: name.clone(),
                argb,
            }),
        }
    }
    (valid > 0).then_some(roles)
}

impl ThemeStore {
    /// Loads `path` once. Does not watch it; see `ThemeService`.
    pub fn open(path: PathBuf, wake: Wake) -> Arc<Self> {
        let store = Arc::new(ThemeStore {
            path,
            wake,
            state: Mutex::new(State {
                roles: builtin(),
                generation: 1,
                status: Status::Defaults,
                events: 0,
            }),
            reload_lock: Mutex::new(()),
        });
        store.reload();
        // The first load is not news to the caller, which takes a snapshot.
        lock(&store.state).events = 0;
        store
    }

    pub fn path(&self) -> &Path {
        &self.path
    }

    pub fn snapshot(&self) -> Snapshot {
        let state = lock(&self.state);
        let background = state.roles.iter().find(|role| role.name == "background");
        Snapshot {
            generation: state.generation,
            status: state.status,
            dark_mode: background.is_none_or(|role| lightness(role.argb) < 0.5),
            roles: state.roles.clone(),
        }
    }

    /// Pending `EVENT_*` bits since the previous call.
    pub fn take_events(&self) -> u32 {
        std::mem::take(&mut lock(&self.state).events)
    }

    /// Whether events are waiting for a consumer.
    pub fn has_events(&self) -> bool {
        lock(&self.state).events != 0
    }

    /// Re-reads the file and publishes the result.
    pub fn reload(&self) {
        let _reload = lock(&self.reload_lock);
        let outcome = match read_regular(&self.path, MAX_FILE_BYTES) {
            Ok((bytes, _)) => parse_palette(&bytes)
                .map(|roles| (roles, Status::Loaded))
                .ok_or_else(|| "not a palette object with a valid color".to_owned()),
            Err(err) if err.kind() == io::ErrorKind::NotFound => Ok((builtin(), Status::Defaults)),
            Err(err) => Err(err.to_string()),
        };

        let mut state = lock(&self.state);
        match outcome {
            Ok((roles, status)) => {
                if roles == state.roles && status == state.status {
                    return;
                }
                state.roles = roles;
                state.status = status;
                state.generation += 1;
                state.events |= EVENT_CHANGED;
            }
            Err(reason) => {
                crate::report(format_args!(
                    "theme {} unusable ({reason}); keeping the last good palette",
                    self.path.display()
                ));
                if state.status != Status::Malformed {
                    state.status = Status::Malformed;
                    state.generation += 1;
                }
                state.events |= EVENT_MALFORMED;
            }
        }
        drop(state);
        (self.wake)();
    }
}

/// A store plus the watcher that keeps it current. Dropping it stops and joins
/// the watcher thread.
pub struct ThemeService {
    store: Arc<ThemeStore>,
    _watcher: Watcher,
}

impl ThemeService {
    pub fn start(path: PathBuf, wake: Wake) -> io::Result<Self> {
        let store = ThemeStore::open(path, wake);
        let reloading = Arc::clone(&store);
        let watcher = Watcher::spawn(
            "theme",
            store.path().to_path_buf(),
            Arc::new(move || reloading.reload()),
        )?;
        Ok(ThemeService {
            store,
            _watcher: watcher,
        })
    }

    pub fn store(&self) -> &ThemeStore {
        &self.store
    }
}
