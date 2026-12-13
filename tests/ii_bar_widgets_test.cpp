// BarWidgets: the widgets placed in a real BarScene as BarContent.qml places them, the shortened forms, the options,
// and the service changes reaching the widgets of a live scene (the legacy state, the panel proxy) and stopping when
// the scene goes.

#include "core/timer_manager.h"
#include "core_bridge/weather_store.h"
#include "ii/bar/active_window.h"
#include "ii/bar/bar_scene.h"
#include "ii/bar/bar_widgets.h"
#include "ii/bar/right_sidebar_button.h"
#include "ii/bar/side_area.h"
#include "ii/bar/sys_tray_host.h"
#include "ii/bar/workspaces.h"
#include "ii/kit/appearance.h"
#include "ii/kit/bar_group.h"
#include "ii/legacy_panel_proxy.h"
#include "ii/legacy_state.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <chrono>
#include <cstddef>
#include <linux/input-event-codes.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <vector>
#include <wayland-client-protocol.h>

namespace {

  using ii::bar::BarOptions;
  using ii::bar::BarPanel;
  using ii::bar::BarScene;
  using ii::bar::BarWidgets;
  using ii::kit::Appearance;
  using Argv = std::vector<std::string>;

  constexpr float kSurfaceWidth = 1920.0F;

  template <typename Widget> Widget* find(const std::vector<std::unique_ptr<Node>>& nodes) {
    for (const auto& node : nodes) {
      if (auto* widget = dynamic_cast<Widget*>(node.get()); widget != nullptr) {
        return widget;
      }
    }
    return nullptr;
  }

  template <typename Widget> Widget* findDeep(Node& root) {
    if (auto* widget = dynamic_cast<Widget*>(&root); widget != nullptr) {
      return widget;
    }
    for (const auto& child : root.children()) {
      if (auto* widget = findDeep<Widget>(*child); widget != nullptr) {
        return widget;
      }
    }
    return nullptr;
  }

  template <typename Widget> std::size_t indexOf(const std::vector<std::unique_ptr<Node>>& nodes) {
    for (std::size_t i = 0; i < nodes.size(); ++i) {
      if (dynamic_cast<Widget*>(nodes[i].get()) != nullptr) {
        return i;
      }
    }
    return nodes.size();
  }

  struct Services {
    ii::LegacyState legacy;
    noctalia::core_bridge::WeatherStore weather;
    std::vector<Argv> calls;
    ii::LegacyPanelProxy panels{legacy, [this](const Argv& argv) {
                                  calls.push_back(argv);
                                  return true;
                                }};

    ii::bar::BarWidgetServices widgetServices() {
      ii::bar::BarWidgetServices services;
      services.legacyState = &legacy;
      services.panels = &panels;
      services.weather = &weather;
      services.launchWeatherNotification = [this](const Argv& argv) {
        calls.push_back(argv);
        return true;
      };
      return services;
    }
  };

  // A scene filled and laid out the way BarPanel does it.
  struct Scene {
    BarScene scene;
    BarOptions options;

    explicit Scene(const Appearance& appearance) : scene(appearance) {}

    void populate(Renderer& renderer, BarWidgets& widgets, float outputWidth, bool created) {
      widgets.populate(
          BarPanel::SceneContext{
              .output = nullptr,
              .slots = scene.slots(),
              .options = options,
              .outputWidth = outputWidth,
              .created = created,
          }
      );
      scene.configure(renderer, options, kSurfaceWidth, outputWidth);
    }
  };

