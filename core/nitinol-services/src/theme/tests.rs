use std::fs;
use std::path::Path;
use std::sync::Arc;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::thread;
use std::time::{Duration, Instant};

use tempfile::TempDir;

use super::*;

fn counting_wake() -> (Wake, Arc<AtomicUsize>) {
    let count = Arc::new(AtomicUsize::new(0));
    let wake_count = Arc::clone(&count);
    (
        Arc::new(move || {
            wake_count.fetch_add(1, Ordering::SeqCst);
        }),
        count,
    )
}

fn open(path: &Path) -> Arc<ThemeStore> {
    ThemeStore::open(path.to_path_buf(), counting_wake().0)
}

fn color(snapshot: &Snapshot, name: &str) -> Option<u32> {
    snapshot.roles.iter().find(|r| r.name == name).map(|r| r.argb)
}

/// What another process does: write a temp file beside the target and rename it over.
fn replace(path: &Path, content: &str) {
    let temp = path.with_extension("tmp");
    fs::write(&temp, content).unwrap();
    fs::rename(temp, path).unwrap();
}

fn wait_for(what: &str, mut done: impl FnMut() -> bool) {
    let deadline = Instant::now() + Duration::from_secs(5);
    while !done() {
        assert!(Instant::now() < deadline, "timed out waiting for {what}");
        thread::sleep(Duration::from_millis(10));
    }
}

const LIGHT: &str =
    r##"{"background": "#fef7ff", "on_background": "#1d1b20", "primary": "#6750a4", "custom_role": "#010203"}"##;

#[test]
fn parse_color_accepts_the_qml_forms_only() {
    assert_eq!(parse_color("#141313"), Some(0xff14_1313));
    assert_eq!(parse_color("#FFB4AB"), Some(0xffff_b4ab));
    assert_eq!(parse_color("#abc"), Some(0xffaa_bbcc));
    // Qt reads eight digits as #AARRGGBB.
    assert_eq!(parse_color("#80ff0000"), Some(0x80ff_0000));
    for bad in [
        "", "#", "141313", "#14131", "#1413133", "#gg0000", "#+12345", "red", "#141313 ", "##141313",
    ] {
        assert_eq!(parse_color(bad), None, "{bad:?}");
    }
}

#[test]
fn the_builtin_palette_matches_the_end4_defaults() {
    assert_eq!(DEFAULTS.len(), 69);
    let roles = builtin();
    let get = |name: &str| roles.iter().find(|r| r.name == name).map(|r| r.argb);
    assert_eq!(get("background"), Some(0xff14_1313));
    assert_eq!(get("on_primary_fixed_variant"), Some(0xff49_454b));
    assert_eq!(get("surface_container_lowest"), Some(0xff0f_0e0e));
    assert_eq!(get("term15"), Some(0xff22_1a1a));
    let mut names: Vec<_> = roles.iter().map(|r| r.name.as_str()).collect();
    names.sort_unstable();
    names.dedup();
    assert_eq!(names.len(), roles.len(), "duplicate role names");
    assert!(roles.iter().all(|r| valid_name(&r.name)));
}

#[test]
fn lightness_decides_dark_mode_like_qml() {
    assert!(lightness(0xff14_1313) < 0.5);
    assert!(lightness(0xfffe_f7ff) > 0.5);
    assert!((lightness(0xff00_0000)).abs() < f64::EPSILON);
    assert!((lightness(0xffff_ffff) - 1.0).abs() < f64::EPSILON);
}

#[test]
fn default_path_prefers_an_absolute_xdg_state_home() {
    let os = |s: &str| Some(OsString::from(s));
    assert_eq!(
        path_under(os("/xdg"), os("/home/someone")).unwrap(),
        Path::new("/xdg/quickshell/user/generated/colors.json")
    );
    assert_eq!(
        path_under(os("relative"), os("/home/someone")).unwrap(),
        Path::new("/home/someone/.local/state/quickshell/user/generated/colors.json")
    );
    assert_eq!(path_under(None, None), None);
    assert_eq!(path_under(None, os("relative")), None);
}

#[test]
fn missing_file_yields_the_builtin_palette_and_no_event() {
    let dir = TempDir::new().unwrap();
    let store = open(&dir.path().join("colors.json"));
    let snap = store.snapshot();
    assert_eq!(snap.status, Status::Defaults);
    assert_eq!(snap.generation, 1);
    assert!(snap.dark_mode);
    assert_eq!(snap.roles, builtin());
    assert_eq!(store.take_events(), 0);
}

#[test]
fn a_file_is_laid_over_the_builtin_palette() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("colors.json");
    fs::write(&path, LIGHT).unwrap();
    let store = open(&path);
    let snap = store.snapshot();
    assert_eq!(snap.status, Status::Loaded);
    assert!(!snap.dark_mode);
    assert_eq!(color(&snap, "background"), Some(0xfffe_f7ff));
    assert_eq!(color(&snap, "primary"), Some(0xff67_50a4));
    // Roles the file lacks keep their built-in value; unknown roles are added.
    assert_eq!(color(&snap, "error"), Some(0xffff_b4ab));
    assert_eq!(color(&snap, "custom_role"), Some(0xff01_0203));
    assert_eq!(snap.roles.len(), DEFAULTS.len() + 1);
    assert_eq!(store.take_events(), 0, "the first load is not an event");
}

