//! The one HTTPS request the weather service makes, and the checks around it.
//!
//! Only `wttr.in` can be contacted: the host is a constant of this module and
//! `https_get` refuses anything else before opening a socket. Redirects are
//! never followed, proxies from the environment are ignored, and every step
//! (connect, handshake, response) has a time limit and a size limit.

use std::future::Future;
use std::net::SocketAddr;
use std::pin::Pin;
use std::sync::{Arc, OnceLock};
use std::time::Duration;

use rustls::ClientConfig;
use rustls::pki_types::ServerName;
use tokio::io::{AsyncRead, AsyncReadExt, AsyncWrite, AsyncWriteExt};
use tokio::net::TcpStream;
use tokio::time::timeout;
use tokio_rustls::TlsConnector;

/// The only host the service talks to.
pub const ENDPOINT_HOST: &str = "wttr.in";
const HTTPS_PORT: u16 = 443;

/// Per-address connect limit, so a black-holed IPv6 address does not eat the
/// whole budget before IPv4 is tried.
const CONNECT_TIMEOUT: Duration = Duration::from_secs(5);
const HANDSHAKE_TIMEOUT: Duration = Duration::from_secs(10);
/// A wttr.in `format=j1` answer is about 10 KiB.
const MAX_RESPONSE_BYTES: usize = 256 * 1024;
const MAX_HEADER_BYTES: usize = 16 * 1024;

#[derive(Debug)]
pub enum FetchError {
    /// The host is not the weather endpoint (never reaches the network).
    HostNotAllowed(String),
    /// The request could not be built safely.
    BadRequest,
    Timeout,
    Connect(String),
    Tls(String),
    /// The server answered something other than 200.
    Status(u16),
    /// A redirect: never followed.
    Redirect(u16),
    TooLarge,
    Protocol(&'static str),
    Io(std::io::Error),
}

impl std::fmt::Display for FetchError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            FetchError::HostNotAllowed(host) => write!(f, "host {host:?} is not allowed"),
            FetchError::BadRequest => f.write_str("unsafe request path"),
            FetchError::Timeout => f.write_str("timed out"),
            FetchError::Connect(why) => write!(f, "cannot connect: {why}"),
            FetchError::Tls(why) => write!(f, "TLS failed: {why}"),
            FetchError::Status(code) => write!(f, "server answered HTTP {code}"),
            FetchError::Redirect(code) => write!(f, "server redirected (HTTP {code}); redirects are not followed"),
            FetchError::TooLarge => f.write_str("response too large"),
            FetchError::Protocol(why) => write!(f, "bad HTTP response: {why}"),
            FetchError::Io(err) => write!(f, "{err}"),
        }
    }
}

/// One GET request. `path` starts with `/` and contains only printable ASCII.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Request {
    pub host: String,
    pub path: String,
}

pub type FetchFuture = Pin<Box<dyn Future<Output = Result<Vec<u8>, FetchError>> + Send>>;
/// Performs one request and returns the response body of a 200 answer.
pub type Fetch = Arc<dyn Fn(Request) -> FetchFuture + Send + Sync>;

/// The production transport: HTTPS to `wttr.in` with the system trust store.
pub fn https_fetch() -> Fetch {
    Arc::new(|request| Box::pin(async move { https_get(&request).await }))
}

/// Percent-encodes everything outside `[A-Za-z0-9-_.~+,]`, so a city name can
/// never change the path structure or add a query.
fn encode_city(city: &str) -> String {
    let mut out = String::with_capacity(city.len());
    for byte in city.bytes() {
        match byte {
            b'A'..=b'Z' | b'a'..=b'z' | b'0'..=b'9' | b'-' | b'_' | b'.' | b'~' | b'+' | b',' => {
                out.push(char::from(byte))
            }
            _ => out.push_str(&format!("%{byte:02X}")),
        }
    }
    out
}

/// Longest city text used; the rest is dropped.
const MAX_CITY_BYTES: usize = 256;

/// `/<city>?format=j1`, with the city built like end-4's `formatCityName`:
/// trimmed, runs of whitespace joined by `+`.
pub fn request_path(city: &str) -> String {
    let mut joined = city.split_whitespace().collect::<Vec<_>>().join("+");
    while joined.len() > MAX_CITY_BYTES {
        joined.pop();
    }
    format!("/{}?format=j1", encode_city(&joined))
}