  void configCase() {
    const Appearance appearance;
    BarWidgets widgets(appearance, nullptr);
    TEST_CHECK(widgets.liveScenes() == 0);
    // The defaults change nothing; a widget option does, once.
    TEST_CHECK(!widgets.setConfig(nlohmann::json::object()));
    const auto weatherOn = nlohmann::json::parse(R"({"bar": {"weather": {"enable": true}}})");
    TEST_CHECK(widgets.setConfig(weatherOn));
    TEST_CHECK(!widgets.setConfig(weatherOn));
    TEST_CHECK(widgets.setConfig(nlohmann::json::parse(R"({"battery": {"low": 30}})")));
    TEST_CHECK(widgets.setConfig(nlohmann::json::parse(R"({"bar": {"utilButtons": {"showColorPicker": true}}})")));
    // Service changes without a scene reach nobody.
    widgets.onPowerChanged();
    widgets.onMediaChanged();
    widgets.onKeyboardLayoutChanged();
    widgets.onUtilitiesChanged();
    widgets.onWeatherChanged();
    widgets.onAudioChanged();
    widgets.onBluetoothChanged();
  }

  bool wheel(InputArea& area, int notches) {
    return area.dispatchAxis(
        10.0F, 10.0F, WL_POINTER_AXIS_VERTICAL_SCROLL, WL_POINTER_AXIS_SOURCE_WHEEL, 15.0 * notches, notches,
        120 * notches, static_cast<float>(notches)
    );
  }

  Argv ipc(const char* target, const char* function) {
    return Argv{"qs", "-c", "ii-legacy", "ipc", "call", target, function};
  }

