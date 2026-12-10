#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace noctalia::core_bridge {

  // C++ side of the Rust `weather` service: end-4's Weather.qml (wttr.in), configured by the `bar.weather.*`
  // keys of end-4's config.json, which the Rust core reads through the config service (open ConfigStore first).
  //
  // Off by default: nothing is requested unless bar.weather.enable is true. The network policy is the
  // project's own: wttr.in is contacted only when `shell.allowed_https_hosts` lists it and `shell.offline_mode`
  // is off; otherwise the status is Blocked and nothing is sent. The Rust core wakes the main loop on changes;
  // whoever handles the wake calls refresh(). Closing the config service or stopping the core closes this one.
  class WeatherStore {
  public:
    // Where the weather stands; mirrors the bridge's WeatherStatus.
    enum class Status : std::uint8_t {
      Off,     // bar.weather.enable is false
      Blocked, // enabled, but the network policy does not allow wttr.in
      Waiting, // enabled and allowed; no data yet
      Ready,   // the last request succeeded
      Stale,   // the last request failed; the previous data is still here
      Closed,  // open() was not called, or failed
    };

    // The fields of end-4's Weather.data, as text with the units applied ("24°C", "11 km/h", "78%").
    struct Data {
      std::string uv;
      std::string humidity;
      std::string sunrise;
      std::string sunset;
      std::string windDir;
      std::string wCode;
      std::string city;
      std::string wind;
      std::string precip;
      std::string visib;
      std::string press;
      std::string temp;
      std::string tempFeelsLike;
    };

    WeatherStore() = default;
    ~WeatherStore();

    WeatherStore(const WeatherStore&) = delete;
    WeatherStore& operator=(const WeatherStore&) = delete;

    // Starts the service. `allowedHosts` is shell.allowed_https_hosts and `offline` is shell.offline_mode.
    // Returns false (and logs) when the config service is not open or on failure. No-op returning true while open.
    bool open(const std::vector<std::string>& allowedHosts, bool offline);
    // Applies a changed network policy. Returns false when not open.
    bool setPolicy(const std::vector<std::string>& allowedHosts, bool offline);
    // Stops the service. Idempotent; the last data stays readable.
    void close();

    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] Status status() const noexcept { return m_status; }
    [[nodiscard]] std::uint64_t generation() const noexcept { return m_generation; }
    [[nodiscard]] const Data& data() const noexcept { return m_data; }
    // Unix time of the last successful request; 0 when there is none.
    [[nodiscard]] std::uint64_t fetchedUnix() const noexcept { return m_fetchedUnix; }

    // Takes the pending events and, when something changed, the new snapshot. True when it changed.
    bool refresh();

  private:
    void pullSnapshot();

    mutable bool m_open = false;
    Status m_status = Status::Closed;
    std::uint64_t m_generation = 0;
    std::uint64_t m_fetchedUnix = 0;
    Data m_data;
  };

} // namespace noctalia::core_bridge
