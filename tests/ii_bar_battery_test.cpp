// BatteryWidget: the mapping from UPower, the low and charging colours, the bolt, the visibility rules and the pill.

#include "dbus/upower/upower_service.h"
#include "ii/bar/battery.h"
#include "ii/kit/appearance.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <limits>
#include <linux/input-event-codes.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <vector>

namespace {

  using ii::bar::BatteryOptions;
  using ii::bar::BatteryReading;
  using ii::bar::BatteryWidget;
  using ii::bar::ShortenedForm;
  using ii::kit::Appearance;

  UPowerDeviceInfo laptopBattery(double percentage, BatteryState state) {
    UPowerDeviceInfo device;
    device.type = UPowerDeviceType::Battery;
    device.powerSupply = true;
    device.isPresent = true;
    device.state.percentage = percentage;
    device.state.state = state;
    return device;
  }

  void optionsCase() {
    TEST_CHECK(BatteryOptions{}.low == 20 && BatteryOptions{}.hoverPopup);
    const auto parsed = BatteryOptions::fromJson(
        nlohmann::json::parse(R"({"battery": {"low": 35}, "bar": {"tooltips": {"clickToShow": true}}})")
    );
    TEST_CHECK(parsed.low == 35);
    TEST_CHECK(!parsed.hoverPopup);
    // Wrong types and out-of-range values keep the defaults.
    const auto bad = BatteryOptions::fromJson(
        nlohmann::json::parse(R"({"battery": {"low": "x"}, "bar": {"tooltips": {"clickToShow": 3}}})")
    );
    TEST_CHECK(bad == BatteryOptions{});
    TEST_CHECK(BatteryOptions::fromJson(nlohmann::json::parse(R"({"battery": {"low": 400}})")).low == 20);
    TEST_CHECK(BatteryOptions::fromJson(nlohmann::json::object()) == BatteryOptions{});
  }

  UPowerState displayState(double percentage, BatteryState state) {
    UPowerState display;
    display.percentage = percentage;
    display.state = state;
    display.isPresent = true;
    return display;
  }

  void mappingCase() {
    using ii::bar::batteryReadingFrom;
    const std::vector<UPowerDeviceInfo> laptop{laptopBattery(80.0, BatteryState::Discharging)};

    // No display device, or no laptop battery among the devices (a peripheral, line power): not available.
    TEST_CHECK(!batteryReadingFrom(nullptr, laptop).available);
    const UPowerState display = displayState(42.0, BatteryState::Charging);
    UPowerDeviceInfo peripheral = laptopBattery(80.0, BatteryState::Discharging);
    peripheral.powerSupply = false;
    UPowerDeviceInfo line = laptopBattery(80.0, BatteryState::Discharging);
    line.type = UPowerDeviceType::LinePower;
    TEST_CHECK(!batteryReadingFrom(&display, std::vector{peripheral, line}).available);
    TEST_CHECK(!batteryReadingFrom(&display, {}).available);

    // The charge and state come from the display device, which combines every pack, not from the first battery: two
    // packs at 80 % and 20 % discharging, combined 50 % charging, read as 50 % charging.
    const std::vector<UPowerDeviceInfo> packs{
        laptopBattery(80.0, BatteryState::Discharging), laptopBattery(20.0, BatteryState::Discharging)
    };
    const BatteryReading reading = batteryReadingFrom(&display, packs);
    TEST_CHECK(reading.available && reading.charging);
    TEST_NEAR(reading.percentage, 0.42, 1e-9);
    const UPowerState combined = displayState(50.0, BatteryState::Charging);
    TEST_NEAR(batteryReadingFrom(&combined, packs).percentage, 0.5, 1e-9);

    // Only Charging counts as charging: a full battery on the charger or one waiting to charge does not.
    for (const BatteryState state :
         {BatteryState::FullyCharged, BatteryState::PendingCharge, BatteryState::Discharging}) {
      const UPowerState full = displayState(100.0, state);
      TEST_CHECK(!batteryReadingFrom(&full, laptop).charging);
    }
    const UPowerState invalid = displayState(std::numeric_limits<double>::quiet_NaN(), BatteryState::Discharging);
    TEST_NEAR(batteryReadingFrom(&invalid, laptop).percentage, 0.0, 0.0);
    // The percentage is a fraction of 0..1 whatever UPower reports.
    const UPowerState over = displayState(130.0, BatteryState::Discharging);
    TEST_NEAR(batteryReadingFrom(&over, laptop).percentage, 1.0, 0.0);

    TEST_CHECK(ii::bar::isLowBattery(0.20, 20));
    TEST_CHECK(!ii::bar::isLowBattery(0.21, 20));
    TEST_CHECK(ii::bar::isLowBattery(0.0, 0));
    TEST_CHECK(!ii::bar::isLowBattery(0.01, 0));
  }

