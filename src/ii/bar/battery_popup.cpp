#include "ii/bar/battery_popup.h"

#include "dbus/upower/upower_service.h"
#include "ii/kit/popup_rows.h"
#include "ii/kit/translation.h"

#include <cmath>
#include <format>

namespace ii::bar {

  namespace {
    constexpr auto kCharging = static_cast<std::uint8_t>(::BatteryState::Charging);
    constexpr auto kFullyCharged = static_cast<std::uint8_t>(::BatteryState::FullyCharged);
    // The content's ColumnLayout spacing.
    constexpr float kSpacing = 4.0F;

    double finiteOrZero(double value) noexcept { return std::isfinite(value) ? value : 0.0; }
  } // namespace

  bool BatteryPopupData::charging() const noexcept { return chargeState == kCharging; }

  BatteryPopupData batteryPopupDataFrom(const UPowerDeviceInfo* device) {
    BatteryPopupData data;
    if (device == nullptr || !device->isLaptopBattery()) {
      return data;
    }
    data.chargeState = static_cast<std::uint8_t>(device->state.state);
    data.energyRate = finiteOrZero(device->state.energyRate);
    data.timeToEmpty = device->state.timeToEmpty;
    data.timeToFull = device->state.timeToFull;
    // Quickshell's healthPercentage: the full capacity over the design capacity, not clamped (a re-learned capacity
    // can exceed the design). Unsupported without both numbers, which Battery.qml shows as 0.
    if (device->energyFull > 0.0 && device->energyFullDesign > 0.0) {
      data.health = finiteOrZero(device->energyFull / device->energyFullDesign * 100.0);
    }
    return data;
  }

  std::string batteryTimeText(std::int64_t seconds) {
    const std::int64_t hours = seconds / 3600;
    const std::int64_t minutes = (seconds % 3600) / 60;
    if (hours > 0) {
      return std::format("{}h, {}m", hours, minutes);
    }
    return std::format("{}m", minutes);
  }

  BatteryPopupRows batteryPopupRows(const BatteryPopupData& data) {
    BatteryPopupRows rows;
    const bool full = data.chargeState == kFullyCharged;
    const bool charging = data.charging();

    const std::int64_t time = charging ? data.timeToFull : data.timeToEmpty;
    rows.time = PopupRowText{
        .icon = "schedule",
        .label = kit::tr(charging ? "Time to full:" : "Time to empty:"),
        .value = batteryTimeText(time),
        .visible = !(full || time <= 0 || data.energyRate <= 0.01),
    };

    std::string label;
    if (full) {
      label = kit::tr("Fully charged");
    } else if (charging) {
      label = kit::tr("Charging:");
    } else {
      label = kit::tr("Discharging:");
    }
    rows.power = PopupRowText{
        .icon = "bolt",
        .label = std::move(label),
        .value = full ? std::string() : kit::toFixed(data.energyRate, 2) + "W",
        .visible = !(!full && data.energyRate == 0.0),
    };

    rows.health = PopupRowText{
        .icon = "heart_check",
        .label = kit::tr("Health:"),
        .value = kit::toFixed(data.health, 1) + "%",
    };
    return rows;
  }

  std::unique_ptr<Node> makeBatteryPopup(const kit::Appearance& appearance, const BatteryPopupData& data) {
    auto column = std::make_unique<kit::PopupColumn>(kSpacing, true);
    column->add(std::make_unique<kit::PopupHeaderRow>(appearance, "battery_android_full", kit::tr("Battery")));
    const BatteryPopupRows rows = batteryPopupRows(data);
    for (const PopupRowText* row : {&rows.time, &rows.power, &rows.health}) {
      auto* node = column->add(std::make_unique<kit::PopupValueRow>(appearance, row->icon, row->label, row->value));
      node->setVisible(row->visible);
    }
    return column;
  }

} // namespace ii::bar
