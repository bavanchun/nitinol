// RightSidebarButton: the toggle and its text colour, the press, which indicators show (mute, Bluetooth, keyboard
// layout, notifications, network), the side area's hover, the Revealer and colour animations, and the row's geometry
// with its padding, measured for real.

#include "dbus/bluetooth/bluetooth_service.h"
#include "dbus/network/network_types.h"
#include "ii/bar/right_sidebar_button.h"
#include "ii/kit/appearance.h"
#include "pipewire/pipewire_service.h"
#include "render/animation/animation_manager.h"
#include "render/core/renderer.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <algorithm>
#include <linux/input-event-codes.h>
#include <memory>
#include <string_view>
#include <vector>

namespace {

  using ii::bar::AudioMute;
  using ii::bar::BluetoothIndicator;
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

  AudioNode node(std::uint32_t id, bool isDefault, bool muted) {
    AudioNode result;
    result.id = id;
    result.isDefault = isDefault;
    result.muted = muted;
    return result;
  }

  void audioMuteCase() {
    AudioState state;
    TEST_CHECK(ii::bar::audioMuteFrom(state) == AudioMute{});
    // Only the default output and input count.
    state.sinks = {node(1, false, true), node(2, true, true)};
    state.sources = {node(3, false, true), node(4, true, false)};
    TEST_CHECK((ii::bar::audioMuteFrom(state) == AudioMute{.speaker = true, .mic = false}));
    state.sinks = {node(1, false, true)};
    state.sources = {node(4, true, true)};
    TEST_CHECK((ii::bar::audioMuteFrom(state) == AudioMute{.speaker = false, .mic = true}));
  }

