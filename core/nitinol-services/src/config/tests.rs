use std::fs;
use std::os::unix::fs::{PermissionsExt, symlink};
use std::path::Path;
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::thread;
use std::time::{Duration, Instant};

use serde_json::{Value, json};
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

fn open(path: &Path) -> Arc<ConfigStore> {
    ConfigStore::open(path.to_path_buf(), counting_wake().0).expect("open")
}

fn defaults() -> Value {
    serde_json::from_str(DEFAULTS_JSON).expect("defaults parse")
}

fn read_json(path: &Path) -> Value {
    serde_json::from_slice(&fs::read(path).expect("read")).expect("file is valid JSON")
}

fn write_raw(path: &Path, text: &str) {
    file::atomic_write(path, text.as_bytes(), None).expect("write");
}

fn keys(value: &Value) -> Vec<&str> {
    value.as_object().expect("object").keys().map(String::as_str).collect()
}

fn wait_for(what: &str, mut done: impl FnMut() -> bool) {
    let deadline = Instant::now() + Duration::from_secs(5);
    while !done() {
        assert!(Instant::now() < deadline, "timed out waiting for {what}");
        thread::sleep(Duration::from_millis(10));
    }
}

#[test]
fn embedded_defaults_cover_the_keys_the_bar_owns() {
    let defaults = defaults();
    for key in OWNED_KEYS {
        let found = key.split('.').try_fold(&defaults, |node, part| node.get(part));
        assert!(found.is_some(), "defaults lack {key}");
    }
}

#[test]
fn missing_file_yields_defaults_and_no_event() {
    let dir = TempDir::new().unwrap();
    let store = open(&dir.path().join("config.json"));
    let snap = store.snapshot();
    assert_eq!(snap.status, Status::Defaults);
    assert_eq!(snap.generation, 1);
    assert_eq!(serde_json::from_str::<Value>(&snap.json).unwrap(), defaults());
    assert_eq!(store.take_events(), 0);
}

#[test]
fn round_trip_on_the_generated_default_file_changes_only_the_owned_key() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    fs::write(&path, serde_json::to_string_pretty(&defaults()).unwrap()).unwrap();
    let store = open(&path);
    assert_eq!(store.snapshot().status, Status::Loaded);

    store.set("tray.pinnedItems", r#"["nm-applet","blueman"]"#).unwrap();

    let mut expected = defaults();
    expected["tray"]["pinnedItems"] = json!(["nm-applet", "blueman"]);
    assert_eq!(read_json(&path), expected);
    assert_eq!(serde_json::from_str::<Value>(&store.snapshot().json).unwrap(), expected);
    assert_eq!(store.take_events(), EVENT_CHANGED);
}