  void areasCase() {
    // BarContent.qml's MouseAreas: the side areas and the right centre group, wired to the legacy shell.
    const Appearance appearance;
    Services services;
    BarWidgets widgets(appearance, nullptr, services.widgetServices());
    auto scene = std::make_unique<BarScene>(appearance);
    const BarOptions options;
    widgets.populate(
        BarPanel::SceneContext{
            .output = nullptr, .slots = scene->slots(), .options = options, .outputWidth = 1920.0F, .created = true
        }
    );
    const ii::bar::BarSlots slots = scene->slots();
    auto* leftButton = find<ii::bar::LeftSidebarButton>(slots.left->children());
    auto* rightButton = findDeep<ii::bar::RightSidebarButton>(*slots.right);
    TEST_CHECK(leftButton != nullptr && rightButton != nullptr);

    // A left press on an area (or on the right centre group) toggles its sidebar; other buttons do nothing.
    slots.left->dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    slots.left->dispatchPress(5.0F, 5.0F, BTN_LEFT, false);
    slots.right->dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    slots.rightCenterArea->dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    slots.rightCenterArea->dispatchPress(5.0F, 5.0F, BTN_LEFT, false);
    slots.rightCenterArea->dispatchPress(5.0F, 5.0F, BTN_RIGHT, true);
    TEST_CHECK(services.calls.size() == 3);
    TEST_CHECK(services.calls[0] == ipc("sidebarLeft", "open"));
    TEST_CHECK(services.calls[1] == ipc("sidebarRight", "open"));
    TEST_CHECK(services.calls[2] == ipc("sidebarRight", "open"));
    TEST_CHECK(services.legacy.set("sidebarRightOpen", "true").ok);
    slots.rightCenterArea->dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    TEST_CHECK(services.calls.back() == ipc("sidebarRight", "close"));
    services.calls.clear();

    // The left wheel steps the brightness through the legacy shell, one call a notch, paced: the second notch waits
    // its turn.
    const auto drainTimers = [] {
      for (std::size_t i = 0; i <= ii::bar::ScrollStepPacer::kMaxQueued + 1; ++i) {
        std::this_thread::sleep_for(ii::bar::ScrollStepPacer::kInterval + std::chrono::milliseconds(5));
        TimerManager::instance().tick();
      }
    };
    TEST_CHECK(wheel(*slots.left, -1));
    TEST_CHECK(wheel(*slots.left, 1));
    TEST_CHECK(services.calls.size() == 1);
    drainTimers();
    TEST_CHECK(services.calls.size() == 2);
    TEST_CHECK(services.calls[0] == ipc("brightness", "increment"));
    TEST_CHECK(services.calls[1] == ipc("brightness", "decrement"));
    services.calls.clear();

    // A free-spinning wheel: 200 notches, both ways, in one burst. One qs process goes at once, at most kMaxQueued
    // follow one per interval, in the order the notches came.
    std::vector<Argv> expected;
    for (int i = 0; i < 200; ++i) {
      const int notch = (i % 4 == 3) ? 1 : -1;
      TEST_CHECK(wheel(*slots.left, notch));
      if (expected.size() <= ii::bar::ScrollStepPacer::kMaxQueued) {
        expected.push_back(ipc("brightness", notch < 0 ? "increment" : "decrement"));
      }
    }
    TEST_CHECK(services.calls.size() == 1);
    drainTimers();
    TEST_CHECK(services.calls == expected);
    // Its movedAway has nothing to close.
    services.calls.clear();
    slots.left->setContainsPointer(true);
    TEST_CHECK(wheel(*slots.left, 1));
    slots.left->setContainsPointer(false);
    TEST_CHECK(services.calls.size() == 1);
    services.calls.clear();

    // The right wheel needs the audio service (absent here); moving away after it closes the volume OSD.
    slots.right->setContainsPointer(true);
    TEST_CHECK(wheel(*slots.right, 1));
    TEST_CHECK(services.calls.empty());
    slots.right->pointerMoved(40.0F, 10.0F);
    TEST_CHECK(services.calls.size() == 1 && services.calls[0] == ipc("osdVolume", "hide"));
    services.calls.clear();

    // The areas' hover reaches their sidebar buttons.
    TEST_CHECK(rightButton->areaHovered() && !leftButton->areaHovered());
    slots.right->setContainsPointer(false);
    slots.left->setContainsPointer(true);
    TEST_CHECK(!rightButton->areaHovered() && leftButton->areaHovered());
    slots.left->setContainsPointer(false);
    TEST_CHECK(services.calls.empty());

    // The hints: brightness on the left follows the pushed gamma, volume on the right.
    TEST_CHECK(slots.left->hint().icon() == "light_mode");
    TEST_CHECK(slots.left->hint().tooltipText() == "Scroll to change brightness");
    TEST_CHECK(services.legacy.set("hyprsunsetGamma", "80").ok);
    TEST_CHECK(slots.left->hint().icon() == "wb_twilight");
    TEST_CHECK(slots.right->hint().icon() == "volume_up");
    TEST_CHECK(slots.right->hint().tooltipText() == "Scroll to change volume");

    // After 500 ms over a hint its tooltip goes up through the bar's tooltip host (no popup without a compositor),
    // anchored on the hint; leaving takes it down.
    const auto hoverHint = [](ii::bar::ScrollHint& hint) {
      hint.dispatchEnter(1.0F, 1.0F);
      std::this_thread::sleep_for(std::chrono::milliseconds(ii::bar::ScrollHint::kTooltipDelayMs + 50));
      TimerManager::instance().tick();
    };
    ii::bar::ScrollHint& volumeHint = slots.right->hint();
    hoverHint(volumeHint);
    TEST_CHECK(volumeHint.tooltipShown());
    TEST_CHECK(widgets.tray().tooltipItem() == &volumeHint);
    TEST_CHECK(widgets.tray().tooltipText() == "Scroll to change volume");
    volumeHint.dispatchLeave();
    TEST_CHECK(widgets.tray().tooltipItem() == nullptr);
    // The scene going with a hint's tooltip up takes the tooltip with it.
    hoverHint(slots.left->hint());
    TEST_CHECK(widgets.tray().tooltipItem() == &slots.left->hint());
    TEST_CHECK(widgets.tray().tooltipText() == "Scroll to change brightness");
    scene.reset();
    TEST_CHECK(widgets.tray().tooltipItem() == nullptr);
  }

