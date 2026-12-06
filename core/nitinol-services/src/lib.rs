//! Service modules of the nitinol Rust core.
//!
//! Each service (D-Bus clients, system state readers, ...) lives in its own
//! module here and runs on the tokio runtime owned by `nitinol-core`. Services
//! never talk to C++ directly: they publish snapshots that `nitinol-core`
//! exposes through the `cxx` bridge, and wake the C++ main loop through the
//! core's eventfd.
//!
//! A service only moves into a crate of its own when it pulls in a heavy
//! dependency (zbus, bluer, pipewire); everything else stays in this crate.
//!
//! No services exist yet.
