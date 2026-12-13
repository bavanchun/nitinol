#include "core_bridge/weather_store.h"

#include "core/log.h"
#include "core/nitinol_core.rs.h"

#include <cerrno>
#include <cstring>
#include <string>

namespace noctalia::core_bridge {

  namespace {
    constexpr Logger kLog("weather");

    WeatherStore::Status toStatus(WeatherStatus status) {
      switch (status) {
      case WeatherStatus::Off:
        return WeatherStore::Status::Off;
      case WeatherStatus::Blocked:
        return WeatherStore::Status::Blocked;
      case WeatherStatus::Waiting:
        return WeatherStore::Status::Waiting;
      case WeatherStatus::Ready:
        return WeatherStore::Status::Ready;
      case WeatherStatus::Stale:
        return WeatherStore::Status::Stale;
      case WeatherStatus::Closed:
        break;
      }
      return WeatherStore::Status::Closed;
    }

    rust::Vec<rust::String> toRust(const std::vector<std::string>& hosts) {
      rust::Vec<rust::String> out;
      for (const std::string& host : hosts) {
        // Lossy on invalid UTF-8 instead of throwing; such an entry cannot match a host anyway.
        out.push_back(rust::String::lossy(host));
      }
      return out;
    }
  } // namespace

  WeatherStore::~WeatherStore() { close(); }

  bool WeatherStore::open(const std::vector<std::string>& allowedHosts, bool offline) {
    if (isOpen()) {
      return true;
    }
    m_open = false;
    const int rc = weather_open(toRust(allowedHosts), offline);
    if (rc < 0) {
      kLog.error("cannot start: {}", rc == -ENODEV ? "the config service is not open" : std::strerror(-rc));
      return false;
    }
    m_open = true;
    pullSnapshot();
    return true;
  }

  bool WeatherStore::setPolicy(const std::vector<std::string>& allowedHosts, bool offline) {
    if (!isOpen()) {
      m_open = false;
      return false;
    }
    return weather_set_policy(toRust(allowedHosts), offline) == 0;
  }

  bool WeatherStore::requestRefresh() {
    if (!isOpen()) {
      m_open = false;
      return false;
    }
    return weather_request_refresh() == 0;
  }

  bool WeatherStore::isOpen() const {
    if (m_open && weather_snapshot().status == WeatherStatus::Closed) {
      m_open = false;
    }
    return m_open;
  }

  void WeatherStore::close() {
    if (!m_open) {
      return;
    }
    if (isOpen()) {
      weather_close();
    }
    m_open = false;
  }

  bool WeatherStore::refresh() {
    if (!isOpen()) {
      m_open = false;
      return false;
    }
    const std::uint32_t events = weather_take_events();
    if (events == 0) {
      return false;
    }
    pullSnapshot();
    return (events & 1U) != 0;
  }

  void WeatherStore::pullSnapshot() {
    WeatherSnapshot snapshot = weather_snapshot();
    m_status = toStatus(snapshot.status);
    if (snapshot.generation == m_generation) {
      return;
    }
    const auto text = [](const rust::String& s) { return std::string(s); };
    m_data = Data{
        .uv = text(snapshot.data.uv),
        .humidity = text(snapshot.data.humidity),
        .sunrise = text(snapshot.data.sunrise),
        .sunset = text(snapshot.data.sunset),
        .windDir = text(snapshot.data.wind_dir),
        .wCode = text(snapshot.data.w_code),
        .city = text(snapshot.data.city),
        .wind = text(snapshot.data.wind),
        .precip = text(snapshot.data.precip),
        .visib = text(snapshot.data.visib),
        .press = text(snapshot.data.press),
        .temp = text(snapshot.data.temp),
        .tempFeelsLike = text(snapshot.data.temp_feels_like),
    };
    m_fetchedUnix = snapshot.fetched_unix;
    m_generation = snapshot.generation;
  }

} // namespace noctalia::core_bridge
