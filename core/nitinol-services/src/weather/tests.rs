use std::collections::VecDeque;
use std::fs;
use std::io::{Read, Write};
use std::net::TcpListener;
use std::path::Path;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::thread;
use std::time::{Duration, Instant};

use serde_json::json;
use tempfile::TempDir;
use tokio::io::{AsyncReadExt, AsyncWriteExt, duplex};

use super::http::{exchange, parse_response};
use super::*;

const J1: &str = r#"{
  "current_condition": [{
    "FeelsLikeC": "26", "FeelsLikeF": "79", "humidity": "78",
    "precipInches": "0.0", "precipMM": "0.1", "pressure": "1012", "pressureInches": "30",
    "temp_C": "24", "temp_F": "75", "uvIndex": "5", "visibility": "10", "visibilityMiles": "6",
    "weatherCode": "116", "winddir16Point": "NE", "windspeedKmph": "11", "windspeedMiles": "7"
  }],
  "nearest_area": [{"areaName": [{"value": "Testville"}]}],
  "weather": [{"astronomy": [{"sunrise": "06:02 AM", "sunset": "05:31 PM"}]}]
}"#;

fn request(path: &str) -> Request {
    Request {
        host: ENDPOINT_HOST.to_owned(),
        path: path.to_owned(),
    }
}

// ---- settings and policy ------------------------------------------------------------------------------------------

fn embedded_defaults() -> Value {
    serde_json::from_str(include_str!("../../../../reference/end4/defaults/config.json")).unwrap()
}

#[test]
fn weather_is_off_by_default_like_end4() {
    let settings = Settings::from_config(&embedded_defaults());
    assert!(!settings.enable);
    assert_eq!(settings.city, "");
    assert!(!settings.use_uscs);
    assert_eq!(settings.interval_minutes, 10);
    // Nothing in the config at all, or keys of the wrong type, also mean off.
    assert!(!Settings::from_config(&json!({})).enable);
    assert!(!Settings::from_config(&json!({"bar": {"weather": {"enable": "yes"}}})).enable);
}

#[test]
fn settings_are_read_from_the_bar_weather_keys() {
    let config =
        json!({"bar": {"weather": {"enable": true, "city": "  New   York ", "useUSCS": true, "fetchInterval": 15}}});
    let settings = Settings::from_config(&config);
    assert!(settings.enable && settings.use_uscs);
    assert_eq!(settings.city, "  New   York ");
    assert_eq!(settings.interval_minutes, 15);
}

#[test]
fn the_interval_is_clamped_and_bad_values_fall_back() {
    let minutes =
        |value: Value| Settings::from_config(&json!({"bar": {"weather": {"fetchInterval": value}}})).interval_minutes;
    assert_eq!(minutes(json!(0)), 1);
    assert_eq!(minutes(json!(-5)), 1);
    assert_eq!(minutes(json!(0.2)), 1);
    assert_eq!(minutes(json!(2.5)), 3);
    assert_eq!(minutes(json!(1e9)), 24 * 60);
    assert_eq!(minutes(json!("soon")), 10);
    assert_eq!(minutes(json!(null)), 10);
}

#[test]
fn the_policy_follows_the_http_client_rules() {
    let hosts = |list: &[&str], offline| Policy::new(list.iter().map(|s| (*s).to_owned()), offline);
    assert!(!Policy::default().permits("wttr.in"), "the empty list allows nothing");
    assert!(hosts(&["wttr.in"], false).permits("wttr.in"));
    assert!(hosts(&["WTTR.IN."], false).permits("wttr.in"));
    assert!(hosts(&["wttr.in"], false).permits("Wttr.In."));
    assert!(!hosts(&["wttr.in"], true).permits("wttr.in"), "offline mode wins");
    assert!(!hosts(&["example.com"], false).permits("wttr.in"));
    assert!(!hosts(&["evilwttr.in", "wttr.in.evil.example"], false).permits("wttr.in"));
    // Entries that are not a bare host name are skipped.
    for bad in ["https://wttr.in", "wttr.in/path", "wttr.in:443", "wttr .in", "", "."] {
        assert!(!hosts(&[bad], false).permits("wttr.in"), "{bad:?}");
    }
    assert!(hosts(&["https://wttr.in", "wttr.in"], false).permits("wttr.in"));
}

// ---- request building -------------------------------------------------------------------------------------------

