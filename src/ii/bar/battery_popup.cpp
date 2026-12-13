#include "ii/bar/battery_popup.h"

#include "dbus/upower/upower_service.h"
#include "ii/kit/popup_rows.h"
#include "ii/kit/translation.h"

#include <algorithm>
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

  double batteryHealthFromCapacity(double capacity) {
    if (!std::isfinite(capacity)) {
      return 0.0;
    }
    if (capacity == 0.0) {
      return 0.01;
    }
    return capacity < 1.0 ? capacity * 100.0 : capacity;
  }

  double batteryHealth(std::span<const UPowerDeviceInfo> devices) {
    for (const UPowerDeviceInfo& device : devices) {
      // Quickshell's healthSupported is healthPercentage != 0, so a battery without a Capacity is skipped and the
      // 0 -> 0.01 case of the mapping never shows.
      if (device.isLaptopBattery() && device.capacity != 0.0 && std::isfinite(device.capacity)) {
        return batteryHealthFromCapacity(device.capacity);
      }
    }
    return 0.0;
  }

  BatteryPopupData batteryPopupDataFrom(const UPowerState* composite, std::span<const UPowerDeviceInfo> devices) {
    BatteryPopupData data;
    const bool laptop = std::ranges::any_of(devices, [](const UPowerDeviceInfo& device) {
      return device.isLaptopBattery();
    });
    if (composite == nullptr || !laptop) {
      return data;
    }
    data.chargeState = static_cast<std::uint8_t>(composite->state);
    data.energyRate = finiteOrZero(composite->energyRate);
    data.timeToEmpty = composite->timeToEmpty;
    data.timeToFull = composite->timeToFull;
    data.health = batteryHealth(devices);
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