  void widgetStateCase() {
    const Appearance appearance;
    BatteryReading reading{.available = true, .percentage = 0.5, .charging = false};
    int reads = 0;
    BatteryWidget widget(appearance, BatteryOptions{}, [&] {
      ++reads;
      return reading;
    });
    TEST_CHECK(reads == 1);
    TEST_CHECK(widget.shown() && widget.visible());
    TEST_NEAR(widget.width(), 30.0F, 0.0F);
    TEST_NEAR(widget.height(), 40.0F, 0.0F);
    TEST_CHECK(widget.highlightColor() == appearance.colors().colOnSecondaryContainer);
    TEST_CHECK(!widget.boltShown());

    // Low and not charging: the error colour.
    reading.percentage = 0.2;
    widget.refresh();
    TEST_CHECK(widget.highlightColor() == appearance.m3colors().error);
    // Low and charging: normal colour and the bolt.
    reading.charging = true;
    widget.refresh();
    TEST_CHECK(widget.highlightColor() == appearance.colors().colOnSecondaryContainer);
    TEST_CHECK(widget.boltShown());
    // Full and charging: no bolt.
    reading.percentage = 1.0;
    widget.refresh();
    TEST_CHECK(!widget.boltShown());

    // A threshold from the configuration applies at once.
    reading = BatteryReading{.available = true, .percentage = 0.3, .charging = false};
    widget.refresh();
    TEST_CHECK(widget.highlightColor() == appearance.colors().colOnSecondaryContainer);
    widget.setOptions(BatteryOptions{.low = 30, .hoverPopup = true});
    TEST_CHECK(widget.highlightColor() == appearance.m3colors().error);

    // Hidden without a battery, and in the hella-shortened form; the shortened form keeps it.
    widget.setShortenedForm(ShortenedForm::Shortened);
    TEST_CHECK(widget.visible());
    widget.setShortenedForm(ShortenedForm::HellaShortened);
    TEST_CHECK(!widget.visible() && !widget.shown());
    widget.setShortenedForm(ShortenedForm::None);
    TEST_CHECK(widget.visible());
    reading.available = false;
    widget.refresh();
    TEST_CHECK(!widget.visible());
  }

  void hoverCase() {
    const Appearance appearance;
    for (const bool hover : {true, false}) {
      BatteryWidget widget(appearance, BatteryOptions{.low = 20, .hoverPopup = hover}, [] {
        return BatteryReading{.available = true, .percentage = 0.5, .charging = false};
      });
      widget.setSize(30.0F, 40.0F);
      int enters = 0;
      int leaves = 0;
      widget.setOnContainsMouseChanged([&](bool entered) { (entered ? enters : leaves)++; });
      widget.dispatchEnter(1.0F, 1.0F);
      widget.dispatchLeave();
      TEST_CHECK(enters == (hover ? 1 : 0));
      TEST_CHECK(leaves == (hover ? 1 : 0));
      // With clickToShow a held left press shows the popup and its release hides it.
      enters = 0;
      leaves = 0;
      widget.dispatchEnter(1.0F, 1.0F);
      widget.dispatchPress(1.0F, 1.0F, BTN_LEFT, true);
      widget.dispatchPress(1.0F, 1.0F, BTN_LEFT, false);
      if (!hover) {
        TEST_CHECK(enters == 1 && leaves == 1);
      }
      widget.dispatchLeave();
    }
  }

  gl_test::Image draw(gl_test::Harness& harness, const Appearance& appearance, BatteryReading reading, float scale) {
    Node root;
    root.setSize(30.0F, 40.0F);
    auto* widget = static_cast<BatteryWidget*>(
        root.addChild(std::make_unique<BatteryWidget>(appearance, BatteryOptions{}, [reading] { return reading; }))
    );
    auto renderer = ii_test::makeRenderer(harness);
    widget->measure(renderer, LayoutConstraints::unconstrained());
    widget->arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = 30.0F, .height = 40.0F});
    return harness.render(root, 30.0F, 40.0F, scale);
  }

  void pixelCase(gl_test::Harness& harness) {
    const Appearance appearance;
    for (const float scale : {1.0F, 2.0F}) {
      const auto px = [&](const gl_test::Image& image, float x, float y) {
        return image.at(static_cast<std::uint32_t>(x * scale), static_cast<std::uint32_t>(y * scale));
      };
      // 0.9 full: the fill reaches far to the right; the pill is 18 px tall in the middle of the 40 px box and the
      // box outside it is empty.
      const gl_test::Image normal =
          draw(harness, appearance, {.available = true, .percentage = 0.9, .charging = false}, scale);
      const Color highlight = appearance.colors().colOnSecondaryContainer;
      TEST_NEAR(px(normal, 3.5F, 20.0F).a, 1.0F, 0.1F);
      TEST_NEAR(px(normal, 28.5F, 20.0F).a, 0.5F, 0.1F); // the track, beyond the fill, at half alpha
      TEST_NEAR(px(normal, 15.0F, 5.0F).a, 0.0F, 0.0F);
      TEST_NEAR(px(normal, 15.0F, 35.0F).a, 0.0F, 0.0F);
      TEST_NEAR(px(normal, 0.5F, 11.5F).a, 0.0F, 0.0F); // the pill's rounded corner

      // The fill colour follows the state: low and not charging is the error colour.
      const gl_test::Image low =
          draw(harness, appearance, {.available = true, .percentage = 0.15, .charging = false}, scale);
      const gl_test::Pixel fill = px(low, 1.5F, 20.0F);
      const Color error = appearance.m3colors().error;
      TEST_NEAR(fill.r, error.r * fill.a, 0.1F);
      TEST_NEAR(fill.g, error.g * fill.a, 0.1F);
      TEST_NEAR(fill.b, error.b * fill.a, 0.1F);
      const gl_test::Pixel plain = px(normal, 1.5F, 20.0F);
      TEST_NEAR(plain.r, highlight.r * plain.a, 0.1F);

      // The text and the bolt take ink away from the pill.
      const gl_test::Image charging =
          draw(harness, appearance, {.available = true, .percentage = 0.9, .charging = true}, scale);
      const float normalInk = ii_test::alphaSum(normal);
      const float chargingInk = ii_test::alphaSum(charging);
      TEST_CHECK(chargingInk < normalInk - 2.0F * scale * scale);
      TEST_CHECK(chargingInk > normalInk * 0.5F);
    }
  }

} // namespace

int main() {
  optionsCase();
  mappingCase();
  widgetStateCase();
  hoverCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  pixelCase(harness);
  return 0;
}