pub(super) fn cached_tls_config(
    cache: &OnceLock<Arc<ClientConfig>>,
    load: impl FnOnce() -> Result<ClientConfig, String>,
) -> Result<Arc<ClientConfig>, FetchError> {
    if let Some(config) = cache.get() {
        return Ok(Arc::clone(config));
    }
    let config = Arc::new(load().map_err(FetchError::Tls)?);
    Ok(Arc::clone(cache.get_or_init(|| config)))
}

fn tls_config() -> Result<Arc<ClientConfig>, FetchError> {
    static CONFIG: OnceLock<Arc<ClientConfig>> = OnceLock::new();
    cached_tls_config(&CONFIG, || {
        let mut roots = rustls::RootCertStore::empty();
        let loaded = rustls_native_certs::load_native_certs();
        for error in loaded.errors {
            crate::report(format_args!("weather native certificate load: {error}"));
        }
        let (added, _) = roots.add_parsable_certificates(loaded.certs);
        if added == 0 {
            return Err("no trusted root certificates found on this system".to_owned());
        }
        client_config(roots)
    })
}

pub(super) fn client_config(roots: rustls::RootCertStore) -> Result<ClientConfig, String> {
    #[allow(
        deprecated,
        reason = "the ring provider has no post-quantum groups; that is acceptable here"
    )]
    let provider = Arc::new(rustls::crypto::ring::default_provider());
    Ok(ClientConfig::builder_with_provider(provider)
        .with_safe_default_protocol_versions()
        .map_err(|err| err.to_string())?
        .with_root_certificates(roots)
        .with_no_client_auth())
}

async fn connect(host: &str) -> Result<TcpStream, FetchError> {
    let addrs: Vec<SocketAddr> = tokio::net::lookup_host((host, HTTPS_PORT))
        .await
        .map_err(|err| FetchError::Connect(format!("name lookup: {err}")))?
        .collect();
    let mut last = FetchError::Connect("no address".to_owned());
    for addr in addrs {
        match timeout(CONNECT_TIMEOUT, TcpStream::connect(addr)).await {
            Ok(Ok(stream)) => return Ok(stream),
            Ok(Err(err)) => last = FetchError::Connect(err.to_string()),
            Err(_) => last = FetchError::Timeout,
        }
    }
    Err(last)
}

async fn https_get(request: &Request) -> Result<Vec<u8>, FetchError> {
    if request.host != ENDPOINT_HOST {
        return Err(FetchError::HostNotAllowed(request.host.clone()));
    }
    let config = tls_config()?;
    let tcp = connect(ENDPOINT_HOST).await?;
    let name = ServerName::try_from(ENDPOINT_HOST).map_err(|err| FetchError::Tls(err.to_string()))?;
    let tls = connect_tls(config, name, tcp).await?;
    exchange(tls, request).await
}

pub(super) async fn connect_tls(
    config: Arc<ClientConfig>,
    name: ServerName<'static>,
    tcp: TcpStream,
) -> Result<tokio_rustls::client::TlsStream<TcpStream>, FetchError> {
    timeout(HANDSHAKE_TIMEOUT, TlsConnector::from(config).connect(name, tcp))
        .await
        .map_err(|_| FetchError::Timeout)?
        .map_err(|err| FetchError::Tls(err.to_string()))
}

/// Sends `request` over `stream` and returns the body of a 200 response.
///
/// HTTP/1.0 with `Connection: close`: the server must not chunk or keep the
/// connection alive, so the body ends at `Content-Length` or at end of
/// stream. A chunked body is still decoded in case a server ignores that.
pub(super) async fn exchange<S>(mut stream: S, request: &Request) -> Result<Vec<u8>, FetchError>
where
    S: AsyncRead + AsyncWrite + Unpin,
{
    let safe = |text: &str| text.bytes().all(|b| b.is_ascii_graphic());
    if !request.path.starts_with('/') || !safe(&request.path) || !safe(&request.host) {
        return Err(FetchError::BadRequest);
    }
    let head = format!(
        "GET {} HTTP/1.0\r\nHost: {}\r\nUser-Agent: nitinol\r\nAccept: application/json\r\n\
         Accept-Encoding: identity\r\nConnection: close\r\n\r\n",
        request.path, request.host
    );
    stream.write_all(head.as_bytes()).await.map_err(FetchError::Io)?;
    stream.flush().await.map_err(FetchError::Io)?;

    let mut raw = Vec::new();
    let truncated = match (&mut stream)
        .take(MAX_RESPONSE_BYTES as u64 + 1)
        .read_to_end(&mut raw)
        .await
    {
        Ok(_) => false,
        // Framed bodies can still be verified without a TLS close notification.
        Err(err) if err.kind() == std::io::ErrorKind::UnexpectedEof => true,
        Err(err) => return Err(FetchError::Io(err)),
    };
    if raw.len() > MAX_RESPONSE_BYTES {
        return Err(FetchError::TooLarge);
    }
    parse_response_inner(&raw, truncated)
}

