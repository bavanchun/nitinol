#pragma once

#include "ii/bar/bar_layout.h"
#include "ii/bar/popup_trigger.h"
#include "ii/kit/appearance.h"
#include "ii/kit/clipped_progress.h"
#include "render/core/color.h"
#include "render/scene/input_area.h"

#include <functional>
#include <nlohmann/json_fwd.hpp>
#include <span>

class UPowerService;
struct UPowerDeviceInfo;
struct UPowerState;

namespace ii::bar {

  // The keys of config.json that shape BatteryIndicator.qml.
  struct BatteryOptions {
    // battery.low: at or below this percentage, and not charging, the bar turns to the error colour.
    int low = 20;
    // !bar.tooltips.clickToShow: hovering opens the popup; otherwise holding a press on the widget does.
    bool hoverPopup = true;

    [[nodiscard]] static BatteryOptions fromJson(const nlohmann::json& root);
    bool operator==(const BatteryOptions&) const = default;
  };

  // Battery.qml's view of the display device.
  struct BatteryReading {
    // The machine has a laptop battery; the indicator is not shown without one.
    bool available = false;
    // 0..1.
    double percentage = 1.0;
    bool charging = false;

    bool operator==(const BatteryReading&) const = default;
  };

  // Battery.isLow: percentage <= battery.low / 100.
  [[nodiscard]] bool isLowBattery(double percentage, int low) noexcept;

  // UPower.displayDevice as Battery.qml reads it: the display device, which combines every laptop battery, or the
  // system battery when UPower has none. Null when state() follows a peripheral (a machine without a laptop
  // battery), which is not Battery.qml's. The bar widget and the battery popup both read this.
  [[nodiscard]] const UPowerState* batteryDisplayState(const UPowerService& upower) noexcept;

  // Battery.qml's available, percentage and isCharging from the display device (`display`, percentage 0..100
  // there). Not available without it or without a laptop battery among `devices` (displayDevice.isLaptopBattery).
  [[nodiscard]] BatteryReading
  batteryReadingFrom(const UPowerState* display, std::span<const UPowerDeviceInfo> devices);
  [[nodiscard]] BatteryReading batteryReadingFrom(const UPowerService& upower);

  // BatteryIndicator.qml: a 30x18 pill filled to the charge, with the percentage (and a bolt while charging below
  // 100 %) knocked out of it. The bar is the error colour when the charge is low and the battery is not charging.
  //
  // Data comes through `Source`, called by refresh(); the owner calls refresh() when UPower reports a change. The
  // widget redraws only when the state it reads differs from the last. It is invisible without a battery and in
  // the hella-shortened form of the bar (BarContent.qml: `visible: useShortenedForm < 2 && Battery.available`),
  // and then it is out of the layout.
  //
  // Placement: the last item of BarSlots::rightCenter, after the clock and the utility buttons.
  class BatteryWidget : public InputArea {
  public:
    using Source = std::function<BatteryReading()>;

    static constexpr float kBarWidth = kit::ClippedProgress::kDefaultWidth;
    static constexpr float kBarHeight = kit::ClippedProgress::kDefaultHeight;
    static constexpr float kBoltSize = 12.0F; // Appearance.font.pixelSize.smaller

    BatteryWidget(const kit::Appearance& appearance, BatteryOptions options, Source source);
    BatteryWidget(kit::Appearance&&, BatteryOptions, Source) = delete;
    BatteryWidget(const kit::Appearance&&, BatteryOptions, Source) = delete;

    // Reads the source and redraws if anything changed.
    void refresh();
    void setOptions(const BatteryOptions& options);
    void setShortenedForm(ShortenedForm form);

    // Hook for the battery popup: the MouseArea's containsMouse (PopupTrigger), on hover or, with
    // bar.tooltips.clickToShow, while a left press is held. The popup shows while it is true.
    void setOnContainsMouseChanged(std::function<void(bool)> callback) {
      m_popupTrigger.setOnChanged(std::move(callback));
    }

    [[nodiscard]] const BatteryReading& state() const noexcept { return m_state; }
    // Whether the widget takes part in the layout and paints.
    [[nodiscard]] bool shown() const noexcept { return m_shown; }
    // The bar's colour now.
    [[nodiscard]] Color highlightColor() const;
    [[nodiscard]] bool boltShown() const noexcept;

  protected:
    void doLayout(Renderer& renderer) override;

  private:
    void apply();

    const kit::Appearance& m_appearance;
    BatteryOptions m_options;
    Source m_source;
    BatteryReading m_state;
    ShortenedForm m_form = ShortenedForm::None;
    bool m_loaded = false;
    bool m_shown = false;
    kit::ClippedProgress* m_bar = nullptr;
    PopupTrigger m_popupTrigger{*this};
  };

} // namespace ii::bar
