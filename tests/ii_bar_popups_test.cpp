// BarPopups: the options, opening while the widget contains the mouse and closing when it stops (only by the scene that
// opened it), refreshing an open popup only when its data changed, the update timer, the geometry of a measured popup,
// and the popups wired into the widgets of a real BarScene: hover, and press-and-hold with bar.tooltips.clickToShow,
// including the scene going away while one is open.

#include "core_bridge/weather_store.h"
#include "ii/bar/bar_popups.h"
#include "ii/bar/bar_scene.h"
#include "ii/bar/bar_widgets.h"
#include "ii/bar/clock.h"
#include "ii/bar/resources.h"
#include "ii/bar/weather.h"
#include "ii/kit/appearance.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"
#include "wayland/wayland_connection.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace {

  using ii::bar::BarPopupKind;
  using ii::bar::BarPopupOptions;
  using ii::bar::BarPopups;
  using ii::bar::BarPopupSources;
  using ii::kit::Appearance;

  struct Fakes {
    ii::bar::BatteryPopupData battery;
    ii::bar::ClockPopupData clock{.date = "Saturday, December 13, 2026", .uptime = "1h", .todos = "No pending tasks"};
    ii::bar::ResourcesPopupData resources;
    ii::bar::WeatherPopupData weather;
    int batteryReads = 0;
    std::string stampTime;

    BarPopupSources sources() {
      return BarPopupSources{
          .battery =
              [this] {
                ++batteryReads;
                return battery;
              },
          .clock = [this] { return clock; },
          .resources = [this] { return resources; },
          .weather =
              [this](const ii::bar::WeatherStampFormats& formats) {
                stampTime = formats.time;
                return weather;
              },
      };
    }
  };

  // A widget placed in a bar the way the scene places them.
  struct Bar {
    Node root;
    Node* widget = nullptr;

    Bar() {
      root.setSize(1920.0F, 63.0F);
      auto group = std::make_unique<Node>();
      group->setPosition(1000.0F, 0.0F);
      auto item = std::make_unique<Node>();
      item->setPosition(100.0F, 0.0F);
      item->setSize(40.0F, 40.0F);
      widget = group->addChild(std::move(item));
      root.addChild(std::move(group));
    }
  };

  void optionsCase() {
    const BarPopupOptions defaults = BarPopupOptions::fromJson(nlohmann::json::object());
    TEST_CHECK(defaults.hover);
    TEST_CHECK(defaults.updateIntervalMs == 3000);
    TEST_CHECK(defaults.weatherStamp.time == "hh:mm" && defaults.weatherStamp.date == "dd/MM/yyyy");
    const BarPopupOptions set = BarPopupOptions::fromJson(
        nlohmann::json::parse(
            R"({"bar": {"tooltips": {"clickToShow": true}}, "resources": {"updateInterval": 1000},
            "time": {"format": "h:mm AP", "dateWithYearFormat": "yyyy-MM-dd"}})"
        )
    );
    TEST_CHECK(!set.hover);
    TEST_CHECK(set.updateIntervalMs == 1000);
    TEST_CHECK(set.weatherStamp.time == "h:mm AP" && set.weatherStamp.date == "yyyy-MM-dd");
    // A broken interval keeps the default rather than spinning.
    TEST_CHECK(
        BarPopupOptions::fromJson(nlohmann::json::parse(R"({"resources": {"updateInterval": 0}})")).updateIntervalMs
        == 3000
    );
  }

  void scaleCase() {
    // A 1.5 fractional output that Hyprland reports with wl_output.scale 2: the popup measures at the 1.5 its surface
    // renders at, in the output's logical size.
    WaylandOutput output;
    output.scale = 2;
    output.configuredScaleNumerator = 180;
    output.logicalWidth = 1707;
    output.logicalHeight = 1067;
    ii::bar::BarOptions options;
    options.bottom = true;
    const ii::bar::BarPopupFrame frame = ii::bar::popupFrameFor(output, options, 1920.0F);
    TEST_NEAR(frame.scale, 1.5F, 0.0F);
    TEST_NEAR(frame.layout.outputWidth, 1707.0F, 0.0F);
    TEST_NEAR(frame.layout.outputHeight, 1067.0F, 0.0F);
    TEST_CHECK(frame.layout.bottom);
    // An output without a size yet: the bar's width and no height bound; a broken scale falls back to 1.
    WaylandOutput unsized;
    unsized.configuredScaleNumerator = 0;
    const ii::bar::BarPopupFrame fallback = ii::bar::popupFrameFor(unsized, options, 1920.0F);
    TEST_NEAR(fallback.layout.outputWidth, 1920.0F, 0.0F);
    TEST_CHECK(fallback.layout.outputHeight > 1.0e30F);
    TEST_NEAR(fallback.scale, 1.0F, 0.0F);
  }

  void hoverCase() {
    const Appearance appearance;
    Fakes fakes;
    fakes.battery.health = 90.0;
    BarPopups popups(appearance, nullptr, nullptr, fakes.sources());
    Bar bar;
    const int scene = 0;
    const int otherScene = 0;
    const ii::bar::BarPopupFrame frame = popups.frameFor(nullptr, ii::bar::BarOptions{}, 1920.0F);
    TEST_NEAR(frame.layout.outputWidth, 1920.0F, 0.0F);
    TEST_NEAR(frame.layout.barHeight, 40.0F, 0.0F);

    // Hover opens with the data of the moment; nothing else is open.
    popups.setContainsMouse(BarPopupKind::Battery, &scene, frame, *bar.widget, true);
    TEST_CHECK(popups.isOpen(BarPopupKind::Battery));
    TEST_CHECK(!popups.isOpen(BarPopupKind::Clock));
    TEST_NEAR(popups.battery().data().health, 90.0, 0.0);
    TEST_CHECK(!popups.polling());

    // A refresh with the same data reads but does not rebuild; a change shows.
    const int reads = fakes.batteryReads;
    popups.refresh(BarPopupKind::Battery);
    TEST_CHECK(fakes.batteryReads == reads + 1);
    fakes.battery.health = 80.0;
    popups.refresh(BarPopupKind::Battery);
    TEST_NEAR(popups.battery().data().health, 80.0, 0.0);

    // A leave heard by another scene leaves it open; its own leave closes it.
    popups.setContainsMouse(BarPopupKind::Battery, &otherScene, frame, *bar.widget, false);
    TEST_CHECK(popups.isOpen(BarPopupKind::Battery));
    popups.setContainsMouse(BarPopupKind::Battery, &scene, frame, *bar.widget, false);
    TEST_CHECK(!popups.isOpen(BarPopupKind::Battery));
    // A closed popup does not read its source.
    const int closedReads = fakes.batteryReads;
    popups.refresh(BarPopupKind::Battery);
    TEST_CHECK(fakes.batteryReads == closedReads);

    // The clock and resources poll while either is open.
    popups.setContainsMouse(BarPopupKind::Clock, &scene, frame, *bar.widget, true);
    TEST_CHECK(popups.polling());
    TEST_CHECK(popups.clock().data().uptime == "1h");
    popups.setContainsMouse(BarPopupKind::Resources, &scene, frame, *bar.widget, true);
    popups.setContainsMouse(BarPopupKind::Clock, &scene, frame, *bar.widget, false);
    TEST_CHECK(popups.polling());
    fakes.resources.cpu = 0.5;
    popups.refresh(BarPopupKind::Resources);
    TEST_NEAR(popups.resources().data().cpu, 0.5, 0.0);
    popups.setContainsMouse(BarPopupKind::Resources, &scene, frame, *bar.widget, false);
    TEST_CHECK(!popups.polling());

    // The weather reads with the configured stamp formats.
    popups.setOptions(BarPopupOptions::fromJson(nlohmann::json::parse(R"({"time": {"format": "HH:mm"}})")));
    fakes.weather.city = "Hanoi";
    popups.setContainsMouse(BarPopupKind::Weather, &scene, frame, *bar.widget, true);
    TEST_CHECK(popups.weather().data().city == "Hanoi");
    TEST_CHECK(fakes.stampTime == "HH:mm");

    // The scene going away closes what it opened, and only that.
    popups.setContainsMouse(BarPopupKind::Clock, &otherScene, frame, *bar.widget, true);
    popups.closeOwnedBy(&scene);
    TEST_CHECK(!popups.isOpen(BarPopupKind::Weather));
    TEST_CHECK(popups.isOpen(BarPopupKind::Clock));

    // Switching to clickToShow closes what hover opened. The widgets decide when they contain the mouse (a held
    // press then), so a popup still opens on their word.
    popups.setOptions(
        BarPopupOptions::fromJson(nlohmann::json::parse(R"({"bar": {"tooltips": {"clickToShow": true}}})"))
    );
    TEST_CHECK(!popups.isOpen(BarPopupKind::Clock));
    TEST_CHECK(!popups.polling());
    popups.setContainsMouse(BarPopupKind::Battery, &scene, frame, *bar.widget, true);
    TEST_CHECK(popups.isOpen(BarPopupKind::Battery));
    // Other options change under an open popup without closing it; switching back to hover closes it.
    popups.setOptions(
        BarPopupOptions::fromJson(
            nlohmann::json::parse(
                R"({"bar": {"tooltips": {"clickToShow": true}}, "resources": {"updateInterval": 500}})"
            )
        )
    );
    TEST_CHECK(popups.isOpen(BarPopupKind::Battery));
    popups.setOptions(BarPopupOptions::fromJson(nlohmann::json::object()));
    TEST_CHECK(!popups.isOpen(BarPopupKind::Battery));

    // Without sources the popups show the QML's defaults.
    BarPopups empty(appearance, nullptr, nullptr, BarPopupSources{});
    empty.setContainsMouse(BarPopupKind::Resources, &scene, frame, *bar.widget, true);
    TEST_CHECK(empty.resources().data() == ii::bar::ResourcesPopupData{});
  }

  void geometryCase(gl_test::Harness& harness) {
    const Appearance appearance;
    Fakes fakes;
    fakes.battery = {.chargeState = 2, .energyRate = 10.0, .timeToEmpty = 3600, .timeToFull = 0, .health = 95.0};
    // A render context but no Wayland connection: measured and placed, not shown.
    BarPopups popups(appearance, nullptr, &harness.context, fakes.sources());
    Bar bar;
    const int scene = 0;
    const ii::bar::BarPopupFrame frame = popups.frameFor(nullptr, ii::bar::BarOptions{}, 1920.0F);
    popups.setContainsMouse(BarPopupKind::Battery, &scene, frame, *bar.widget, true);
    const auto& placement = popups.battery().host().placement();
    TEST_CHECK(placement.has_value());
    // StyledPopup.qml: under the bar, the card centred on the widget (at 1100..1140) less one elevation margin.
    TEST_CHECK(placement->marginTop == 40);
    TEST_CHECK(placement->cardWidth > 100.0F);
    TEST_NEAR(
        static_cast<float>(placement->marginLeft), std::round(1100.0F + (40.0F - placement->cardWidth) / 2.0F), 0.5F
    );
    TEST_CHECK(placement->width == static_cast<std::uint32_t>(std::ceil(placement->cardWidth + 20.0F)));

    // A bottom bar opens the popup above it.
    ii::bar::BarOptions bottom;
    bottom.bottom = true;
    popups.setContainsMouse(BarPopupKind::Battery, &scene, frame, *bar.widget, false);
    popups.setContainsMouse(
        BarPopupKind::Battery, &scene, popups.frameFor(nullptr, bottom, 1920.0F), *bar.widget, true
    );
    TEST_CHECK(popups.battery().host().placement()->marginBottom == 40);
    // Hidden: no stale geometry.
    popups.setContainsMouse(BarPopupKind::Battery, &scene, frame, *bar.widget, false);
    TEST_CHECK(!popups.battery().host().placement().has_value());
  }

  void widgetsCase(gl_test::Harness& harness) {
    // The clock popup reads the to-do list off the environment: point it somewhere empty.
    TEST_CHECK(setenv("XDG_STATE_HOME", "/nonexistent-ii-popups-test", 1) == 0);
    auto renderer = ii_test::makeRenderer(harness);
    const Appearance appearance;
    noctalia::core_bridge::WeatherStore weather;
    ii::bar::BarWidgetServices services;
    services.weather = &weather;
    // Measured, not shown: no Wayland connection.
    services.renderContext = &harness.context;
    ii::bar::BarWidgets widgets(appearance, nullptr, services);
    TEST_CHECK(widgets.setConfig(nlohmann::json::parse(R"({"bar": {"weather": {"enable": true}}})")));

    auto scene = std::make_unique<ii::bar::BarScene>(appearance);
    const ii::bar::BarOptions options;
    const auto populate = [&] {
      widgets.populate(
          ii::bar::BarPanel::SceneContext{
              .output = nullptr, .slots = scene->slots(), .options = options, .outputWidth = 1920.0F, .created = false
          }
      );
      scene->configure(renderer, options, 1920.0F, 1920.0F);
    };
    populate();
    const ii::bar::BarSlots slots = scene->slots();

    ii::bar::ClockWidget* clock = nullptr;
    for (const auto& item : slots.rightCenter->items()) {
      clock = clock != nullptr ? clock : dynamic_cast<ii::bar::ClockWidget*>(item.get());
    }
    ii::bar::ResourcesWidget* resources = nullptr;
    for (const auto& item : slots.leftCenter->items()) {
      resources = resources != nullptr ? resources : dynamic_cast<ii::bar::ResourcesWidget*>(item.get());
    }
    TEST_CHECK(clock != nullptr && resources != nullptr);

    // Hovering a widget opens its popup; leaving closes it.
    clock->dispatchEnter(2.0F, 2.0F);
    TEST_CHECK(widgets.popups().isOpen(BarPopupKind::Clock));
    TEST_CHECK(widgets.popups().clock().data().todos == "No pending tasks");
    TEST_CHECK(!widgets.popups().clock().data().uptime.empty());
    // The clock sits in the right centre group, which its input area holds at its own origin: the popup is centred
    // on the clock's place in the scene, not on its place in the group.
    TEST_CHECK(slots.rightCenter->parent() == slots.rightCenterArea);
    TEST_CHECK(slots.rightCenter->x() == 0.0F && slots.rightCenterArea->x() > 900.0F);
    const auto expectMarginLeft = [](const Node& widget, const ii::kit::PopupPlacement& placement) {
      float x = 0.0F;
      float y = 0.0F;
      Node::absolutePosition(&widget, x, y);
      // Kept on the 1920 px output.
      return std::min(
          std::round(x + (widget.width() - placement.cardWidth) / 2.0F), 1920.0F - static_cast<float>(placement.width)
      );
    };
    const auto& clockPlacement = widgets.popups().clock().host().placement();
    TEST_CHECK(clockPlacement.has_value());
    if (clockPlacement.has_value()) {
      TEST_CHECK(clockPlacement->marginTop == 40);
      TEST_NEAR(static_cast<float>(clockPlacement->marginLeft), expectMarginLeft(*clock, *clockPlacement), 0.5F);
      TEST_CHECK(static_cast<float>(clockPlacement->marginLeft) > slots.rightCenterArea->x());
    }
    clock->dispatchLeave();
    TEST_CHECK(!widgets.popups().isOpen(BarPopupKind::Clock));
    resources->dispatchEnter(2.0F, 2.0F);
    TEST_CHECK(widgets.popups().isOpen(BarPopupKind::Resources));
    // No monitor: ResourceUsage's defaults.
    TEST_CHECK(widgets.popups().resources().data() == ii::bar::ResourcesPopupData{});
    resources->dispatchLeave();

    // The weather popup reads the store: closed, so the seeds.
    ii::bar::WeatherBar* weatherBar = nullptr;
    std::vector<Node*> stack{slots.right};
    while (!stack.empty() && weatherBar == nullptr) {
      Node* node = stack.back();
      stack.pop_back();
      weatherBar = dynamic_cast<ii::bar::WeatherBar*>(node);
      for (const auto& child : node->children()) {
        stack.push_back(child.get());
      }
    }
    TEST_CHECK(weatherBar != nullptr);
    weatherBar->dispatchEnter(2.0F, 2.0F);
    TEST_CHECK(widgets.popups().isOpen(BarPopupKind::Weather));
    TEST_CHECK(widgets.popups().weather().data().temp == "--°");
    // The weather sits in the right side area, which starts after the centre row.
    const auto& weatherPlacement = widgets.popups().weather().host().placement();
    TEST_CHECK(weatherPlacement.has_value());
    if (weatherPlacement.has_value()) {
      TEST_NEAR(
          static_cast<float>(weatherPlacement->marginLeft), expectMarginLeft(*weatherBar, *weatherPlacement), 0.5F
      );
      // Centred on a widget of the right area, so the popup's middle is in that area.
      TEST_CHECK(
          static_cast<float>(weatherPlacement->marginLeft) + static_cast<float>(weatherPlacement->width) / 2.0F
          > slots.right->x()
      );
    }
    widgets.onWeatherChanged();
    TEST_CHECK(widgets.popups().isOpen(BarPopupKind::Weather));

    // The scene going away with a popup open closes it.
    scene.reset();
    TEST_CHECK(!widgets.popups().isOpen(BarPopupKind::Weather));

    // clickToShow: hovering opens nothing; the popup shows while a left press on the widget is held, hides while the
    // held pointer is outside the widget, and closes on the release.
    scene = std::make_unique<ii::bar::BarScene>(appearance);
    TEST_CHECK(widgets.setConfig(
        nlohmann::json::parse(R"({"bar": {"tooltips": {"clickToShow": true}, "weather": {"enable": true}}})")
    ));
    populate();
    clock = nullptr;
    for (const auto& item : scene->slots().rightCenter->items()) {
      clock = clock != nullptr ? clock : dynamic_cast<ii::bar::ClockWidget*>(item.get());
    }
    TEST_CHECK(clock != nullptr);
    clock->dispatchEnter(2.0F, 2.0F);
    TEST_CHECK(!widgets.popups().isOpen(BarPopupKind::Clock));
    clock->dispatchPress(2.0F, 2.0F, BTN_LEFT, true);
    TEST_CHECK(widgets.popups().isOpen(BarPopupKind::Clock));
    clock->dispatchMotion(-5.0F, 2.0F);
    TEST_CHECK(!widgets.popups().isOpen(BarPopupKind::Clock));
    clock->dispatchMotion(3.0F, 3.0F);
    TEST_CHECK(widgets.popups().isOpen(BarPopupKind::Clock));
    clock->dispatchPress(3.0F, 3.0F, BTN_LEFT, false);
    TEST_CHECK(!widgets.popups().isOpen(BarPopupKind::Clock));
    clock->dispatchLeave();
    TEST_CHECK(!widgets.popups().isOpen(BarPopupKind::Clock));

    // The weather's right press refreshes and is handed on: no popup. A left press opens it.
    weatherBar = nullptr;
    stack.assign(1, scene->slots().right);
    while (!stack.empty() && weatherBar == nullptr) {
      Node* node = stack.back();
      stack.pop_back();
      weatherBar = dynamic_cast<ii::bar::WeatherBar*>(node);
      for (const auto& child : node->children()) {
        stack.push_back(child.get());
      }
    }
    TEST_CHECK(weatherBar != nullptr);
    weatherBar->dispatchPress(2.0F, 2.0F, BTN_RIGHT, true);
    TEST_CHECK(!widgets.popups().isOpen(BarPopupKind::Weather));
    weatherBar->dispatchPress(2.0F, 2.0F, BTN_RIGHT, false);
    weatherBar->dispatchPress(2.0F, 2.0F, BTN_LEFT, true);
    TEST_CHECK(widgets.popups().isOpen(BarPopupKind::Weather));
    weatherBar->dispatchPress(2.0F, 2.0F, BTN_LEFT, false);
    TEST_CHECK(!widgets.popups().isOpen(BarPopupKind::Weather));

    // Back to hover: a press no longer matters, hovering opens again.
    TEST_CHECK(widgets.setConfig(nlohmann::json::parse(R"({"bar": {"weather": {"enable": true}}})")));
    populate();
    clock->dispatchEnter(2.0F, 2.0F);
    TEST_CHECK(widgets.popups().isOpen(BarPopupKind::Clock));
    clock->dispatchLeave();
    TEST_CHECK(!widgets.popups().isOpen(BarPopupKind::Clock));
    unsetenv("XDG_STATE_HOME");
  }

} // namespace

int main() {
  optionsCase();
  scaleCase();
  hoverCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  geometryCase(harness);
  widgetsCase(harness);
  return 0;
}