fn find(haystack: &[u8], needle: &[u8]) -> Option<usize> {
    haystack.windows(needle.len()).position(|window| window == needle)
}

#[cfg(test)]
pub(super) fn parse_response(raw: &[u8]) -> Result<Vec<u8>, FetchError> {
    parse_response_inner(raw, false)
}

pub(super) fn parse_response_inner(raw: &[u8], truncated: bool) -> Result<Vec<u8>, FetchError> {
    let head_end = find(raw, b"\r\n\r\n").ok_or(FetchError::Protocol("no end of headers"))?;
    if head_end > MAX_HEADER_BYTES {
        return Err(FetchError::TooLarge);
    }
    let head = std::str::from_utf8(&raw[..head_end]).map_err(|_| FetchError::Protocol("headers are not text"))?;
    let body = &raw[head_end + 4..];
    let mut lines = head.split("\r\n");
    let status_line = lines.next().unwrap_or_default();
    let mut parts = status_line.split(' ');
    if !parts.next().is_some_and(|version| version.starts_with("HTTP/1.")) {
        return Err(FetchError::Protocol("not an HTTP/1.x response"));
    }
    let code: u16 = parts
        .next()
        .and_then(|code| code.parse().ok())
        .ok_or(FetchError::Protocol("bad status line"))?;
    match code {
        200 => {}
        300..=399 => return Err(FetchError::Redirect(code)),
        _ => return Err(FetchError::Status(code)),
    }

    let mut length: Option<usize> = None;
    let mut chunked = false;
    for line in lines {
        let Some((name, value)) = line.split_once(':') else {
            continue;
        };
        let value = value.trim();
        if name.eq_ignore_ascii_case("content-length") {
            if length.is_some() || value.is_empty() || !value.bytes().all(|b| b.is_ascii_digit()) {
                return Err(FetchError::Protocol("bad Content-Length"));
            }
            length = Some(value.parse().map_err(|_| FetchError::Protocol("bad Content-Length"))?);
        } else if name.eq_ignore_ascii_case("transfer-encoding") && value.to_ascii_lowercase().contains("chunked") {
            chunked = true;
        } else if name.eq_ignore_ascii_case("content-encoding") && !value.eq_ignore_ascii_case("identity") {
            return Err(FetchError::Protocol("unexpected Content-Encoding"));
        }
    }

    if chunked {
        return dechunk(body);
    }
    match length {
        Some(length) if body.len() < length => Err(FetchError::Protocol("body shorter than Content-Length")),
        Some(length) => Ok(body[..length].to_vec()),
        None if truncated => Err(FetchError::Protocol(
            "unframed response ended without TLS close notification",
        )),
        None => Ok(body.to_vec()),
    }
}

fn dechunk(mut body: &[u8]) -> Result<Vec<u8>, FetchError> {
    let mut out = Vec::new();
    loop {
        let end = find(body, b"\r\n").ok_or(FetchError::Protocol("truncated chunked body"))?;
        let line = std::str::from_utf8(&body[..end]).map_err(|_| FetchError::Protocol("bad chunk size"))?;
        let size = usize::from_str_radix(line.split(';').next().unwrap_or_default().trim(), 16)
            .map_err(|_| FetchError::Protocol("bad chunk size"))?;
        body = &body[end + 2..];
        if size == 0 {
            return Ok(out);
        }
        if size > MAX_RESPONSE_BYTES || body.len() < size + 2 {
            return Err(FetchError::Protocol("truncated chunked body"));
        }
        if &body[size..size + 2] != b"\r\n" {
            return Err(FetchError::Protocol("bad chunk terminator"));
        }
        out.extend_from_slice(&body[..size]);
        body = &body[size + 2..];
    }
}
