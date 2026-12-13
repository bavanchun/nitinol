// BatteryPopup: the UPower adapter, every row's text and visibility in each charge state, and the content laid out
// and drawn for real.

#include "dbus/upower/upower_service.h"
#include "ii/bar/battery_popup.h"
#include "ii/kit/appearance.h"
#include "ii/kit/popup_rows.h"
#include "tests/ii_popup_test_support.h"
#include "tests/test_check.h"

#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

namespace {

  using ii::bar::BatteryPopupData;
  using ii::bar::batteryPopupRows;
  using ii::kit::Appearance;

  constexpr auto state(BatteryState value) { return static_cast<std::uint8_t>(value); }

  void timeCase() {
    using ii::bar::batteryTimeText;
    TEST_CHECK(batteryTimeText(0) == "0m");
    TEST_CHECK(batteryTimeText(59) == "0m");
    TEST_CHECK(batteryTimeText(300) == "5m");
    TEST_CHECK(batteryTimeText(3600) == "1h, 0m");
    TEST_CHECK(batteryTimeText(2 * 3600 + 5 * 60 + 30) == "2h, 5m");
    TEST_CHECK(batteryTimeText(30 * 3600) == "30h, 0m");
  }

  UPowerDeviceInfo laptopBattery(double capacity) {
    UPowerDeviceInfo device;
    device.type = UPowerDeviceType::Battery;
    device.powerSupply = true;
    device.isPresent = true;
    device.capacity = capacity;
    return device;
  }

  void healthCase() {
    using ii::bar::batteryHealth;
    using ii::bar::batteryHealthFromCapacity;
    // Battery.qml's mapping of Quickshell's healthPercentage, which is UPower's Capacity unscaled.
    TEST_NEAR(batteryHealthFromCapacity(91.0), 91.0, 0.0);
    TEST_NEAR(batteryHealthFromCapacity(100.0), 100.0, 0.0);
    // Not clamped: a value above 100 shows as reported, as the QML shows it.
    TEST_NEAR(batteryHealthFromCapacity(103.4), 103.4, 0.0);
    TEST_NEAR(batteryHealthFromCapacity(0.0), 0.01, 0.0);
    TEST_NEAR(batteryHealthFromCapacity(0.87), 87.0, 1e-9);
    TEST_NEAR(batteryHealthFromCapacity(std::numeric_limits<double>::quiet_NaN()), 0.0, 0.0);

    // The first laptop battery with healthSupported (Capacity != 0): one without a capacity is skipped, so 0 never
    // becomes 0.01 here; a peripheral never counts.
    UPowerDeviceInfo mouse = laptopBattery(55.0);
    mouse.powerSupply = false;
    const std::vector<UPowerDeviceInfo> devices{mouse, laptopBattery(0.0), laptopBattery(0.5), laptopBattery(80.0)};
    TEST_NEAR(batteryHealth(devices), 50.0, 1e-9);
    TEST_NEAR(batteryHealth(std::vector<UPowerDeviceInfo>{laptopBattery(0.0)}), 0.0, 0.0);
    TEST_NEAR(batteryHealth(std::vector<UPowerDeviceInfo>{mouse}), 0.0, 0.0);
    TEST_NEAR(batteryHealth(std::vector<UPowerDeviceInfo>{laptopBattery(104.0)}), 104.0, 0.0);
  }

  void adapterCase() {
    // The display device's numbers (the combined battery), the health of the packs.
    UPowerState composite;
    composite.state = BatteryState::Discharging;
    composite.energyRate = 9.876;
    composite.timeToEmpty = 7200;
    composite.timeToFull = 0;
    std::vector<UPowerDeviceInfo> devices{laptopBattery(91.0), laptopBattery(70.0)};
    devices[0].state.energyRate = 1.0;
    devices[0].state.timeToEmpty = 60;
    const BatteryPopupData data = ii::bar::batteryPopupDataFrom(&composite, devices);
    TEST_CHECK(data.chargeState == state(BatteryState::Discharging));
    TEST_CHECK(!data.charging());
    TEST_NEAR(data.energyRate, 9.876, 1e-9);
    TEST_CHECK(data.timeToEmpty == 7200);
    TEST_NEAR(data.health, 91.0, 0.0);

    // Without a composite, or without a laptop battery (only a mouse): nothing.
    TEST_CHECK(ii::bar::batteryPopupDataFrom(nullptr, devices) == BatteryPopupData{});
    devices = {laptopBattery(91.0)};
    devices[0].powerSupply = false;
    TEST_CHECK(ii::bar::batteryPopupDataFrom(&composite, devices) == BatteryPopupData{});
    TEST_CHECK(ii::bar::batteryPopupDataFrom(&composite, {}) == BatteryPopupData{});
  }