#[test]
fn the_city_is_formatted_like_end4_and_cannot_change_the_url() {
    assert_eq!(request_path(""), "/?format=j1");
    assert_eq!(request_path("London"), "/London?format=j1");
    assert_eq!(request_path("  New   York  "), "/New+York?format=j1");
    assert_eq!(request_path("Paris,France"), "/Paris,France?format=j1");
    assert_eq!(request_path("São Paulo"), "/S%C3%A3o+Paulo?format=j1");
    let nasty = request_path("a/b?x=1#frag%20\r\nHost: evil");
    assert_eq!(nasty.matches('?').count(), 1);
    assert_eq!(nasty.matches('/').count(), 1);
    assert!(nasty.bytes().all(|b| b.is_ascii_graphic()));
    assert!(nasty.ends_with("?format=j1"));
    assert!(request_path(&"x".repeat(5000)).len() < 300);
}

// ---- data -----------------------------------------------------------------------------------------------------------

#[test]
fn metric_and_us_fields_match_weather_qml() {
    let observation = model::parse_observation(J1.as_bytes()).unwrap();
    let metric = observation.refine(false);
    assert_eq!(metric.temp, "24°C");
    assert_eq!(metric.temp_feels_like, "26°C");
    assert_eq!(metric.wind, "11 km/h");
    assert_eq!(metric.precip, "0.1 mm");
    assert_eq!(metric.visib, "10 km");
    assert_eq!(metric.press, "1012 hPa");
    assert_eq!(metric.humidity, "78%");
    assert_eq!(metric.uv, "5");
    assert_eq!(metric.wind_dir, "NE");
    assert_eq!(metric.w_code, "116");
    assert_eq!(metric.city, "Testville");
    assert_eq!(
        (metric.sunrise.as_str(), metric.sunset.as_str()),
        ("06:02 AM", "05:31 PM")
    );

    // Weather.qml labels miles of visibility "m" and inches of mercury "psi".
    let us = observation.refine(true);
    assert_eq!(us.temp, "75°F");
    assert_eq!(us.temp_feels_like, "79°F");
    assert_eq!(us.wind, "7 mph");
    assert_eq!(us.precip, "0.0 in");
    assert_eq!(us.visib, "6 m");
    assert_eq!(us.press, "30 psi");
}

