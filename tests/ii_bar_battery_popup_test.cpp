// BatteryPopup: the UPower adapter, every row's text and visibility in each charge state, and the content laid out
// and drawn for real.

#include "dbus/upower/upower_service.h"
#include "ii/bar/battery_popup.h"
#include "ii/kit/appearance.h"
#include "ii/kit/popup_rows.h"
#include "tests/ii_popup_test_support.h"
#include "tests/test_check.h"

#include <cstdint>
#include <memory>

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

  void adapterCase() {
    TEST_CHECK(ii::bar::batteryPopupDataFrom(nullptr) == BatteryPopupData{});

    UPowerDeviceInfo device;
    device.type = UPowerDeviceType::Battery;
    device.powerSupply = true;
    device.energyFull = 45.5;
    device.energyFullDesign = 50.0;
    device.state.state = BatteryState::Discharging;
    device.state.energyRate = 9.876;
    device.state.timeToEmpty = 7200;
    device.state.timeToFull = 0;
    const BatteryPopupData data = ii::bar::batteryPopupDataFrom(&device);
    TEST_CHECK(data.chargeState == state(BatteryState::Discharging));
    TEST_CHECK(!data.charging());
    TEST_NEAR(data.energyRate, 9.876, 1e-9);
    TEST_CHECK(data.timeToEmpty == 7200);
    TEST_NEAR(data.health, 91.0, 1e-9);

    // A re-learned capacity above the design shows above 100 %, as Quickshell reports it.
    device.energyFull = 52.0;
    TEST_NEAR(ii::bar::batteryPopupDataFrom(&device).health, 104.0, 1e-9);
    // Without a design capacity health is unsupported: 0.
    device.energyFullDesign = 0.0;
    TEST_NEAR(ii::bar::batteryPopupDataFrom(&device).health, 0.0, 0.0);

    // Not a laptop battery (a mouse): nothing.
    device.powerSupply = false;
    TEST_CHECK(ii::bar::batteryPopupDataFrom(&device) == BatteryPopupData{});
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
  adapterCase();
  rowsCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  pixelCase(harness);
  return 0;
}
