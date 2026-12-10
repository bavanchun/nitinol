//! What the bar shows, from wttr.in's `format=j1` answer. This is
//! `Weather.qml`'s `refineData`: the same fields, the same fallbacks, the same
//! unit labels (including its "m" for miles of visibility and "psi" for
//! inches of mercury).

use serde_json::Value;

use super::http::FetchError;

/// Longest value kept for any field; wttr.in's own are a few characters.
const MAX_FIELD_CHARS: usize = 64;

/// The display fields, all text as in `Weather.qml`.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Data {
    pub uv: String,
    pub humidity: String,
    pub sunrise: String,
    pub sunset: String,
    pub wind_dir: String,
    pub w_code: String,
    pub city: String,
    pub wind: String,
    pub precip: String,
    pub visib: String,
    pub press: String,
    pub temp: String,
    pub temp_feels_like: String,
}

/// The parts of the answer `Weather.qml` keeps (its `jq` filter): the current
/// condition, the nearest area and today's astronomy. Kept in both unit
/// systems so a units change needs no new request.
#[derive(Clone, Debug, PartialEq)]
pub struct Observation {
    current: Value,
    location: Value,
    astronomy: Value,
}

/// A JavaScript `value || fallback` over a JSON value, as text.
fn text(value: Option<&Value>, fallback: &str) -> String {
    let found = match value {
        Some(Value::String(s)) if !s.is_empty() => Some(s.clone()),
        Some(Value::Number(n)) if n.as_f64().is_some_and(|f| f != 0.0) => Some(n.to_string()),
        Some(Value::Bool(true)) => Some("true".to_owned()),
        _ => None,
    };
    found
        .unwrap_or_else(|| fallback.to_owned())
        .chars()
        .filter(|c| !c.is_control())
        .take(MAX_FIELD_CHARS)
        .collect()
}

/// Reads one wttr.in `format=j1` document.
pub fn parse_observation(body: &[u8]) -> Result<Observation, FetchError> {
    let doc: Value = serde_json::from_slice(body).map_err(|_| FetchError::Protocol("answer is not JSON"))?;
    let first = |value: Option<&Value>| value.and_then(|v| v.get(0)).cloned();
    let current = first(doc.get("current_condition"))
        .filter(Value::is_object)
        .ok_or(FetchError::Protocol("answer has no current condition"))?;
    Ok(Observation {
        current,
        location: first(doc.get("nearest_area")).unwrap_or(Value::Null),
        astronomy: first(
            doc.get("weather")
                .and_then(|w| w.get(0))
                .and_then(|w| w.get("astronomy")),
        )
        .unwrap_or(Value::Null),
    })
}

impl Observation {
    /// `Weather.qml`'s `refineData`.
    pub fn refine(&self, use_uscs: bool) -> Data {
        let cur = |key: &str, fallback: &str| text(self.current.get(key), fallback);
        let (wind, precip, visib, press, temp, feels) = if use_uscs {
            (
                format!("{} mph", cur("windspeedMiles", "0")),
                format!("{} in", cur("precipInches", "0")),
                format!("{} m", cur("visibilityMiles", "0")),
                format!("{} psi", cur("pressureInches", "0")),
                format!("{}°F", cur("temp_F", "0")),
                format!("{}°F", cur("FeelsLikeF", "0")),
            )
        } else {
            (
                format!("{} km/h", cur("windspeedKmph", "0")),
                format!("{} mm", cur("precipMM", "0")),
                format!("{} km", cur("visibility", "0")),
                format!("{} hPa", cur("pressure", "0")),
                format!("{}°C", cur("temp_C", "0")),
                format!("{}°C", cur("FeelsLikeC", "0")),
            )
        };
        Data {
            uv: cur("uvIndex", "0"),
            humidity: format!("{}%", cur("humidity", "0")),
            sunrise: text(self.astronomy.get("sunrise"), "0.0"),
            sunset: text(self.astronomy.get("sunset"), "0.0"),
            wind_dir: cur("winddir16Point", "N"),
            w_code: cur("weatherCode", "113"),
            city: text(
                self.location
                    .get("areaName")
                    .and_then(|a| a.get(0))
                    .and_then(|a| a.get("value")),
                "City",
            ),
            wind,
            precip,
            visib,
            press,
            temp,
            temp_feels_like: feels,
        }
    }
}