#[test]
fn missing_fields_take_the_weather_qml_fallbacks() {
    let observation =
        model::parse_observation(br#"{"current_condition": [{"uvIndex": 0, "weatherCode": ""}]}"#).unwrap();
    let data = observation.refine(false);
    assert_eq!(data.uv, "0");
    assert_eq!(data.humidity, "0%");
    assert_eq!(data.sunrise, "0.0");
    assert_eq!(data.sunset, "0.0");
    assert_eq!(data.wind_dir, "N");
    assert_eq!(data.w_code, "113");
    assert_eq!(data.city, "City");
    assert_eq!(data.temp, "0°C");
    assert_eq!(data.wind, "0 km/h");
}

#[test]
fn numbers_are_shown_as_written_and_long_text_is_cut() {
    let long = "x".repeat(500);
    let doc = format!(
        r#"{{"current_condition": [{{"temp_C": 24, "humidity": 7.50}}], "nearest_area": [{{"areaName": [{{"value": "{long}"}}]}}]}}"#
    );
    let data = model::parse_observation(doc.as_bytes()).unwrap().refine(false);
    assert_eq!(data.temp, "24°C");
    assert_eq!(data.humidity, "7.50%");
    assert_eq!(data.city.chars().count(), 64);
}

#[test]
fn an_answer_that_is_not_weather_is_an_error() {
    for body in [
        "",
        "Unknown location; please try ~51.5,-0.12",
        "[]",
        "{}",
        r#"{"current_condition": []}"#,
        r#"{"current_condition": [5]}"#,
    ] {
        assert!(model::parse_observation(body.as_bytes()).is_err(), "{body:?}");
    }
}

// ---- the HTTP exchange --------------------------------------------------------------------------------------------

fn rt() -> tokio::runtime::Runtime {
    tokio::runtime::Builder::new_current_thread()
        .enable_all()
        .build()
        .unwrap()
}

/// Runs `exchange` against a fake server that reads the request and answers `reply`.
fn exchange_with(reply: Vec<u8>, path: &str) -> (Result<Vec<u8>, FetchError>, String) {
    rt().block_on(async {
        let (client, mut server) = duplex(64 * 1024);
        let serve = tokio::spawn(async move {
            let mut seen = Vec::new();
            let mut buf = [0u8; 1024];
            while !seen.windows(4).any(|w| w == b"\r\n\r\n") {
                let n = server.read(&mut buf).await.unwrap();
                assert_ne!(n, 0, "client closed before finishing the request");
                seen.extend_from_slice(&buf[..n]);
            }
            server.write_all(&reply).await.unwrap();
            server.shutdown().await.unwrap();
            String::from_utf8(seen).unwrap()
        });
        let result = exchange(client, &request(path)).await;
        (result, serve.await.unwrap())
    })
}

fn http(status: &str, headers: &str, body: &str) -> Vec<u8> {
    format!("HTTP/1.0 {status}\r\n{headers}\r\n{body}").into_bytes()
}

#[test]
fn the_request_is_a_plain_get_for_the_endpoint() {
    let (result, seen) = exchange_with(http("200 OK", "Content-Length: 2\r\n", "{}"), "/Rome?format=j1");
    assert_eq!(result.unwrap(), b"{}");
    assert!(
        seen.starts_with("GET /Rome?format=j1 HTTP/1.0\r\nHost: wttr.in\r\n"),
        "{seen}"
    );
    assert!(seen.contains("Connection: close\r\n"));
    assert!(!seen.to_ascii_lowercase().contains("cookie") && !seen.to_ascii_lowercase().contains("authorization"));
}

#[test]
fn bodies_are_read_by_length_by_chunks_or_to_the_end() {
    let (by_length, _) = exchange_with(http("200 OK", "Content-Length: 5\r\n", "helloEXTRA"), "/x");
    assert_eq!(by_length.unwrap(), b"hello");
    let (to_end, _) = exchange_with(http("200 OK", "", "all of it"), "/x");
    assert_eq!(to_end.unwrap(), b"all of it");
    let (chunked, _) = exchange_with(
        http(
            "200 OK",
            "Transfer-Encoding: chunked\r\n",
            "5\r\nhello\r\n6;ext=1\r\n world\r\n0\r\n\r\n",
        ),
        "/x",
    );
    assert_eq!(chunked.unwrap(), b"hello world");
}

#[test]
fn failures_are_reported_not_followed_or_accepted() {
    let (redirect, _) = exchange_with(http("301 Moved", "Location: http://elsewhere.example/\r\n", ""), "/x");
    assert!(matches!(redirect, Err(FetchError::Redirect(301))));
    let (missing, _) = exchange_with(http("404 Not Found", "", "no"), "/x");
    assert!(matches!(missing, Err(FetchError::Status(404))));
    let (limited, _) = exchange_with(http("429 Too Many Requests", "", ""), "/x");
    assert!(matches!(limited, Err(FetchError::Status(429))));
    let (short, _) = exchange_with(http("200 OK", "Content-Length: 50\r\n", "short"), "/x");
    assert!(matches!(short, Err(FetchError::Protocol(_))));
    let (cut, _) = exchange_with(http("200 OK", "Transfer-Encoding: chunked\r\n", "5\r\nhel"), "/x");
    assert!(matches!(cut, Err(FetchError::Protocol(_))));
    let (junk, _) = exchange_with(b"not http at all".to_vec(), "/x");
    assert!(matches!(junk, Err(FetchError::Protocol(_))));
    let (compressed, _) = exchange_with(http("200 OK", "Content-Encoding: gzip\r\n", "zz"), "/x");
    assert!(matches!(compressed, Err(FetchError::Protocol(_))));
    let (huge, _) = exchange_with(http("200 OK", "", &"x".repeat(300 * 1024)), "/x");
    assert!(matches!(huge, Err(FetchError::TooLarge)));
    assert!(parse_response(b"HTTP/1.1 200 OK\r\n").is_err());
}

#[test]
fn a_path_that_could_inject_headers_is_refused_before_sending() {
    for path in ["/x\r\nHost: evil", "/x y", "x", "", "/é"] {
        let result = rt().block_on(async {
            let (client, _server) = duplex(1024);
            exchange(client, &request(path)).await
        });
        assert!(matches!(result, Err(FetchError::BadRequest)), "{path:?}");
    }
}

#[test]
fn only_the_endpoint_host_reaches_the_network() {
    for host in ["example.com", "wttr.in.evil.example", "127.0.0.1", "WTTR.IN", ""] {
        let result = rt().block_on(async {
            https_fetch()(Request {
                host: host.to_owned(),
                path: "/".to_owned(),
            })
            .await
        });
        assert!(matches!(result, Err(FetchError::HostNotAllowed(_))), "{host:?}");
    }
}

/// A fake HTTP server on a loopback socket (plain TCP, one connection).
fn serve_once(reply: Vec<u8>, linger: Duration) -> (u16, thread::JoinHandle<String>) {
    let listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let port = listener.local_addr().unwrap().port();
    let handle = thread::spawn(move || {
        let (mut conn, _) = listener.accept().unwrap();
        let mut seen = Vec::new();
        let mut buf = [0u8; 1024];
        while !seen.windows(4).any(|w| w == b"\r\n\r\n") {
            let n = conn.read(&mut buf).unwrap();
            if n == 0 {
                break;
            }
            seen.extend_from_slice(&buf[..n]);
        }
        let _ = conn.write_all(&reply);
        thread::sleep(linger);
        String::from_utf8_lossy(&seen).into_owned()
    });
    (port, handle)
}

#[test]
fn the_exchange_works_over_a_real_socket_and_times_out_on_a_silent_server() {
    let (port, server) = serve_once(http("200 OK", "Content-Length: 2\r\n", "ok"), Duration::ZERO);
    let body = rt().block_on(async {
        let stream = tokio::net::TcpStream::connect(("127.0.0.1", port)).await.unwrap();
        exchange(stream, &request("/x")).await
    });
    assert_eq!(body.unwrap(), b"ok");
    assert!(server.join().unwrap().starts_with("GET /x HTTP/1.0"));

    // A server that accepts and then says nothing: the caller's timeout fires.
    let (port, server) = serve_once(Vec::new(), Duration::from_millis(600));
    let started = Instant::now();
    let timed_out = rt().block_on(async {
        let stream = tokio::net::TcpStream::connect(("127.0.0.1", port)).await.unwrap();
        tokio::time::timeout(Duration::from_millis(150), exchange(stream, &request("/x"))).await
    });
    assert!(timed_out.is_err());
    assert!(started.elapsed() < Duration::from_millis(500));
    server.join().unwrap();
}

// ---- the service --------------------------------------------------------------------------------------------------

struct Fixture {
    _dir: TempDir,
    config: Arc<ConfigStore>,
    path: std::path::PathBuf,
}

fn write_config(path: &Path, weather: &Value) {
    fs::write(path, json!({"bar": {"weather": weather}}).to_string()).unwrap();
}

impl Fixture {
    fn new(weather: &Value) -> Self {
        let dir = TempDir::new().unwrap();
        let path = dir.path().join("config.json");
        write_config(&path, weather);
        let config = ConfigStore::open(path.clone(), Arc::new(|| {})).unwrap();
        Fixture {
            _dir: dir,
            config,
            path,
        }
    }

    fn set(&self, weather: &Value) {
        write_config(&self.path, weather);
        self.config.reload();
    }
}

type Reply = Result<Vec<u8>, String>;

#[derive(Clone, Default)]
struct Fake {
    calls: Arc<Mutex<Vec<(String, Instant)>>>,
    replies: Arc<Mutex<VecDeque<Reply>>>,
    /// When set, a request never completes.
    hang: Arc<AtomicBool>,
}

impl Fake {
    fn reply(&self, body: &str) {
        lock(&self.replies).push_back(Ok(body.as_bytes().to_vec()));
    }

    fn fail(&self) {
        lock(&self.replies).push_back(Err("unreachable".to_owned()));
    }

    fn count(&self) -> usize {
        lock(&self.calls).len()
    }

    fn paths(&self) -> Vec<String> {
        lock(&self.calls).iter().map(|(p, _)| p.clone()).collect()
    }

    fn fetch(&self) -> Fetch {
        let fake = self.clone();
        Arc::new(move |request: Request| {
            let fake = fake.clone();
            Box::pin(async move {
                assert_eq!(request.host, ENDPOINT_HOST);
                lock(&fake.calls).push((request.path, Instant::now()));
                if fake.hang.load(Ordering::SeqCst) {
                    std::future::pending::<()>().await;
                }
                // The last reply repeats once the queue is down to one.
                let mut replies = lock(&fake.replies);
                let next = if replies.len() > 1 {
                    replies.pop_front()
                } else {
                    replies.front().cloned()
                };
                match next {
                    Some(Ok(body)) => Ok(body),
                    Some(Err(why)) => Err(FetchError::Connect(why)),
                    None => Err(FetchError::Status(503)),
                }
            })
        })
    }
}

const FAST: Timing = Timing {
    minute: Duration::from_millis(40),
    retry_base: Duration::from_millis(15),
    fetch_timeout: Duration::from_millis(300),
};

fn allowed() -> Policy {
    Policy::new([ENDPOINT_HOST.to_owned()], false)
}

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

fn start(fixture: &Fixture, fake: &Fake, policy: Policy) -> WeatherService {
    WeatherService::start_with(&fixture.config, policy, counting_wake().0, fake.fetch(), FAST).unwrap()
}

fn wait_for(what: &str, mut done: impl FnMut() -> bool) {
    let deadline = Instant::now() + Duration::from_secs(5);
    while !done() {
        assert!(Instant::now() < deadline, "timed out waiting for {what}");
        thread::sleep(Duration::from_millis(5));
    }
}

fn enabled(city: &str, interval: u64) -> Value {
    json!({"enable": true, "city": city, "useUSCS": false, "fetchInterval": interval})
}

#[test]
fn disabled_weather_never_touches_the_network() {
    let fixture = Fixture::new(&json!({"enable": false, "city": "Rome"}));
    let fake = Fake::default();
    fake.reply(J1);
    let service = start(&fixture, &fake, allowed());
    thread::sleep(Duration::from_millis(200));
    assert_eq!(fake.count(), 0);
    let snap = service.snapshot();
    assert_eq!(snap.status, Status::Off);
    assert_eq!(snap.data, Data::default());
    assert_eq!(snap.generation, 1);
}

#[test]
fn a_blocked_policy_never_touches_the_network() {
    let fixture = Fixture::new(&enabled("Rome", 1));
    let fake = Fake::default();
    fake.reply(J1);
    for policy in [Policy::new([ENDPOINT_HOST.to_owned()], true), Policy::new([], true)] {
        let service = start(&fixture, &fake, policy);
        wait_for("blocked status", || service.snapshot().status == Status::Blocked);
        thread::sleep(Duration::from_millis(120));
        assert_eq!(fake.count(), 0);
    }
}

#[test]
fn enabling_fetches_publishes_and_wakes() {
    let fixture = Fixture::new(&json!({"enable": false}));
    let fake = Fake::default();
    fake.reply(J1);
    let (wake, wakes) = counting_wake();
    let service = WeatherService::start_with(&fixture.config, allowed(), wake, fake.fetch(), FAST).unwrap();
    assert_eq!(service.snapshot().status, Status::Off);

    fixture.set(&enabled("Rome", 60));
    wait_for("data", || service.snapshot().status == Status::Ready);
    let snap = service.snapshot();
    assert_eq!(snap.data.temp, "24°C");
    assert_eq!(snap.data.city, "Testville");
    assert!(snap.fetched_unix > 1_700_000_000);
    assert_eq!(fake.paths(), ["/Rome?format=j1"]);
    assert!(wakes.load(Ordering::SeqCst) > 0);
    assert_eq!(service.take_events(), EVENT_CHANGED);
    assert_eq!(service.take_events(), 0);
    assert!(!service.has_events());
}

#[test]
fn the_data_is_refreshed_at_the_configured_interval() {
    let fixture = Fixture::new(&enabled("Rome", 1));
    let fake = Fake::default();
    fake.reply(J1);
    let _service = start(&fixture, &fake, allowed());
    wait_for("three requests", || fake.count() >= 3);
    let calls = lock(&fake.calls);
    let gap = calls[2].1.duration_since(calls[1].1);
    assert!(gap >= Duration::from_millis(35), "requests {gap:?} apart");
}

#[test]
fn a_refresh_request_fetches_now_and_only_when_enabled() {
    // 600 minutes of 40 ms: no scheduled request during the test.
    let fixture = Fixture::new(&enabled("Rome", 600));
    let fake = Fake::default();
    fake.reply(J1);
    let service = start(&fixture, &fake, allowed());
    wait_for("first data", || service.snapshot().status == Status::Ready);
    thread::sleep(Duration::from_millis(50));
    assert_eq!(fake.count(), 1);

    service.request_refresh();
    wait_for("the asked-for request", || fake.count() == 2);
    thread::sleep(Duration::from_millis(100));
    assert_eq!(fake.count(), 2, "one request per refresh");

    // Off: the request is dropped, and is not replayed once enabled again.
    fixture.set(&json!({"enable": false, "city": "Rome"}));
    wait_for("off", || service.snapshot().status == Status::Off);
    service.request_refresh();
    thread::sleep(Duration::from_millis(100));
    assert_eq!(fake.count(), 2);
}

#[test]
fn a_failure_keeps_the_last_data_and_backs_off() {
    let fixture = Fixture::new(&enabled("Rome", 1));
    let fake = Fake::default();
    fake.reply(J1);
    let service = start(&fixture, &fake, allowed());
    wait_for("first data", || service.snapshot().status == Status::Ready);

    // Everything fails from now on.
    lock(&fake.replies).clear();
    fake.fail();
    wait_for("stale", || service.snapshot().status == Status::Stale);
    assert_eq!(service.snapshot().data.temp, "24°C", "the last data stays");

    // The first retries wait 15 and 30 ms; later ones are capped by the 40 ms interval.
    wait_for("several failures", || fake.count() >= 5);
    let calls = lock(&fake.calls);
    let gaps: Vec<_> = calls
        .windows(2)
        .skip(1)
        .map(|w| w[1].1.duration_since(w[0].1))
        .collect();
    for (i, gap) in gaps.iter().take(3).enumerate() {
        let floor = Duration::from_millis((15u64 << i).min(40));
        assert!(
            *gap >= floor,
            "retry {i} came after {gap:?}, expected at least {floor:?}: {gaps:?}"
        );
    }
}

#[test]
fn the_retry_delay_doubles_and_never_exceeds_the_interval() {
    let settings = Settings {
        enable: true,
        city: String::new(),
        use_uscs: false,
        interval_minutes: 10,
    };
    let timing = Timing::default();
    let mut worker = Worker::default();
    let delays: Vec<u64> = (1..=8)
        .map(|failures| {
            worker.failures = failures;
            worker.retry_delay(&settings, &timing).as_secs()
        })
        .collect();
    assert_eq!(delays, [30, 60, 120, 240, 480, 600, 600, 600]);
    worker.failures = u32::MAX;
    assert_eq!(worker.retry_delay(&settings, &timing), Duration::from_secs(600));
    // A short interval caps it sooner.
    worker.failures = 3;
    let one_minute = Settings {
        interval_minutes: 1,
        ..settings
    };
    assert_eq!(worker.retry_delay(&one_minute, &timing), Duration::from_secs(60));
}

#[test]
fn failures_without_data_report_waiting_and_a_good_answer_recovers() {
    let fixture = Fixture::new(&enabled("Rome", 1));
    let fake = Fake::default();
    fake.fail();
    let service = start(&fixture, &fake, allowed());
    wait_for("two failures", || fake.count() >= 2);
    assert_eq!(service.snapshot().status, Status::Waiting);
    lock(&fake.replies).clear();
    fake.reply(J1);
    wait_for("recovery", || service.snapshot().status == Status::Ready);
}

#[test]
fn an_answer_that_is_not_weather_counts_as_a_failure() {
    let fixture = Fixture::new(&enabled("Rome", 1));
    let fake = Fake::default();
    fake.reply("Unknown location");
    let service = start(&fixture, &fake, allowed());
    wait_for("retries", || fake.count() >= 2);
    assert_eq!(service.snapshot().status, Status::Waiting);
}

#[test]
fn a_changed_city_is_fetched_at_once_and_units_need_no_request() {
    let fixture = Fixture::new(&enabled("Rome", 60));
    let fake = Fake::default();
    fake.reply(J1);
    let service = start(&fixture, &fake, allowed());
    wait_for("first data", || service.snapshot().status == Status::Ready);
    assert_eq!(service.snapshot().data.temp, "24°C");

    fixture.set(&json!({"enable": true, "city": "Rome", "useUSCS": true, "fetchInterval": 60}));
    wait_for("imperial units", || service.snapshot().data.temp == "75°F");
    assert_eq!(fake.count(), 1, "a units change does not fetch");

    fixture.set(&json!({"enable": true, "city": "Oslo", "useUSCS": true, "fetchInterval": 60}));
    wait_for("second request", || fake.count() == 2);
    assert_eq!(fake.paths(), ["/Rome?format=j1", "/Oslo?format=j1"]);
}

#[test]
fn unrelated_config_changes_do_not_refetch() {
    let fixture = Fixture::new(&enabled("Rome", 60));
    let fake = Fake::default();
    fake.reply(J1);
    let service = start(&fixture, &fake, allowed());
    wait_for("first data", || service.snapshot().status == Status::Ready);
    fs::write(
        &fixture.path,
        json!({"bar": {"weather": enabled("Rome", 60), "bottom": true}}).to_string(),
    )
    .unwrap();
    fixture.config.reload();
    thread::sleep(Duration::from_millis(150));
    assert_eq!(fake.count(), 1);
}

#[test]
fn disabling_clears_the_data_and_enabling_again_fetches() {
    let fixture = Fixture::new(&enabled("Rome", 60));
    let fake = Fake::default();
    fake.reply(J1);
    let service = start(&fixture, &fake, allowed());
    wait_for("first data", || service.snapshot().status == Status::Ready);

    fixture.set(&json!({"enable": false}));
    wait_for("off", || service.snapshot().status == Status::Off);
    assert_eq!(service.snapshot().data, Data::default());
    assert_eq!(service.snapshot().fetched_unix, 0);

    fixture.set(&enabled("Rome", 60));
    wait_for("second request", || fake.count() == 2);
    wait_for("data again", || service.snapshot().status == Status::Ready);
}

#[test]
fn the_policy_can_change_while_running() {
    let fixture = Fixture::new(&enabled("Rome", 60));
    let fake = Fake::default();
    fake.reply(J1);
    let service = start(&fixture, &fake, Policy::new([], true));
    wait_for("blocked", || service.snapshot().status == Status::Blocked);
    assert_eq!(fake.count(), 0);

    service.set_policy(allowed());
    wait_for("data", || service.snapshot().status == Status::Ready);
    assert_eq!(fake.count(), 1);

    service.set_policy(Policy::new([ENDPOINT_HOST.to_owned()], true));
    wait_for("blocked again", || service.snapshot().status == Status::Blocked);
    assert_eq!(service.snapshot().data, Data::default());
}

#[test]
fn a_request_that_never_completes_times_out_and_does_not_block_the_caller() {
    let fixture = Fixture::new(&enabled("Rome", 1));
    let fake = Fake::default();
    fake.hang.store(true, Ordering::SeqCst);
    let started = Instant::now();
    let service = start(&fixture, &fake, allowed());
    assert!(
        started.elapsed() < Duration::from_millis(250),
        "start returned only after the request"
    );
    let _ = service.snapshot();
    // fetch_timeout is 300 ms: the first attempt is abandoned and a second one is made.
    wait_for("a retry after the timeout", || fake.count() >= 2);
    assert_eq!(service.snapshot().status, Status::Waiting);
}

#[test]
fn dropping_the_service_is_prompt_even_mid_request_and_silences_it() {
    let fixture = Fixture::new(&enabled("Rome", 1));
    let fake = Fake::default();
    fake.hang.store(true, Ordering::SeqCst);
    let (wake, wakes) = counting_wake();
    let service = WeatherService::start_with(
        &fixture.config,
        allowed(),
        wake,
        fake.fetch(),
        Timing {
            fetch_timeout: Duration::from_secs(60),
            ..FAST
        },
    )
    .unwrap();
    wait_for("request in flight", || fake.count() == 1);
    let started = Instant::now();
    drop(service);
    assert!(
        started.elapsed() < Duration::from_millis(500),
        "drop took {:?}",
        started.elapsed()
    );
    let wakes_at_drop = wakes.load(Ordering::SeqCst);
    fixture.set(&enabled("Oslo", 1));
    thread::sleep(Duration::from_millis(100));
    assert_eq!(wakes.load(Ordering::SeqCst), wakes_at_drop);
    assert_eq!(fake.count(), 1);
}

#[test]
fn the_service_does_not_keep_the_config_store_alive() {
    let fixture = Fixture::new(&enabled("Rome", 60));
    let fake = Fake::default();
    fake.reply(J1);
    let service = start(&fixture, &fake, allowed());
    drop(service);
    assert_eq!(Arc::strong_count(&fixture.config), 1);
    // The listener is gone with the service: a change must not reach anything.
    fixture.set(&enabled("Oslo", 60));
}

#[test]
fn reload_between_initial_read_and_subscription_is_observed() {
    let fixture = Fixture::new(&json!({"enable": false}));
    let fake = Fake::default();
    fake.reply(J1);
    let service = WeatherService::start_with_hook(
        &fixture.config,
        Policy::default(),
        counting_wake().0,
        fake.fetch(),
        FAST,
        || fixture.set(&enabled("Example", 60)),
    )
    .unwrap();
    wait_for("updated config", || service.snapshot().status == Status::Ready);
    assert_eq!(fake.paths(), ["/Example?format=j1"]);
}

#[test]
fn enabled_weather_needs_no_allowlist_entry() {
    let fixture = Fixture::new(&enabled("Example", 60));
    let fake = Fake::default();
    fake.reply(J1);
    let service = start(&fixture, &fake, Policy::default());
    wait_for("data without allowlist", || service.snapshot().status == Status::Ready);
    assert_eq!(fake.count(), 1);
}

#[test]
fn city_change_clears_previous_observation_while_fetching() {
    let fixture = Fixture::new(&enabled("First", 60));
    let fake = Fake::default();
    fake.reply(J1);
    let service = start(&fixture, &fake, allowed());
    wait_for("first data", || service.snapshot().status == Status::Ready);
    fake.hang.store(true, Ordering::SeqCst);
    fixture.set(&enabled("Second", 60));
    wait_for("second request", || fake.count() == 2);
    let snapshot = service.snapshot();
    assert_eq!(snapshot.status, Status::Waiting);
    assert_eq!(snapshot.data, Data::default());
    assert_eq!(snapshot.fetched_unix, 0);
}

#[test]
fn notifications_and_units_changes_do_not_cancel_inflight_request() {
    let fixture = Fixture::new(&enabled("Example", 60));
    let fake = Fake::default();
    fake.hang.store(true, Ordering::SeqCst);
    let service = start(&fixture, &fake, allowed());
    wait_for("request", || fake.count() == 1);
    service.shared.changed.notify_one();
    fixture.set(&json!({"enable": true, "city": "Example", "useUSCS": true, "fetchInterval": 60}));
    thread::sleep(Duration::from_millis(100));
    assert_eq!(fake.count(), 1);
}

#[test]
fn failed_root_load_is_retried_and_success_is_cached() {
    let cache = std::sync::OnceLock::new();
    let calls = AtomicUsize::new(0);
    let load = || {
        if calls.fetch_add(1, Ordering::SeqCst) == 0 {
            return Err("temporary failure".into());
        }
        http::client_config(rustls::RootCertStore::empty())
    };
    assert!(http::cached_tls_config(&cache, load).is_err());
    assert!(http::cached_tls_config(&cache, load).is_ok());
    assert!(http::cached_tls_config(&cache, load).is_ok());
    assert_eq!(calls.load(Ordering::SeqCst), 2);
}

#[test]
fn invalid_http_framing_is_rejected() {
    for headers in ["Content-Length: +2\r\n", "Content-Length: 2\r\nContent-Length: 2\r\n"] {
        assert!(parse_response(&http("200 OK", headers, "ok")).is_err());
    }
    assert!(parse_response(&http("200 OK", "Transfer-Encoding: chunked\r\n", "2\r\nokXX0\r\n\r\n")).is_err());
}

#[test]
fn untrusted_certificate_fails_tls_handshake_on_loopback() {
    use std::process::{Command, Stdio};
    let dir = TempDir::new().unwrap();
    let key = dir.path().join("key.pem");
    let cert = dir.path().join("cert.der");
    let pem = dir.path().join("cert.pem");
    let run = |args: &[&std::ffi::OsStr]| {
        assert!(
            Command::new("openssl")
                .args(args)
                .stdout(Stdio::null())
                .stderr(Stdio::null())
                .status()
                .unwrap()
                .success()
        );
    };
    run(&[
        "req".as_ref(),
        "-x509".as_ref(),
        "-newkey".as_ref(),
        "rsa:2048".as_ref(),
        "-nodes".as_ref(),
        "-keyout".as_ref(),
        key.as_os_str(),
        "-out".as_ref(),
        pem.as_os_str(),
        "-subj".as_ref(),
        "/CN=localhost".as_ref(),
        "-days".as_ref(),
        "1".as_ref(),
    ]);
    run(&[
        "x509".as_ref(),
        "-in".as_ref(),
        pem.as_os_str(),
        "-outform".as_ref(),
        "DER".as_ref(),
        "-out".as_ref(),
        cert.as_os_str(),
    ]);
    let key_der = dir.path().join("key.der");
    run(&[
        "pkcs8".as_ref(),
        "-topk8".as_ref(),
        "-nocrypt".as_ref(),
        "-in".as_ref(),
        key.as_os_str(),
        "-outform".as_ref(),
        "DER".as_ref(),
        "-out".as_ref(),
        key_der.as_os_str(),
    ]);
    let certificate = rustls::pki_types::CertificateDer::from(fs::read(cert).unwrap());
    let private = rustls::pki_types::PrivatePkcs8KeyDer::from(fs::read(key_der).unwrap());
    #[allow(deprecated)]
    let provider = Arc::new(rustls::crypto::ring::default_provider());
    let server = rustls::ServerConfig::builder_with_provider(provider)
        .with_safe_default_protocol_versions()
        .unwrap()
        .with_no_client_auth()
        .with_single_cert(vec![certificate], private.into())
        .unwrap();
    rt().block_on(async {
        let listener = tokio::net::TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();
        let task = tokio::spawn(async move {
            let (stream, _) = listener.accept().await.unwrap();
            let _ = tokio_rustls::TlsAcceptor::from(Arc::new(server)).accept(stream).await;
        });
        let stream = tokio::net::TcpStream::connect(addr).await.unwrap();
        let client = Arc::new(http::client_config(rustls::RootCertStore::empty()).unwrap());
        let result = http::connect_tls(
            client,
            rustls::pki_types::ServerName::try_from("localhost").unwrap(),
            stream,
        )
        .await;
        assert!(matches!(result, Err(FetchError::Tls(_))));
        task.await.unwrap();
    });
}

#[test]
fn weather_text_strips_control_characters() {
    let value = J1.replace("Testville", "Test\\nville\\u0001");
    let data = model::parse_observation(value.as_bytes()).unwrap().refine(false);
    assert_eq!(data.city, "Testville");
}

#[test]
fn preexisting_notification_does_not_cancel_new_fetch() {
    let fixture = Fixture::new(&json!({"enable": false}));
    let fake = Fake::default();
    fake.hang.store(true, Ordering::SeqCst);
    let _service = WeatherService::start_with_hook(
        &fixture.config,
        Policy::default(),
        counting_wake().0,
        fake.fetch(),
        FAST,
        || fixture.set(&enabled("Example", 60)),
    )
    .unwrap();
    wait_for("request", || fake.count() >= 1);
    thread::sleep(Duration::from_millis(100));
    assert_eq!(fake.count(), 1);
}

#[test]
fn unframed_tls_truncation_is_rejected() {
    assert!(http::parse_response_inner(&http("200 OK", "", "ok"), true).is_err());
    assert_eq!(
        http::parse_response_inner(&http("200 OK", "Content-Length: 2\r\n", "ok"), true).unwrap(),
        b"ok"
    );
}
