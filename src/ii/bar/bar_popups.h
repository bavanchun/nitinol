#pragma once

#include "core/timer_manager.h"
#include "ii/bar/battery_popup.h"
#include "ii/bar/clock_format.h"
#include "ii/bar/clock_popup.h"
#include "ii/bar/popup_host.h"
#include "ii/bar/resources_popup.h"
#include "ii/bar/weather_popup.h"
#include "ii/kit/appearance.h"

#include <array>
#include <cstdint>
#include <functional>
#include <nlohmann/json_fwd.hpp>

class RenderContext;
class SystemMonitorService;
class UPowerService;
class WaylandConnection;

namespace noctalia::core_bridge {
  class WeatherStore;
}

namespace ii::bar {

  // The config.json keys the popups read.
  struct BarPopupOptions {
    // !bar.tooltips.clickToShow: hovering opens the popups; otherwise holding a press on the widget does. The widgets
    // apply it (PopupTrigger); a change closes the open popups.
    bool hover = true;
    // resources.updateInterval (ms): how often DateTime.uptime and ResourceUsage are read again while open.
    int updateIntervalMs = 3000;
    // time.format and time.dateWithYearFormat, which stamp a weather answer.
    WeatherStampFormats weatherStamp;

    [[nodiscard]] static BarPopupOptions fromJson(const nlohmann::json& root);
    bool operator==(const BarPopupOptions&) const = default;
  };

  enum class BarPopupKind : std::uint8_t { Battery, Clock, Resources, Weather };

  // Where each popup reads its data. Any may be empty: the popup then shows the QML's defaults.
  struct BarPopupSources {
    std::function<BatteryPopupData()> battery;
    std::function<ClockPopupData()> clock;
    std::function<ResourcesPopupData()> resources;
    std::function<WeatherPopupData(const WeatherStampFormats&)> weather;

    // The same services the bar widgets read; null ones leave their popup at its defaults.
    [[nodiscard]] static BarPopupSources
    fromServices(UPowerService* upower, SystemMonitorService* monitor, noctalia::core_bridge::WeatherStore* weather);
  };

  // The bar's four popups (BatteryPopup, ClockWidgetPopup, ResourcesPopup, WeatherPopup). Each is open while its
  // widget's MouseArea contains the mouse, as StyledPopup's LazyLoader is `active: hoverTarget.containsMouse`: while
  // the pointer is over it, or with bar.tooltips.clickToShow while a press on it is held (PopupTrigger). Each shows the
  // data of the moment: the battery and the weather follow their services' changes (refresh), the clock's uptime and
  // the resources are read again every resources.updateInterval while open, as DateTime.qml and ResourceUsage.qml read
  // theirs.
  //
  // A popup belongs to the scene whose widget opened it; a leave from another scene does not close it, and the
  // scene going away does (closeOwnedBy).
  class BarPopups {
  public:
    BarPopups(
        const kit::Appearance& appearance, WaylandConnection* wayland, RenderContext* renderContext,
        BarPopupSources sources
    );
    BarPopups(kit::Appearance&&, WaylandConnection*, RenderContext*, BarPopupSources) = delete;
    BarPopups(const kit::Appearance&&, WaylandConnection*, RenderContext*, BarPopupSources) = delete;
    ~BarPopups();

    BarPopups(const BarPopups&) = delete;
    BarPopups& operator=(const BarPopups&) = delete;

    void setOptions(const BarPopupOptions& options);
    [[nodiscard]] const BarPopupOptions& options() const noexcept { return m_options; }

    // The frame of a bar with `options` on `output`; the output's size and scale come from the Wayland connection
    // (falling back to `outputWidth` and no height limit).
    [[nodiscard]] BarPopupFrame frameFor(wl_output* output, const BarOptions& options, float outputWidth) const;

    // The containsMouse of `widget`, which opens `kind`, in the scene `owner` changed.
    void setContainsMouse(
        BarPopupKind kind, const void* owner, const BarPopupFrame& frame, const Node& widget, bool containsMouse
    );
    // The scene `owner` is going away: its popups close.
    void closeOwnedBy(const void* owner);
    // The data of `kind` may have changed; an open popup shows it.
    void refresh(BarPopupKind kind);

    [[nodiscard]] bool isOpen(BarPopupKind kind) const;
    [[nodiscard]] bool polling() const noexcept { return m_timer.active(); }

    [[nodiscard]] const BarPopup<BatteryPopupData>& battery() const noexcept { return m_battery; }
    [[nodiscard]] const BarPopup<ClockPopupData>& clock() const noexcept { return m_clock; }
    [[nodiscard]] const BarPopup<ResourcesPopupData>& resources() const noexcept { return m_resources; }
    [[nodiscard]] const BarPopup<WeatherPopupData>& weather() const noexcept { return m_weather; }

  private:
    void open(BarPopupKind kind, const BarPopupFrame& frame, const kit::PopupTarget& target);
    void close(BarPopupKind kind);
    void syncTimer();

    WaylandConnection* m_wayland;
    BarPopupSources m_sources;
    BarPopupOptions m_options;
    BarPopup<BatteryPopupData> m_battery;
    BarPopup<ClockPopupData> m_clock;
    BarPopup<ResourcesPopupData> m_resources;
    BarPopup<WeatherPopupData> m_weather;
    // The scene that opened each popup, by BarPopupKind.
    std::array<const void*, 4> m_owners{};
    Timer m_timer;
  };

} // namespace ii::bar