  void bluetoothCase() {
    BluetoothState state;
    std::vector<BluetoothDeviceInfo> devices;
    TEST_CHECK(ii::bar::bluetoothIndicatorFrom(state, devices) == BluetoothIndicator{});
    state.adapterPresent = true;
    TEST_CHECK((ii::bar::bluetoothIndicatorFrom(state, devices) == BluetoothIndicator{.available = true}));
    state.powered = true;
    devices.resize(2);
    devices[0].paired = true;
    TEST_CHECK(
        (ii::bar::bluetoothIndicatorFrom(state, devices) == BluetoothIndicator{.available = true, .enabled = true})
    );
    devices[1].connected = true;
    TEST_CHECK(ii::bar::bluetoothIndicatorFrom(state, devices).connected);

    const auto icon = [](BluetoothIndicator indicator) {
      return std::string_view(ii::bar::bluetoothIconFor(indicator));
    };
    TEST_CHECK(icon({}) == "bluetooth_disabled");
    TEST_CHECK(icon({.available = true, .enabled = true}) == "bluetooth");
    TEST_CHECK(icon({.available = true, .enabled = true, .connected = true}) == "bluetooth_connected");
    // A connected device wins over the power state, as in BarContent.qml.
    TEST_CHECK(icon({.available = true, .connected = true}) == "bluetooth_connected");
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

    // The mute symbols show while muted; Bluetooth while there is an adapter.
    TEST_CHECK(!button.speakerMuted().visible() && !button.micMuted().visible());
    TEST_CHECK(button.speakerMuted().text() == "volume_off" && button.micMuted().text() == "mic_off");
    button.setMuted({.speaker = true, .mic = false});
    TEST_CHECK(button.speakerMuted().visible() && !button.micMuted().visible());
    button.setMuted({.speaker = false, .mic = true});
    TEST_CHECK(!button.speakerMuted().visible() && button.micMuted().visible());
    TEST_CHECK(!button.bluetooth().visible());
    button.setBluetooth({.available = true, .enabled = true});
    TEST_CHECK(button.bluetooth().visible() && button.bluetooth().text() == "bluetooth");
    button.setBluetooth({});
    TEST_CHECK(!button.bluetooth().visible());

    // Every indicator follows the toggle's text colour.
    button.setOpen(true);
    TEST_CHECK(sameColor(button.micMuted().color(), f.appearance.m3colors().onSecondaryContainer));
    TEST_CHECK(sameColor(button.bluetooth().color(), f.appearance.m3colors().onSecondaryContainer));
    button.setOpen(false);

    // The side area's hover gives the idle button the layer 1 hover colour.
    TEST_NEAR(button.backgroundColor().a, 0.0F, 0.0F);
    button.setAreaHovered(true);
    TEST_CHECK(button.areaHovered());
    TEST_CHECK(sameColor(button.backgroundColor(), f.appearance.colors().colLayer1Hover));
    button.setAreaHovered(false);
    TEST_NEAR(button.backgroundColor().a, 0.0F, 0.0F);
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
    const Node* bellBox = button.notifications().parent();
    TEST_NEAR(bellBox->x(), code.width + 15.0F, 0.01F);
    TEST_NEAR(bellBox->width(), bell.width, 0.01F);
    TEST_NEAR(button.network().x(), bellBox->x() + bell.width + 15.0F, 0.01F);

    // The mute symbols lead the row, each followed by 15 px; Bluetooth trails the network, 15 px after it.
    const auto glyph = [&](const ii::kit::MaterialSymbol& symbol) {
      return renderer.measureText(symbol.text(), symbol.fontSize(), symbol.font()).width;
    };
    button.setMuted({.speaker = true, .mic = true});
    const LayoutSize muted = measure();
    TEST_NEAR(muted.width, all.width + glyph(button.speakerMuted()) + glyph(button.micMuted()) + 30.0F, 0.01F);
    button.setBluetooth({.available = true, .connected = true});
    const LayoutSize full = measure();
    TEST_NEAR(full.width, muted.width + 15.0F + glyph(button.bluetooth()), 0.01F);
    button.arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = full.width, .height = full.height});
    TEST_NEAR(button.speakerMuted().parent()->x(), 0.0F, 0.01F);
    TEST_NEAR(button.micMuted().parent()->x(), glyph(button.speakerMuted()) + 15.0F, 0.01F);
    TEST_NEAR(button.bluetooth().x(), button.network().x() + glyph(button.network()) + 15.0F, 0.01F);
  }

  void animationCase(gl_test::Harness& harness) {
    // Slowed right down: a reveal, the margin after it and the text colour have started and are nowhere near done.
    ii_test::MotionGuard slow(true, 0.01F);
    auto renderer = ii_test::makeRenderer(harness);
    Fixture f;
    AnimationManager animations;
    Node root;
    root.setAnimationManager(&animations);
    auto* button = static_cast<RightSidebarButton*>(root.addChild(std::move(f.button)));
    const auto measure = [&] { return button->measure(renderer, LayoutConstraints::unconstrained()); };
    const float before = measure().width;
    const float speaker =
        renderer
            .measureText(
                button->speakerMuted().text(), button->speakerMuted().fontSize(), button->speakerMuted().font()
            )
            .width;

    button->setMuted({.speaker = true});
    animations.tick(0.0F);
    TEST_CHECK(button->speakerMuted().visible());
    const float growing = measure().width;
    TEST_CHECK(growing > before && growing < before + speaker + 15.0F);
    // The content is clipped to the box, which is narrower than the symbol.
    TEST_CHECK(button->speakerMuted().parent()->clipChildren());
    TEST_CHECK(button->speakerMuted().parent()->width() < speaker);

    // Hiding keeps the symbol until its width is back to 0.
    button->setMuted({});
    animations.tick(0.0F);
    TEST_CHECK(button->speakerMuted().visible());

    const Color to = f.appearance.m3colors().onSecondaryContainer;
    button->setOpen(true);
    animations.tick(0.0F);
    const Color now = button->network().color();
    TEST_CHECK(!sameColor(now, to));
    TEST_CHECK(sameColor(button->textColor(), to));
  }

} // namespace

int main() {
  networkIconCase();
  audioMuteCase();
  bluetoothCase();
  stateCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  geometryCase(harness);
  animationCase(harness);
  return 0;
}
