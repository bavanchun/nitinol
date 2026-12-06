//! Panic containment for bridge entry points.

use std::panic::{self, AssertUnwindSafe};

/// Runs `body`; if it panics, logs the panic and returns `on_panic()`.
///
/// `AssertUnwindSafe` is sound here: the shared state behind the entry points
/// is either atomics or a mutex that tolerates poisoning and is only ever
/// replaced whole, so a caught panic cannot expose a half-updated value.
pub(super) fn guard<T>(entry: &'static str, on_panic: impl FnOnce() -> T, body: impl FnOnce() -> T) -> T {
    match panic::catch_unwind(AssertUnwindSafe(body)) {
        Ok(value) => value,
        Err(payload) => {
            let message = payload
                .downcast_ref::<&str>()
                .copied()
                .or_else(|| payload.downcast_ref::<String>().map(String::as_str))
                .unwrap_or("<non-string panic payload>");
            crate::report(format_args!("panic in {entry}: {message}; returning the error value"));
            // Dropping the payload runs arbitrary Drop code that could panic
            // again, outside catch_unwind. Leak it: this path is a bug anyway.
            std::mem::forget(payload);
            on_panic()
        }
    }
}