#[test]
fn unknown_keys_and_key_order_survive_a_write() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    write_raw(
        &path,
        r#"{"zeta":1,"custom":{"x":[1,2,{"y":null}]},"tray":{"pinnedItems":[],"future":true,"a":1},"alpha":null,"osk":{"layout":"us"}}"#,
    );
    let store = open(&path);

    store.set("tray.pinnedItems", r#"["one"]"#).unwrap();
    store.set("osk.layout", r#""de""#).unwrap();

    let doc = read_json(&path);
    assert_eq!(keys(&doc), ["zeta", "custom", "tray", "alpha", "osk"]);
    assert_eq!(keys(&doc["tray"]), ["pinnedItems", "future", "a"]);
    assert_eq!(doc["custom"], json!({"x": [1, 2, {"y": null}]}));
    assert_eq!(doc["tray"]["pinnedItems"], json!(["one"]));
    assert_eq!(doc["tray"]["future"], json!(true));
    assert_eq!(doc["osk"]["layout"], json!("de"));
    // Unknown keys are part of what readers see, too.
    let effective: Value = serde_json::from_str(&store.snapshot().json).unwrap();
    assert_eq!(effective["custom"], doc["custom"]);
    assert_eq!(effective["bar"], defaults()["bar"]);
}

#[test]
fn file_values_override_defaults_and_arrays_are_replaced_not_merged() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    write_raw(&path, r#"{"bar":{"bottom":true},"tray":{"pinnedItems":["x"]}}"#);
    let effective: Value = serde_json::from_str(&open(&path).snapshot().json).unwrap();
    assert_eq!(effective["bar"]["bottom"], json!(true));
    assert_eq!(effective["bar"]["vertical"], defaults()["bar"]["vertical"]);
    assert_eq!(effective["tray"]["pinnedItems"], json!(["x"]));
}

#[test]
fn only_owned_keys_with_valid_json_are_written() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    write_raw(&path, r#"{"bar":{"bottom":false}}"#);
    let before = fs::read(&path).unwrap();
    let store = open(&path);

    assert!(matches!(store.set("bar.bottom", "true"), Err(SetError::NotOwned)));
    assert!(matches!(store.set("tray", "{}"), Err(SetError::NotOwned)));
    assert!(matches!(
        store.set("tray.pinnedItems", "[unterminated"),
        Err(SetError::InvalidValue)
    ));
    assert_eq!(fs::read(&path).unwrap(), before);
}

#[test]
fn writing_to_a_missing_file_creates_it_private_with_only_the_owned_key() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    let store = open(&path);
    store.set("osk.layout", r#""fr""#).unwrap();
    assert_eq!(read_json(&path), json!({"osk": {"layout": "fr"}}));
    assert_eq!(fs::metadata(&path).unwrap().permissions().mode() & 0o777, 0o600);
}

#[test]
fn an_unchanged_value_is_not_rewritten() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    write_raw(&path, r#"{"tray":{"pinnedItems":["a"]}}"#);
    let store = open(&path);
    let id = file::current_id(&path).unwrap();
    store.set("tray.pinnedItems", r#"["a"]"#).unwrap();
    assert_eq!(file::current_id(&path).unwrap(), id);
}

#[test]
fn permissions_of_an_existing_file_are_kept() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    write_raw(&path, "{}");
    fs::set_permissions(&path, fs::Permissions::from_mode(0o640)).unwrap();
    open(&path).set("osk.layout", r#""us""#).unwrap();
    assert_eq!(fs::metadata(&path).unwrap().permissions().mode() & 0o777, 0o640);
}

#[test]
fn a_symlinked_config_stays_a_symlink() {
    let dir = TempDir::new().unwrap();
    let target = dir.path().join("dotfiles-config.json");
    let link = dir.path().join("config.json");
    write_raw(&target, r#"{"keep":1}"#);
    symlink(&target, &link).unwrap();

    open(&link).set("osk.layout", r#""us""#).unwrap();

    assert!(fs::symlink_metadata(&link).unwrap().file_type().is_symlink());
    assert_eq!(read_json(&target), json!({"keep": 1, "osk": {"layout": "us"}}));
}

#[test]
fn malformed_file_keeps_the_last_good_config_and_is_never_overwritten() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    write_raw(&path, r#"{"bar":{"bottom":true}}"#);
    let store = open(&path);
    let good = store.snapshot();
    assert_eq!(good.status, Status::Loaded);

    for broken in ["{ \"bar\": ", "[1, 2]", "", "\u{0}\u{1}garbage"] {
        write_raw(&path, broken);
        store.reload();
        let snap = store.snapshot();
        assert_eq!(snap.status, Status::Malformed, "for {broken:?}");
        assert_eq!(snap.json, good.json, "last good config kept for {broken:?}");
        assert_ne!(store.take_events() & EVENT_MALFORMED, 0);

        assert!(matches!(
            store.set("tray.pinnedItems", "[]"),
            Err(SetError::FileMalformed)
        ));
        assert_eq!(fs::read(&path).unwrap(), broken.as_bytes(), "user file untouched");
    }

    write_raw(&path, r#"{"bar":{"bottom":true}}"#);
    store.reload();
    assert_eq!(store.snapshot().status, Status::Loaded);
    assert_ne!(store.take_events() & EVENT_CHANGED, 0);
}

#[test]
fn malformed_at_startup_serves_the_defaults_without_crashing() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    write_raw(&path, "{nope");
    let snap = open(&path).snapshot();
    assert_eq!(snap.status, Status::Malformed);
    assert_eq!(serde_json::from_str::<Value>(&snap.json).unwrap(), defaults());
}

#[test]
fn a_file_larger_than_the_limit_is_malformed_not_loaded() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    let filler = " ".repeat(17 * 1024 * 1024);
    write_raw(&path, &format!("{{}}{filler}"));
    assert_eq!(open(&path).snapshot().status, Status::Malformed);
}

/// What `qs` does after a settings change: rewrite the whole file.
fn qs_rewrite(path: &Path, mutate: impl FnOnce(&mut Map<String, Value>)) {
    let mut doc = match file::read(path) {
        Ok(contents) => parse_object(&contents.bytes).expect("qs reads a valid file"),
        Err(_) => Map::new(),
    };
    mutate(&mut doc);
    let mut bytes = serde_json::to_vec_pretty(&Value::Object(doc)).unwrap();
    bytes.push(b'\n');
    file::atomic_write(path, &bytes, None).unwrap();
}

#[test]
fn a_write_by_qs_between_our_read_and_rename_is_not_lost() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    write_raw(&path, r#"{"bar":{"bottom":false}}"#);
    let store = open(&path);

    let qs_path = path.clone();
    let mut injected = false;
    *lock(&store.before_commit) = Some(Box::new(move || {
        if !injected {
            injected = true;
            qs_rewrite(&qs_path, |doc| {
                doc.insert("qsKey".into(), json!("from qs"));
                doc.insert("bar".into(), json!({"bottom": true}));
            });
        }
    }));

    store.set("tray.pinnedItems", r#"["mine"]"#).unwrap();

    let doc = read_json(&path);
    assert_eq!(doc["qsKey"], json!("from qs"));
    assert_eq!(doc["bar"]["bottom"], json!(true));
    assert_eq!(doc["tray"]["pinnedItems"], json!(["mine"]));
}

#[test]
fn persistent_interference_gives_up_without_writing() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    write_raw(&path, "{}");
    let store = open(&path);
    let qs_path = path.clone();
    let mut n = 0;
    *lock(&store.before_commit) = Some(Box::new(move || {
        n += 1;
        qs_rewrite(&qs_path, |doc| {
            doc.insert("n".into(), json!(n));
        });
    }));
    assert!(matches!(store.set("osk.layout", r#""us""#), Err(SetError::Contended)));
    assert!(read_json(&path).get("osk").is_none());
}

#[test]
fn concurrent_qs_rewrites_never_tear_the_file_or_drop_foreign_keys() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    fs::write(&path, serde_json::to_string_pretty(&defaults()).unwrap()).unwrap();
    let store = open(&path);
    let running = Arc::new(AtomicBool::new(true));

    let qs = {
        let (path, running) = (path.clone(), Arc::clone(&running));
        thread::spawn(move || {
            let mut counter = 0u64;
            while running.load(Ordering::SeqCst) {
                counter += 1;
                qs_rewrite(&path, |doc| {
                    doc.insert("qsCounter".into(), json!(counter));
                });
                thread::sleep(Duration::from_millis(1));
            }
        })
    };
    let reader = {
        let (path, running) = (path.clone(), Arc::clone(&running));
        thread::spawn(move || {
            let mut reads = 0;
            while running.load(Ordering::SeqCst) {
                // A torn file would make this fail (rename is atomic).
                assert!(parse_object(&fs::read(&path).unwrap()).is_some());
                reads += 1;
            }
            reads
        })
    };

    for i in 0..40 {
        match store.set("tray.pinnedItems", &format!(r#"["item-{i}"]"#)) {
            Ok(()) | Err(SetError::Contended) => {}
            Err(err) => panic!("unexpected write failure: {err}"),
        }
        thread::sleep(Duration::from_millis(2));
    }
    running.store(false, Ordering::SeqCst);
    qs.join().unwrap();
    assert!(reader.join().unwrap() > 0);

    store.set("tray.pinnedItems", r#"["final"]"#).unwrap();
    let doc = read_json(&path);
    assert_eq!(doc["tray"]["pinnedItems"], json!(["final"]));
    assert!(doc["qsCounter"].as_u64().unwrap() > 0);
    assert_eq!(doc["bar"], defaults()["bar"]);
}

#[test]
fn the_watcher_follows_rename_in_place_delete_and_malformed_writes() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    write_raw(&path, r#"{"bar":{"bottom":false}}"#);
    let (wake, wakes) = counting_wake();
    let service = ConfigService::start(path.clone(), wake).unwrap();
    let store = service.store();
    let bottom = || serde_json::from_str::<Value>(&store.snapshot().json).unwrap()["bar"]["bottom"].clone();
    assert_eq!(bottom(), json!(false));

    // Replacement by rename, repeatedly: a watch on the file itself would be gone after the first.
    for (round, want) in [true, false, true].into_iter().enumerate() {
        qs_rewrite(&path, |doc| {
            doc.insert("bar".into(), json!({"bottom": want}));
        });
        // The wake follows the state update, so wait for both. A wake is only
        // sent when no event is pending, so the consumer takes the events.
        wait_for("rename to be seen", || {
            bottom() == json!(want) && wakes.load(Ordering::SeqCst) > round
        });
        assert_eq!(store.take_events(), EVENT_CHANGED);
    }

    // In-place rewrite.
    fs::write(&path, r#"{"bar":{"bottom":false}}"#).unwrap();
    wait_for("in-place write to be seen", || bottom() == json!(false));

    // Malformed content keeps the last good one.
    fs::write(&path, "{ broken").unwrap();
    wait_for("malformed status", || store.snapshot().status == Status::Malformed);
    assert_eq!(bottom(), json!(false));
    assert_ne!(store.take_events() & EVENT_MALFORMED, 0);

    // Deleted: back to the defaults.
    fs::remove_file(&path).unwrap();
    wait_for("delete to be seen", || store.snapshot().status == Status::Defaults);

    // Our own write is observed too and does not break the watch.
    store.set("osk.layout", r#""us""#).unwrap();
    qs_rewrite(&path, |doc| {
        doc.insert("late".into(), json!(1));
    });
    wait_for("late key", || store.snapshot().json.contains("\"late\""));

    let started = Instant::now();
    drop(service);
    assert!(
        started.elapsed() < Duration::from_secs(2),
        "drop joins the watcher promptly"
    );
}

#[test]
fn the_watcher_waits_for_a_directory_that_does_not_exist_yet() {
    let dir = TempDir::new().unwrap();
    let nested = dir.path().join("illogical-impulse");
    let path = nested.join("config.json");
    let service = ConfigService::start(path.clone(), counting_wake().0).unwrap();
    assert_eq!(service.store().snapshot().status, Status::Defaults);

    fs::create_dir(&nested).unwrap();
    write_raw(&path, r#"{"bar":{"bottom":true}}"#);
    wait_for("the new directory to be watched", || {
        service.store().snapshot().status == Status::Loaded
    });
}

#[test]
fn default_path_prefers_xdg_and_ignores_relative_values() {
    // Environment is process-global: this test is the only one reading it.
    // SAFETY: no other test thread touches these variables.
    unsafe {
        std::env::set_var("XDG_CONFIG_HOME", "/xdg");
        std::env::set_var("HOME", "/home/someone");
    }
    assert_eq!(default_path().unwrap(), Path::new("/xdg/illogical-impulse/config.json"));
    unsafe { std::env::set_var("XDG_CONFIG_HOME", "relative") };
    assert_eq!(
        default_path().unwrap(),
        Path::new("/home/someone/.config/illogical-impulse/config.json")
    );
}

#[test]
fn untouched_numbers_keep_digits_with_exponent_normalization() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    let numbers = r#"[1,-42,184467440737095516160000,1e2,0.1,1.0,1.2345678901234567]"#;
    fs::write(&path, format!(r#"{{"numbers":{numbers},"name":"é"}}"#)).unwrap();
    open(&path).set("osk.layout", r#""us""#).unwrap();
    let output = fs::read_to_string(path).unwrap();
    let parsed: Value = serde_json::from_str(&output).unwrap();
    assert_eq!(parsed["numbers"].to_string(), numbers.replace("1e2", "1e+2"));
    for literal in ["184467440737095516160000", "1e+2", "0.1", "1.0", "1.2345678901234567"] {
        assert!(output.contains(literal));
    }
    assert_eq!(parsed["name"], "é");
}

#[test]
fn missing_parent_is_created_privately_on_first_write() {
    let dir = TempDir::new().unwrap();
    let parent = dir.path().join("new");
    let path = parent.join("config.json");
    open(&path).set("osk.layout", r#""us""#).unwrap();
    assert_eq!(fs::metadata(parent).unwrap().permissions().mode() & 0o777, 0o700);
    assert_eq!(read_json(&path)["osk"]["layout"], "us");
}

#[test]
fn scalar_ancestor_is_not_overwritten() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    let original = r#"{"tray":"keep"}"#;
    fs::write(&path, original).unwrap();
    assert!(matches!(
        open(&path).set("tray.pinnedItems", "[]"),
        Err(SetError::FileMalformed)
    ));
    assert_eq!(fs::read_to_string(path).unwrap(), original);
}

#[test]
fn repeated_changes_wake_even_when_events_remain_pending() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    let (wake, wakes) = counting_wake();
    let store = ConfigStore::open(path.clone(), wake).unwrap();
    fs::write(&path, r#"{"n":1}"#).unwrap();
    store.reload();
    fs::write(&path, r#"{"n":2}"#).unwrap();
    store.reload();
    assert_eq!(wakes.load(Ordering::SeqCst), 2);
    assert_eq!(store.take_events(), EVENT_CHANGED);
}

#[test]
fn symlink_target_replacements_are_watched() {
    let dir = TempDir::new().unwrap();
    let target_dir = dir.path().join("target");
    fs::create_dir(&target_dir).unwrap();
    let target = target_dir.join("other.json");
    let link = dir.path().join("config.json");
    fs::write(&target, "{}").unwrap();
    symlink(&target, &link).unwrap();
    let service = ConfigService::start(link, counting_wake().0).unwrap();
    qs_rewrite(&target, |doc| {
        doc.insert("external".into(), json!(true));
    });
    wait_for("symlink target rewrite", || {
        service.store().snapshot().json.contains("\"external\":true")
    });
    fs::remove_file(&target).unwrap();
    wait_for("symlink target removal", || {
        service.store().snapshot().status == Status::Defaults
    });
    fs::write(&target, r#"{"restored":true}"#).unwrap();
    wait_for("symlink target recreation", || {
        service.store().snapshot().json.contains("\"restored\":true")
    });
}

#[test]
fn fifo_is_rejected_without_blocking() {
    use std::ffi::CString;
    use std::os::unix::ffi::OsStrExt;
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    let name = CString::new(path.as_os_str().as_bytes()).unwrap();
    assert_eq!(unsafe { libc::mkfifo(name.as_ptr(), 0o600) }, 0);
    assert_eq!(open(&path).snapshot().status, Status::Malformed);
}

#[test]
fn concurrent_reloads_cannot_publish_an_older_snapshot_last() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    fs::write(&path, r#"{"version":1}"#).unwrap();
    let store = open(&path);
    let (read_tx, read_rx) = std::sync::mpsc::channel();
    let (resume_tx, resume_rx) = std::sync::mpsc::channel();
    let mut first_read = true;
    *lock(&store.before_publish) = Some(Box::new(move || {
        if first_read {
            first_read = false;
            read_tx.send(()).unwrap();
            resume_rx.recv().unwrap();
        }
    }));
    let first_store = Arc::clone(&store);
    let first = thread::spawn(move || first_store.reload());
    read_rx.recv().unwrap();
    fs::write(&path, r#"{"version":2}"#).unwrap();
    let second_store = Arc::clone(&store);
    let second = thread::spawn(move || second_store.reload());
    resume_tx.send(()).unwrap();
    first.join().unwrap();
    second.join().unwrap();
    assert_eq!(
        serde_json::from_str::<Value>(&store.snapshot().json).unwrap()["version"],
        2
    );
}

#[test]
fn reserved_number_marker_is_never_mistaken_for_user_data() {
    let dir = TempDir::new().unwrap();
    let path = dir.path().join("config.json");
    let original = r#"{"other":{"$serde_json::private::Number":"123"}}"#;
    fs::write(&path, original).unwrap();
    let store = open(&path);
    assert_eq!(store.snapshot().status, Status::Malformed);
    assert!(matches!(
        store.set("osk.layout", r#""us""#),
        Err(SetError::FileMalformed)
    ));
    assert_eq!(fs::read_to_string(path).unwrap(), original);
}