  void rowsCase() {
    // Discharging with a rate and a time left.
    BatteryPopupData data{
        .chargeState = state(BatteryState::Discharging),
        .energyRate = 9.876,
        .timeToEmpty = 2 * 3600 + 15 * 60,
        .timeToFull = 0,
        .health = 91.04,
    };
    auto rows = batteryPopupRows(data);
    TEST_CHECK(rows.time.visible);
    TEST_CHECK(rows.time.icon == "schedule");
    TEST_CHECK(rows.time.label == "Time to empty:");
    TEST_CHECK(rows.time.value == "2h, 15m");
    TEST_CHECK(rows.power.visible);
    TEST_CHECK(rows.power.icon == "bolt");
    TEST_CHECK(rows.power.label == "Discharging:");
    TEST_CHECK(rows.power.value == "9.88W");
    TEST_CHECK(rows.health.visible);
    TEST_CHECK(rows.health.icon == "heart_check");
    TEST_CHECK(rows.health.label == "Health:");
    TEST_CHECK(rows.health.value == "91.0%");

    // Charging: the time to full.
    data.chargeState = state(BatteryState::Charging);
    data.timeToFull = 40 * 60;
    rows = batteryPopupRows(data);
    TEST_CHECK(rows.time.label == "Time to full:");
    TEST_CHECK(rows.time.value == "40m");
    TEST_CHECK(rows.power.label == "Charging:");

    // No time estimate yet, or a rate too small: the time row hides.
    data.timeToFull = 0;
    TEST_CHECK(!batteryPopupRows(data).time.visible);
    data.timeToFull = 600;
    data.energyRate = 0.01;
    TEST_CHECK(!batteryPopupRows(data).time.visible);
    data.energyRate = 0.02;
    TEST_CHECK(batteryPopupRows(data).time.visible);

    // A rate of exactly 0 hides the power row unless the battery is full.
    data.energyRate = 0.0;
    TEST_CHECK(!batteryPopupRows(data).power.visible);

    // Fully charged: no time row, "Fully charged" without a value, even at 0 W.
    data.chargeState = state(BatteryState::FullyCharged);
    rows = batteryPopupRows(data);
    TEST_CHECK(!rows.time.visible);
    TEST_CHECK(rows.power.visible);
    TEST_CHECK(rows.power.label == "Fully charged");
    TEST_CHECK(rows.power.value.empty());

    // Pending charge counts as discharging, as the QML's else branch does.
    data.chargeState = state(BatteryState::PendingCharge);
    data.energyRate = 1.5;
    data.timeToEmpty = 0;
    rows = batteryPopupRows(data);
    TEST_CHECK(rows.power.label == "Discharging:");
    TEST_CHECK(rows.power.value == "1.50W");
    TEST_CHECK(!rows.time.visible);

    // Unsupported health.
    TEST_CHECK(batteryPopupRows(BatteryPopupData{}).health.value == "0.0%");
  }

  void pixelCase(gl_test::Harness& harness) {
    const Appearance appearance;
    const BatteryPopupData data{
        .chargeState = state(BatteryState::Discharging),
        .energyRate = 12.5,
        .timeToEmpty = 3 * 3600,
        .timeToFull = 0,
        .health = 88.0,
    };
    auto content = ii::bar::makeBatteryPopup(appearance, data);
    const gl_test::Image image = ii_popup_test::layoutAndRender(harness, *content);

    // Header and three rows, 4 px apart, the rows as wide as the column.
    const auto& children = content->children();
    TEST_CHECK(children.size() == 4);
    auto* header = dynamic_cast<ii::kit::PopupHeaderRow*>(children[0].get());
    TEST_CHECK(header != nullptr && header->labelText() == "Battery");
    float y = header->height() + 4.0F;
    for (std::size_t i = 1; i < children.size(); ++i) {
      auto* row = dynamic_cast<ii::kit::PopupValueRow*>(children[i].get());
      TEST_CHECK(row != nullptr && row->visible());
      TEST_NEAR(row->y(), y, 0.01F);
      TEST_NEAR(row->width(), content->width(), 0.01F);
      TEST_CHECK(ii_popup_test::alphaOver(image, *row) > 20.0F);
      y += row->height() + 4.0F;
    }
    TEST_CHECK(dynamic_cast<ii::kit::PopupValueRow*>(children[2].get())->valueText() == "12.50W");
    TEST_CHECK(ii_popup_test::alphaOver(image, *header) > 20.0F);

    // A full battery drops the time row; the column is shorter.
    const float tall = content->height();
    auto full = ii::bar::makeBatteryPopup(
        appearance, BatteryPopupData{.chargeState = state(BatteryState::FullyCharged), .health = 88.0}
    );
    (void)ii_popup_test::layoutAndRender(harness, *full);
    TEST_CHECK(!full->children()[1]->visible());
    TEST_CHECK(full->height() < tall - 10.0F);
  }

} // namespace

int main() {
  timeCase();
  healthCase();
  adapterCase();
  rowsCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  pixelCase(harness);
  return 0;
}
