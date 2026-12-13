// WeatherBar: the code-to-symbol map of Icons.qml, the temperature placeholder, the options, the store adapter, the
// refresh press and the symbol with its text drawn for real.

#include "core_bridge/weather_store.h"
#include "ii/bar/weather.h"
#include "ii/kit/appearance.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <linux/input-event-codes.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>

namespace {

  using ii::bar::WeatherBar;
  using ii::bar::WeatherOptions;
  using ii::bar::WeatherReading;
  using ii::kit::Appearance;

  void mappingCase() {
    using ii::bar::weatherIconFor;
    TEST_CHECK(std::string(weatherIconFor("113")) == "clear_day");
    TEST_CHECK(std::string(weatherIconFor("116")) == "partly_cloudy_day");
    TEST_CHECK(std::string(weatherIconFor("200")) == "thunderstorm");
    TEST_CHECK(std::string(weatherIconFor("302")) == "weather_hail");
    TEST_CHECK(std::string(weatherIconFor("338")) == "snowing_heavy");
    TEST_CHECK(std::string(weatherIconFor("395")) == "snowing");
    // Unknown codes and no data fall back to WeatherBar.qml's "cloud".
    TEST_CHECK(std::string(weatherIconFor("999")) == "cloud");
    TEST_CHECK(std::string(weatherIconFor("")) == "cloud");
    TEST_CHECK(std::string(weatherIconFor("11")) == "cloud");

    TEST_CHECK(ii::bar::weatherTempText({}) == "--°");
    TEST_CHECK(ii::bar::weatherTempText({.code = "113", .temp = "24°C"}) == "24°C");

    // A store that is not open has no data.
    const noctalia::core_bridge::WeatherStore closed;
    TEST_CHECK(ii::bar::weatherReadingFrom(closed) == WeatherReading{});
  }

  void optionsCase() {
    const WeatherOptions defaults = WeatherOptions::fromJson(nlohmann::json::object());
    TEST_CHECK(!defaults.enable);
    TEST_CHECK(defaults.hoverPopup);
    const WeatherOptions set = WeatherOptions::fromJson(
        nlohmann::json::parse(R"({"bar": {"weather": {"enable": true}, "tooltips": {"clickToShow": true}}})")
    );
    TEST_CHECK(set.enable);
    TEST_CHECK(!set.hoverPopup);
    // A wrong type keeps the default.
    TEST_CHECK(!WeatherOptions::fromJson(nlohmann::json::parse(R"({"bar": {"weather": {"enable": "yes"}}})")).enable);
  }

  void widgetCase() {
    const Appearance appearance;
    WeatherReading reading;
    int reads = 0;
    WeatherBar widget(appearance, WeatherOptions{}, [&] {
      ++reads;
      return reading;
    });
    TEST_CHECK(reads == 1);
    TEST_CHECK(widget.iconName() == "cloud");
    TEST_CHECK(widget.tempText() == "--°");

    reading = {.code = "113", .temp = "24°C"};
    widget.refresh();
    TEST_CHECK(widget.iconName() == "clear_day");
    TEST_CHECK(widget.tempText() == "24°C");
    widget.refresh();
    TEST_CHECK(reads == 3);

    // The right button asks for fresh data; the left one does nothing.
    int refreshes = 0;
    widget.setOnRefresh([&] { ++refreshes; });
    widget.dispatchPress(2.0F, 2.0F, BTN_LEFT, true);
    widget.dispatchPress(2.0F, 2.0F, BTN_LEFT, false);
    TEST_CHECK(refreshes == 0);
    widget.dispatchPress(2.0F, 2.0F, BTN_RIGHT, true);
    widget.dispatchPress(2.0F, 2.0F, BTN_RIGHT, false);
    TEST_CHECK(refreshes == 1);

    // The popup hook follows hover, or with clickToShow a held left press; the right press is handed on and still
    // refreshes.
    for (const bool hover : {true, false}) {
      WeatherBar item(appearance, WeatherOptions{.enable = true, .hoverPopup = hover}, [] { return WeatherReading{}; });
      int itemRefreshes = 0;
      item.setOnRefresh([&] { ++itemRefreshes; });
      int changes = 0;
      bool shown = false;
      item.setOnContainsMouseChanged([&](bool containsMouse) {
        ++changes;
        shown = containsMouse;
      });
      item.dispatchEnter(1.0F, 1.0F);
      item.dispatchLeave();
      TEST_CHECK(changes == (hover ? 2 : 0));
      if (!hover) {
        item.dispatchPress(1.0F, 1.0F, BTN_RIGHT, true);
        TEST_CHECK(!shown && itemRefreshes == 1);
        item.dispatchPress(1.0F, 1.0F, BTN_RIGHT, false);
        item.dispatchPress(1.0F, 1.0F, BTN_LEFT, true);
        TEST_CHECK(shown);
        item.dispatchPress(1.0F, 1.0F, BTN_LEFT, false);
        TEST_CHECK(!shown && itemRefreshes == 1);
      }
    }
  }

  void pixelCase(gl_test::Harness& harness) {
    const Appearance appearance;
    Node root;
    auto* widget = static_cast<WeatherBar*>(
        root.addChild(std::make_unique<WeatherBar>(appearance, WeatherOptions{.enable = true}, [] {
          return WeatherReading{.code = "113", .temp = "24°C"};
        }))
    );
    auto renderer = ii_test::makeRenderer(harness);
    const LayoutSize size = widget->measure(renderer, LayoutConstraints::unconstrained());
    // 10 px on each side of the symbol, 5 px and the text.
    TEST_CHECK(size.height == 40.0F);
    TEST_CHECK(size.width > 2.0F * WeatherBar::kSidePadding + WeatherBar::kSpacing + 20.0F);
    widget->arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = size.width, .height = size.height});
    root.setSize(size.width, size.height);
    const gl_test::Image image = harness.render(root, size.width, size.height, 1.0F);

    // Ink only between the paddings, in the layer 1 text colour, around the middle of the bar.
    float inside = 0.0F;
    float outside = 0.0F;
    for (std::uint32_t y = 0; y < image.height; ++y) {
      for (std::uint32_t x = 0; x < image.width; ++x) {
        const float a = image.at(x, y).a;
        const bool padding = static_cast<float>(x) < WeatherBar::kSidePadding - 1.0F
            || static_cast<float>(x) > size.width - WeatherBar::kSidePadding + 1.0F;
        (padding || y < 8 || y > 32 ? outside : inside) += a;
      }
    }
    TEST_CHECK(inside > 20.0F);
    TEST_NEAR(outside, 0.0F, 0.5F);
  }

} // namespace

int main() {
  mappingCase();
  optionsCase();
  widgetCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  pixelCase(harness);
  return 0;
}