  void placementCase(gl_test::Harness& harness) {
    auto renderer = ii_test::makeRenderer(harness);
    const Appearance appearance;
    Services services;
    BarWidgets widgets(appearance, nullptr, services.widgetServices());
    auto scene = std::make_unique<Scene>(appearance);
    scene->populate(renderer, widgets, 1920.0F, true);
    const ii::bar::BarSlots slots = scene->scene.slots();
    TEST_CHECK(widgets.liveScenes() == 1);

    // Left: the sidebar button screenRounding in and centred; the active window 10 px after it, laid out in the room
    // the section has.
    auto* leftButton = find<ii::bar::LeftSidebarButton>(slots.left->children());
    auto* activeWindow = find<ii::bar::ActiveWindow>(slots.left->children());
    TEST_CHECK(leftButton != nullptr && activeWindow != nullptr);
    TEST_CHECK(leftButton->visible());
    TEST_CHECK(leftButton->x() == 23.0F);
    TEST_NEAR(leftButton->y(), (40.0F - 29.5F) / 2.0F, 0.01F);
    TEST_NEAR(activeWindow->x(), 23.0F + 29.5F + 10.0F, 0.01F);
    TEST_CHECK(activeWindow->width() > 0.0F);
    TEST_NEAR(activeWindow->width(), slots.left->width() - activeWindow->x() - 23.0F, 0.01F);

    // Left centre: resources then media; middle: workspaces; right centre: clock, utility buttons, battery.
    const auto& leftCenter = slots.leftCenter->items();
    TEST_CHECK(leftCenter.size() == 2);
    TEST_CHECK(indexOf<ii::bar::ResourcesWidget>(leftCenter) == 0);
    TEST_CHECK(indexOf<ii::bar::MediaWidget>(leftCenter) == 1);
    TEST_CHECK(find<ii::bar::Workspaces>(slots.middleCenter->items()) != nullptr);
    const auto& rightCenter = slots.rightCenter->items();
    TEST_CHECK(rightCenter.size() == 3);
    TEST_CHECK(indexOf<ii::bar::ClockWidget>(rightCenter) == 0);
    TEST_CHECK(indexOf<ii::bar::UtilButtons>(rightCenter) == 1);
    TEST_CHECK(indexOf<ii::bar::BatteryWidget>(rightCenter) == 2);
    auto* utilButtons = find<ii::bar::UtilButtons>(rightCenter);
    auto* battery = find<ii::bar::BatteryWidget>(rightCenter);
    TEST_CHECK(utilButtons->visible());
    // No UPower: no battery.
    TEST_CHECK(!battery->shown());

    // Right: the sidebar button screenRounding in from the right end, centred; the weather group off by default.
    auto* rightButton = findDeep<ii::bar::RightSidebarButton>(*slots.right);
    auto* weather = findDeep<ii::bar::WeatherBar>(*slots.right);
    auto* weatherGroup = findDeep<ii::kit::BarGroup>(*slots.right);
    TEST_CHECK(rightButton != nullptr && weather != nullptr && weatherGroup != nullptr);
    TEST_NEAR(rightButton->x() + rightButton->width(), slots.right->width() - 23.0F, 0.01F);
    TEST_NEAR(rightButton->y() + rightButton->height() / 2.0F, 20.0F, 0.01F);
    TEST_CHECK(!weatherGroup->visible());

    // Weather on: its group sits 4 px in from the section's left end, centred on the bar.
    TEST_CHECK(widgets.setConfig(nlohmann::json::parse(R"({"bar": {"weather": {"enable": true}}})")));
    scene->populate(renderer, widgets, 1920.0F, false);
    TEST_CHECK(weatherGroup->visible());
    TEST_CHECK(weatherGroup->x() == 4.0F);
    TEST_CHECK(weatherGroup->height() == 40.0F);
    TEST_CHECK(weather->width() > 20.0F);
    // A closed store rejects the refresh. The click must not promise a fetch.
    weather->dispatchPress(2.0F, 2.0F, BTN_RIGHT, true);
    weather->dispatchPress(2.0F, 2.0F, BTN_RIGHT, false);
    TEST_CHECK(services.calls.empty());
    // Populating again adds nothing.
    TEST_CHECK(slots.leftCenter->items().size() == 2 && slots.rightCenter->items().size() == 3);
    TEST_CHECK(widgets.liveScenes() == 1);

    // The legacy state reaches the scene: the notification count shows, the sidebars toggle their buttons.
    TEST_CHECK(!rightButton->notifications().visible());
    TEST_CHECK(services.legacy.set("notifUnread", "3").ok);
    TEST_CHECK(rightButton->notifications().visible());
    TEST_CHECK(services.legacy.set("sidebarLeftOpen", "true").ok);
    TEST_CHECK(leftButton->toggled() && !rightButton->toggled());
    TEST_CHECK(services.legacy.set("sidebarRightOpen", "true").ok);
    TEST_CHECK(rightButton->toggled());

    // The buttons ask the panel proxy, which resolves the toggle from the pushed state.
    leftButton->dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    rightButton->dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    TEST_CHECK(services.calls.size() == 2);
    TEST_CHECK(services.calls[0] == (Argv{"qs", "-c", "ii-legacy", "ipc", "call", "sidebarLeft", "close"}));
    TEST_CHECK(services.calls[1] == (Argv{"qs", "-c", "ii-legacy", "ipc", "call", "sidebarRight", "close"}));

    // Hiding the bar stops the polling of resources and media; showing it starts it again.
    auto* resources = find<ii::bar::ResourcesWidget>(slots.leftCenter->items());
    auto* mediaWidget = find<ii::bar::MediaWidget>(slots.leftCenter->items());
    TEST_CHECK(resources->pollingEnabled() && mediaWidget->pollingEnabled());
    widgets.setSceneHidden(slots, true);
    TEST_CHECK(!resources->pollingEnabled() && !mediaWidget->pollingEnabled());
    widgets.setSceneHidden(slots, false);
    TEST_CHECK(resources->pollingEnabled() && mediaWidget->pollingEnabled());

    // The shortened form: no active window, no utility buttons; the date stays.
    scene->populate(renderer, widgets, 1100.0F, false);
    TEST_CHECK(!activeWindow->shown());
    TEST_CHECK(!utilButtons->visible());
    auto* clock = find<ii::bar::ClockWidget>(rightCenter);
    TEST_CHECK(clock->showDate());
    auto* media = find<ii::bar::MediaWidget>(leftCenter);
    TEST_CHECK(media->shown());
    // The hella-shortened form: no media, no date either.
    scene->populate(renderer, widgets, 900.0F, false);
    TEST_CHECK(!media->shown());
    TEST_CHECK(!clock->showDate());
    // A bar that is not verbose has no utility buttons even at full width.
    scene->options.verbose = false;
    scene->populate(renderer, widgets, 1920.0F, false);
    TEST_CHECK(activeWindow->shown());
    TEST_CHECK(!utilButtons->visible());
    TEST_CHECK(!clock->showDate());

    // Without any of the left sidebars the button goes and the active window takes its place.
    TEST_CHECK(widgets.setConfig(nlohmann::json::parse(R"({"policies": {"ai": 0, "weeb": 0}})")));
    scene->options.verbose = true;
    scene->populate(renderer, widgets, 1920.0F, false);
    TEST_CHECK(!leftButton->visible());
    TEST_NEAR(activeWindow->x(), 33.0F, 0.01F);

    // The scene goes, and with it the subscription.
    scene.reset();
    TEST_CHECK(widgets.liveScenes() == 0);
    TEST_CHECK(services.legacy.set("notifUnread", "4").ok);
  }

} // namespace

int main() {
  configCase();
  areasCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  placementCase(harness);
  return 0;
}