#[test]
fn entries_that_are_not_colors_are_ignored() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("colors.json");
    fs::write(
        &path,
        r##"{"primary": "#112233", "error": 5, "on_error": "nope", "Bad-Name": "#ffffff", "": "#000000", "x": null, "y": ["#fff"]}"##,
    )
    .unwrap();
    let snap = open(&path).snapshot();
    assert_eq!(snap.status, Status::Loaded);
    assert_eq!(color(&snap, "primary"), Some(0xff11_2233));
    assert_eq!(color(&snap, "error"), Some(0xffff_b4ab));
    assert_eq!(color(&snap, "on_error"), Some(0xff69_0005));
    assert_eq!(snap.roles.len(), DEFAULTS.len());
}

#[test]
fn unusable_content_keeps_the_last_good_palette() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("colors.json");
    fs::write(&path, LIGHT).unwrap();
    let store = open(&path);
    let good = store.snapshot();

    for bad in [
        "{ broken",
        "",
        "[]",
        "\"text\"",
        "{}",
        r##"{"primary": "oops"}"##,
        "null",
    ] {
        fs::write(&path, bad).unwrap();
        store.reload();
        let snap = store.snapshot();
        assert_eq!(snap.status, Status::Malformed, "{bad:?}");
        assert_eq!(snap.roles, good.roles, "{bad:?}");
        assert_eq!(store.take_events(), EVENT_MALFORMED, "{bad:?}");
    }

    // The file is never rewritten by the reader.
    assert_eq!(fs::read_to_string(&path).unwrap(), "null");

    fs::write(&path, LIGHT).unwrap();
    store.reload();
    let snap = store.snapshot();
    assert_eq!(snap.status, Status::Loaded);
    assert_eq!(snap.roles, good.roles);
    assert_eq!(store.take_events(), EVENT_CHANGED);
}

#[test]
fn a_directory_oversized_file_or_fifo_in_the_way_is_malformed_not_a_hang() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("colors.json");
    fs::create_dir(&path).unwrap();
    assert_eq!(open(&path).snapshot().status, Status::Malformed);
    fs::remove_dir(&path).unwrap();

    fs::write(&path, vec![b' '; MAX_FILE_BYTES as usize + 1]).unwrap();
    assert_eq!(open(&path).snapshot().status, Status::Malformed);
    fs::remove_file(&path).unwrap();

    let fifo = std::ffi::CString::new(path.to_str().unwrap()).unwrap();
    // SAFETY: valid NUL-terminated path.
    assert_eq!(unsafe { libc::mkfifo(fifo.as_ptr(), 0o600) }, 0);
    assert_eq!(open(&path).snapshot().status, Status::Malformed);
}

#[test]
fn an_unchanged_file_is_not_an_event() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("colors.json");
    fs::write(&path, LIGHT).unwrap();
    let (wake, wakes) = counting_wake();
    let store = ThemeStore::open(path.clone(), wake);
    let generation = store.snapshot().generation;
    let after_open = wakes.load(Ordering::SeqCst);
    store.reload();
    store.reload();
    assert_eq!(store.snapshot().generation, generation);
    assert_eq!(store.take_events(), 0);
    assert_eq!(wakes.load(Ordering::SeqCst), after_open);
}

#[test]
fn the_watcher_follows_rename_and_in_place_writes_and_removal() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("colors.json");
    fs::write(&path, LIGHT).unwrap();
    let (wake, wakes) = counting_wake();
    let service = ThemeService::start(path.clone(), wake).unwrap();
    let store = service.store();
    assert!(!store.snapshot().dark_mode);

    // Rename replacement, repeatedly: a watch on the file itself would be gone after the first.
    for (round, (hex, dark)) in [("#101010", true), ("#f0f0f0", false), ("#202020", true)]
        .into_iter()
        .enumerate()
    {
        replace(&path, &format!(r##"{{"background": "{hex}"}}"##));
        wait_for("rename to be seen", || {
            store.snapshot().dark_mode == dark && wakes.load(Ordering::SeqCst) > round
        });
        assert_eq!(store.take_events(), EVENT_CHANGED);
    }

    fs::write(&path, r##"{"background": "#fafafa"}"##).unwrap();
    wait_for("in-place write", || !store.snapshot().dark_mode);

    fs::write(&path, "{ half").unwrap();
    wait_for("malformed status", || store.snapshot().status == Status::Malformed);
    assert!(!store.snapshot().dark_mode, "the last good palette stays");

    fs::remove_file(&path).unwrap();
    wait_for("removal", || store.snapshot().status == Status::Defaults);
    assert!(store.snapshot().dark_mode);
}

#[test]
fn the_watcher_waits_for_a_directory_that_does_not_exist_yet() {
    let dir = TempDir::new().unwrap();
    let nested = dir.path().join("user").join("generated");
    let path = nested.join("colors.json");
    let service = ThemeService::start(path.clone(), counting_wake().0).unwrap();
    assert_eq!(service.store().snapshot().status, Status::Defaults);

    fs::create_dir_all(&nested).unwrap();
    fs::write(&path, LIGHT).unwrap();
    wait_for("the new directory to be watched", || {
        service.store().snapshot().status == Status::Loaded
    });
}

#[test]
fn dropping_the_service_stops_the_watcher() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("colors.json");
    let (wake, wakes) = counting_wake();
    let service = ThemeService::start(path.clone(), wake).unwrap();
    drop(service);
    let before = wakes.load(Ordering::SeqCst);
    fs::write(&path, LIGHT).unwrap();
    thread::sleep(Duration::from_millis(200));
    assert_eq!(wakes.load(Ordering::SeqCst), before);
}
