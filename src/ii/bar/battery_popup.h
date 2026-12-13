#pragma once

#include "ii/kit/appearance.h"
#include "ii/kit/popup_rows.h"
#include "render/scene/node.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>

struct UPowerDeviceInfo;
struct UPowerState;

namespace ii::bar {

  // What BatteryPopup.qml reads of the Battery service.
  struct BatteryPopupData {
    // UPower's device state (UPowerDeviceState: 1 charging, 4 fully charged, ...); 0 is unknown.
    std::uint8_t chargeState = 0;
    // Watts (UPower's EnergyRate, Battery.energyRate).
    double energyRate = 0.0;
    // Seconds.
    std::int64_t timeToEmpty = 0;
    std::int64_t timeToFull = 0;
    // Battery.health: percent of the design capacity; 0 when no battery reports it.
    double health = 0.0;

    [[nodiscard]] bool charging() const noexcept;
    bool operator==(const BatteryPopupData&) const = default;
  };

  // Battery.qml's health for a device's healthPercentage (UPower's Capacity, unscaled): 0 shows as 0.01 and a fraction
  // below 1 is taken as a ratio (x100); anything else, above 100 too, as reported.
  [[nodiscard]] double batteryHealthFromCapacity(double capacity);
  // Battery.health: the first laptop battery with healthSupported (a Capacity other than 0) in `devices`; 0 without.
  [[nodiscard]] double batteryHealth(std::span<const UPowerDeviceInfo> devices);

  // The popup's numbers as Battery.qml reads them: the charge state, rate and times of UPower's display device
  // (`composite`, the combined battery of every pack), the health from `devices`. A default value without a laptop
  // battery among `devices` or without `composite`.
  [[nodiscard]] BatteryPopupData
  batteryPopupDataFrom(const UPowerState* composite, std::span<const UPowerDeviceInfo> devices);

  // BatteryPopup.qml's formatTime: "2h, 5m", or "5m" under an hour.
  [[nodiscard]] std::string batteryTimeText(std::int64_t seconds);

  using kit::PopupRowText;

  // The three value rows of BatteryPopup.qml under its header.
  struct BatteryPopupRows {
    PopupRowText time;   // "Time to full:" / "Time to empty:"
    PopupRowText power;  // "Charging:" / "Discharging:" / "Fully charged"
    PopupRowText health; // "Health:"
  };

  [[nodiscard]] BatteryPopupRows batteryPopupRows(const BatteryPopupData& data);

  // BatteryPopup.qml's content: the "Battery" header and the visible rows, 4 px apart, the rows as wide as the
  // column with their values at the right end.
  [[nodiscard]] std::unique_ptr<Node> makeBatteryPopup(const kit::Appearance& appearance, const BatteryPopupData& data);

} // namespace ii::bar
