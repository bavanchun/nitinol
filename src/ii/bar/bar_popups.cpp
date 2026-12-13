#include "ii/bar/bar_popups.h"

#include "core_bridge/weather_store.h"
#include "dbus/upower/upower_service.h"
#include "ii/bar/json_read.h"
#include "wayland/wayland_connection.h"

#include <algorithm>
#include <chrono>
#include <limits>
#include <nlohmann/json.hpp>

namespace ii::bar {

  namespace {
    std::size_t indexOf(BarPopupKind kind) noexcept { return static_cast<std::size_t>(kind); }
  } // namespace

  BarPopupOptions BarPopupOptions::fromJson(const nlohmann::json& root) {
    BarPopupOptions options;
    options.hover = !json_read::readBool(root, "/bar/tooltips/clickToShow", !options.hover);
    // As ResourcesOptions reads it: at least 100 ms, so a broken value cannot spin the timer.
    options.updateIntervalMs =
        json_read::readInt(root, "/resources/updateInterval", options.updateIntervalMs, 100, 3'600'000);
    options.weatherStamp.time = json_read::readString(root, "/time/format", options.weatherStamp.time);
    options.weatherStamp.date = json_read::readString(root, "/time/dateWithYearFormat", options.weatherStamp.date);
    return options;
  }

  BarPopupSources BarPopupSources::fromServices(
      UPowerService* upower, SystemMonitorService* monitor, noctalia::core_bridge::WeatherStore* weather
  ) {
    const CalendarNames names = CalendarNames::fromLocale();
    BarPopupSources sources;
    if (upower != nullptr) {
      sources.battery = [upower] { return batteryPopupDataFrom(upower->defaultSystemBattery()); };
    }
    sources.clock = [names] { return readClockPopupData(names); };
    if (monitor != nullptr) {
      sources.resources = [monitor] { return resourcesPopupDataFrom(monitor); };
    }
    if (weather != nullptr) {
      sources.weather = [weather, names](const WeatherStampFormats& formats) {
        return weatherPopupDataFrom(*weather, formats, names);
      };
    }
    return sources;
  }

  BarPopups::BarPopups(
      const kit::Appearance& appearance, WaylandConnection* wayland, RenderContext* renderContext,
      BarPopupSources sources
  )
      : m_wayland(wayland), m_sources(std::move(sources)),
        m_battery(
            appearance, wayland, renderContext, m_sources.battery,
            [&appearance](const BatteryPopupData& data) { return makeBatteryPopup(appearance, data); }
        ),
        m_clock(
            appearance, wayland, renderContext, m_sources.clock,
            [&appearance](const ClockPopupData& data) { return makeClockPopup(appearance, data); }
        ),
        m_resources(
            appearance, wayland, renderContext, m_sources.resources,
            [&appearance](const ResourcesPopupData& data) { return makeResourcesPopup(appearance, data); }
        ),
        m_weather(
            appearance, wayland, renderContext,
            [this]() -> WeatherPopupData {
              return m_sources.weather ? m_sources.weather(m_options.weatherStamp) : WeatherPopupData{};
            },
            [&appearance](const WeatherPopupData& data) { return makeWeatherPopup(appearance, data); }
        ) {}

  BarPopups::~BarPopups() = default;

  void BarPopups::setOptions(const BarPopupOptions& options) {
    if (options == m_options) {
      return;
    }
    const bool intervalChanged = options.updateIntervalMs != m_options.updateIntervalMs;
    m_options = options;
    if (!m_options.hover) {
      for (const BarPopupKind kind :
           {BarPopupKind::Battery, BarPopupKind::Clock, BarPopupKind::Resources, BarPopupKind::Weather}) {
        close(kind);
      }
      return;
    }
    m_weather.refresh();
    if (intervalChanged) {
      m_timer.stop();
      syncTimer();
    }
  }

  BarPopupFrame BarPopups::frameFor(wl_output* output, const BarOptions& options, float outputWidth) const {
    float width = outputWidth;
    float height = std::numeric_limits<float>::max();
    float scale = 1.0F;
    if (m_wayland != nullptr) {
      for (const WaylandOutput& candidate : m_wayland->outputs()) {
        if (candidate.output != output) {
          continue;
        }
        if (candidate.effectiveLogicalWidth() > 0) {
          width = static_cast<float>(candidate.effectiveLogicalWidth());
        }
        if (candidate.effectiveLogicalHeight() > 0) {
          height = static_cast<float>(candidate.effectiveLogicalHeight());
        }
        scale = static_cast<float>(std::max(candidate.scale, 1));
        break;
      }
    }
    return popupFrameFor(output, options, width, height, scale);
  }

  void BarPopups::setHovered(
      BarPopupKind kind, const void* owner, const BarPopupFrame& frame, const Node& widget, bool hovered
  ) {
    if (hovered) {
      if (!m_options.hover) {
        return;
      }
      m_owners[indexOf(kind)] = owner;
      open(kind, frame, popupTargetOf(widget));
    } else if (m_owners[indexOf(kind)] == owner) {
      close(kind);
    }
  }

  void BarPopups::closeOwnedBy(const void* owner) {
    for (const BarPopupKind kind :
         {BarPopupKind::Battery, BarPopupKind::Clock, BarPopupKind::Resources, BarPopupKind::Weather}) {
      if (m_owners[indexOf(kind)] == owner) {
        close(kind);
      }
    }
  }

  void BarPopups::refresh(BarPopupKind kind) {
    switch (kind) {
    case BarPopupKind::Battery:
      m_battery.refresh();
      return;
    case BarPopupKind::Clock:
      m_clock.refresh();
      return;
    case BarPopupKind::Resources:
      m_resources.refresh();
      return;
    case BarPopupKind::Weather:
      m_weather.refresh();
      return;
    }
  }

  bool BarPopups::isOpen(BarPopupKind kind) const {
    switch (kind) {
    case BarPopupKind::Battery:
      return m_battery.isOpen();
    case BarPopupKind::Clock:
      return m_clock.isOpen();
    case BarPopupKind::Resources:
      return m_resources.isOpen();
    case BarPopupKind::Weather:
      return m_weather.isOpen();
    }
    return false;
  }

  void BarPopups::open(BarPopupKind kind, const BarPopupFrame& frame, const kit::PopupTarget& target) {
    switch (kind) {
    case BarPopupKind::Battery:
      m_battery.open(frame, target);
      break;
    case BarPopupKind::Clock:
      m_clock.open(frame, target);
      break;
    case BarPopupKind::Resources:
      m_resources.open(frame, target);
      break;
    case BarPopupKind::Weather:
      m_weather.open(frame, target);
      break;
    }
    syncTimer();
  }

  void BarPopups::close(BarPopupKind kind) {
    m_owners[indexOf(kind)] = nullptr;
    switch (kind) {
    case BarPopupKind::Battery:
      m_battery.close();
      break;
    case BarPopupKind::Clock:
      m_clock.close();
      break;
    case BarPopupKind::Resources:
      m_resources.close();
      break;
    case BarPopupKind::Weather:
      m_weather.close();
      break;
    }
    syncTimer();
  }

  void BarPopups::syncTimer() {
    const bool wanted = m_clock.isOpen() || m_resources.isOpen();
    if (!wanted) {
      m_timer.stop();
      return;
    }
    if (!m_timer.active()) {
      m_timer.startRepeating(std::chrono::milliseconds(m_options.updateIntervalMs), [this] {
        m_clock.refresh();
        m_resources.refresh();
      });
    }
  }

} // namespace ii::bar
