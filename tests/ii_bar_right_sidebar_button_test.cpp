// RightSidebarButton: the toggle and its text colour, the press, which indicators show, and the row's geometry with
// its padding, measured for real.

#include "dbus/network/network_types.h"
#include "ii/bar/right_sidebar_button.h"
#include "ii/kit/appearance.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <algorithm>
#include <linux/input-event-codes.h>
#include <memory>
#include <string_view>

namespace {

  using ii::bar::NotifCount;
  using ii::bar::NotifCountOptions;
  using ii::bar::NotifState;
  using ii::bar::RightSidebarButton;
  using ii::bar::XkbIndicator;
  using ii::bar::XkbState;
  using ii::kit::Appearance;

  struct Fixture {
    const Appearance appearance;
    XkbState xkb;
    NotifState notifications;
    std::unique_ptr<RightSidebarButton> button;

    Fixture() {
      button = std::make_unique<RightSidebarButton>(
          appearance, std::make_unique<XkbIndicator>(appearance, [this] { return xkb; }),
          std::make_unique<NotifCount>(appearance, NotifCountOptions{}, [this] { return notifications; })
      );
    }
  };

  bool sameColor(const Color& a, const Color& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }

  void networkIconCase() {
    NetworkState state;
    const auto icon = [&]() -> std::string_view { return ii::bar::networkIconFor(state); };
    TEST_CHECK(icon() == "signal_wifi_off");
    state.kind = NetworkConnectivity::Wired;
    state.connected = true;
    TEST_CHECK(icon() == "lan");
    state.wirelessEnabled = true;
    TEST_CHECK(icon() == "lan");
    state.connected = false;
    state.kind = NetworkConnectivity::None;
    TEST_CHECK(icon() == "wifi_find");
    state.kind = NetworkConnectivity::Wireless;
    state.resolving = true;
    TEST_CHECK(icon() == "signal_wifi_statusbar_not_connected");
    state.resolving = false;
    state.connected = true;
    state.limited = true;
    TEST_CHECK(icon() == "signal_wifi_bad");
    state.limited = false;

    // Check both sides of every strict threshold in Network.qml.
    struct Case {
      std::uint8_t strength;
      std::string_view symbol;
    };
    constexpr Case cases[]{
        {0, "signal_wifi_0_bar"},   {17, "signal_wifi_0_bar"},  {18, "network_wifi_1_bar"}, {33, "network_wifi_1_bar"},
        {34, "network_wifi_2_bar"}, {50, "network_wifi_2_bar"}, {51, "network_wifi_3_bar"}, {67, "network_wifi_3_bar"},
        {68, "network_wifi"},       {83, "network_wifi"},       {84, "signal_wifi_4_bar"},  {100, "signal_wifi_4_bar"},
    };
    for (const auto& test : cases) {
      state.signalStrength = test.strength;
      TEST_CHECK(icon() == test.symbol);
    }
  }

  void stateCase() {
    Fixture f;
    RightSidebarButton& button = *f.button;
    TEST_CHECK(!button.toggled());
    TEST_CHECK(sameColor(button.textColor(), f.appearance.colors().colOnLayer0));
    TEST_CHECK(button.network().visible());
    TEST_CHECK(button.network().text() == "signal_wifi_off");
    TEST_CHECK(sameColor(button.network().color(), button.textColor()));
    NetworkState wired;
    wired.kind = NetworkConnectivity::Wired;
    wired.connected = true;
    button.setNetwork(wired);
    TEST_CHECK(button.network().text() == "lan");
    button.setOpen(true);
    TEST_CHECK(sameColor(button.network().color(), button.textColor()));
    TEST_CHECK(button.toggled());
    TEST_CHECK(sameColor(button.textColor(), f.appearance.m3colors().onSecondaryContainer));
    button.setOpen(false);

    // The press toggles the sidebar.
    int toggles = 0;
    button.setOnToggle([&] { ++toggles; });
    button.dispatchPress(3.0F, 3.0F, BTN_LEFT, true);
    button.dispatchPress(3.0F, 3.0F, BTN_LEFT, false);
    TEST_CHECK(toggles == 1);

    // The indicators show as their state says: the layout with more than one, the count while silent or unread.
    TEST_CHECK(!button.xkb().visible());
    TEST_CHECK(!button.notifications().visible());
    f.xkb = {.active = true, .code = "us"};
    button.xkb().refresh();
    f.notifications = {.silent = false, .unread = 2};
    button.notifications().refresh();
    button.indicatorsChanged();
    TEST_CHECK(button.xkb().visible());
    TEST_CHECK(button.notifications().visible());
    f.notifications = {};
    button.notifications().refresh();
    button.indicatorsChanged();
    TEST_CHECK(!button.notifications().visible());
  }

  void geometryCase(gl_test::Harness& harness) {
    auto renderer = ii_test::makeRenderer(harness);
    Fixture f;
    RightSidebarButton& button = *f.button;
    const auto measure = [&] { return button.measure(renderer, LayoutConstraints::unconstrained()); };

    // With no layout or notification, the network symbol still gives the button a hit area.
    const LayoutSize networkOnly = measure();
    TEST_CHECK(networkOnly.width > 20.0F && networkOnly.height > 10.0F);

    f.xkb = {.active = true, .code = "us"};
    button.xkb().refresh();
    button.indicatorsChanged();
    const LayoutSize withLayout = measure();
    const LayoutSize code = button.xkb().measure(renderer, LayoutConstraints::unconstrained());
    TEST_CHECK(code.width > 0.0F);
    TEST_NEAR(withLayout.width, code.width + 15.0F + networkOnly.width, 0.01F);
    TEST_NEAR(withLayout.height, std::max(code.height + 10.0F, networkOnly.height), 0.01F);

    // Visible indicators are 15 px apart.
    f.notifications = {.silent = true, .unread = 0};
    button.notifications().refresh();
    button.indicatorsChanged();
    const LayoutSize all = measure();
    const LayoutSize bell = button.notifications().measure(renderer, LayoutConstraints::unconstrained());
    TEST_NEAR(all.width, withLayout.width + 15.0F + bell.width, 0.01F);

    // Laid out at its size, the row is centred and each indicator centred across it.
    button.arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = all.width, .height = all.height});
    TEST_NEAR(button.xkb().x(), 0.0F, 0.01F);
    TEST_NEAR(button.notifications().x(), code.width + 15.0F, 0.01F);
    TEST_NEAR(button.network().x(), button.notifications().x() + bell.width + 15.0F, 0.01F);
  }

} // namespace

int main() {
  networkIconCase();
  stateCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  geometryCase(harness);
  return 0;
}
