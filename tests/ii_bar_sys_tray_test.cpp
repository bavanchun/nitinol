// SysTray: the tray options, the pinned/overflow split, tooltips and pinning (TrayService.qml), the menu helpers, the
// host's actions over a fake tray service, the tray widget and its items over fake hooks, the icons drawn for real
// (monochrome or not), and the tray's place in the bar's right section.

#include "ii/bar/bar_scene.h"
#include "ii/bar/bar_widgets.h"
#include "ii/bar/right_sidebar_button.h"
#include "ii/bar/side_area.h"
#include "ii/bar/sys_tray.h"
#include "ii/bar/sys_tray_host.h"
#include "ii/bar/sys_tray_model.h"
#include "ii/kit/appearance.h"
#include "render/scene/input_dispatcher.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <linux/input-event-codes.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <utility>
#include <vector>
#include <wayland-client-protocol.h>

namespace {

  using ii::bar::SysTray;
  using ii::bar::SysTrayHost;
  using ii::bar::SysTrayItem;
  using ii::bar::TrayOptions;
  using ii::kit::Appearance;
  using Ids = std::vector<std::string>;

  // A tray item as the service reports it: its D-Bus id, its StatusNotifierItem Id and status.
  TrayItemInfo item(std::string serviceId, std::string id, std::string status = "Active") {
    TrayItemInfo info;
    info.id = std::move(serviceId);
    info.itemName = std::move(id);
    info.status = std::move(status);
    return info;
  }

  Ids idsOf(const std::vector<TrayItemInfo>& items) {
    Ids ids;
    for (const auto& info : items) {
      ids.push_back(info.itemName);
    }
    return ids;
  }

  Ids idsOf(const std::vector<SysTrayItem*>& items) {
    Ids ids;
    for (const auto* entry : items) {
      ids.push_back(entry->item().itemName);
    }
    return ids;
  }

  void optionsCase() {
    const TrayOptions defaults = TrayOptions::fromJson(nlohmann::json::object());
    TEST_CHECK(defaults == TrayOptions{});
    // defaults/config.json.
    TEST_CHECK(defaults.monochromeIcons);
    TEST_CHECK(!defaults.showItemId);
    TEST_CHECK(defaults.invertPinnedItems);
    TEST_CHECK(defaults.pinnedItems == (Ids{"Fcitx"}));
    TEST_CHECK(defaults.filterPassive);

    const TrayOptions set = TrayOptions::fromJson(
        nlohmann::json::parse(R"({"tray": {"monochromeIcons": false,
        "showItemId": true, "invertPinnedItems": false, "pinnedItems": ["a", 3, "b", null], "filterPassive": false}})")
    );
    TEST_CHECK(!set.monochromeIcons);
    TEST_CHECK(set.showItemId);
    TEST_CHECK(!set.invertPinnedItems);
    // Only strings can match an item id.
    TEST_CHECK(set.pinnedItems == (Ids{"a", "b"}));
    TEST_CHECK(!set.filterPassive);

    // Wrong types keep the defaults; an empty list is a list.
    const TrayOptions wrong =
        TrayOptions::fromJson(nlohmann::json::parse(R"({"tray": {"monochromeIcons": 1, "pinnedItems": "Fcitx"}})"));
    TEST_CHECK(wrong == TrayOptions{});
    TEST_CHECK(TrayOptions::fromJson(nlohmann::json::parse(R"({"tray": {"pinnedItems": []}})")).pinnedItems.empty());
  }

  void splitCase() {
    const std::vector<TrayItemInfo> items{
        item(":1.1/a", "nm-applet"),
        item(":1.2/a", "Fcitx"),
        item(":1.3/a", "steam", "Passive"),
        item(":1.4/a", "blueman", "NeedsAttention"),
    };
    // The defaults: the list is a blacklist for the bar, so Fcitx goes to the overflow menu; passive items nowhere.
    auto split = ii::bar::splitTrayItems(items, TrayOptions{});
    TEST_CHECK(idsOf(split.pinned) == (Ids{"nm-applet", "blueman"}));
    TEST_CHECK(idsOf(split.unpinned) == (Ids{"Fcitx"}));
    TEST_CHECK(ii::bar::trayItemShownPinned(split, "nm-applet"));
    TEST_CHECK(!ii::bar::trayItemShownPinned(split, "Fcitx"));
    TEST_CHECK(!ii::bar::trayItemShownPinned(split, "steam"));

    // Not inverted: the list is what the bar shows.
    TrayOptions whitelist;
    whitelist.invertPinnedItems = false;
    whitelist.filterPassive = false;
    whitelist.pinnedItems = {"steam", "nobody"};
    split = ii::bar::splitTrayItems(items, whitelist);
    TEST_CHECK(idsOf(split.pinned) == (Ids{"steam"}));
    TEST_CHECK(idsOf(split.unpinned) == (Ids{"nm-applet", "Fcitx", "blueman"}));
  }

  void pinAndTooltipCase() {
    using ii::bar::togglePinnedItem;
    TEST_CHECK(togglePinnedItem({"Fcitx"}, "nm-applet") == (Ids{"Fcitx", "nm-applet"}));
    // Unpinning drops every copy, as Array.filter does.
    TEST_CHECK(togglePinnedItem({"a", "Fcitx", "a"}, "a") == (Ids{"Fcitx"}));

    TrayItemInfo info = item(":1.1/a", "nm-applet");
    TrayOptions options;
    TEST_CHECK(ii::bar::trayTooltip(info, options) == "nm-applet");
    info.title = "Network";
    TEST_CHECK(ii::bar::trayTooltip(info, options) == "Network");
    info.statusNotifierTitle = "Wi-Fi";
    TEST_CHECK(ii::bar::trayTooltip(info, options) == "Wi-Fi");
    info.statusNotifierDescription = "Connected to home";
    TEST_CHECK(ii::bar::trayTooltip(info, options) == "Wi-Fi • Connected to home");
    options.showItemId = true;
    TEST_CHECK(ii::bar::trayTooltip(info, options) == "Wi-Fi • Connected to home\n[nm-applet]");
  }

  void helpersCase() {
    using ii::bar::overflowArrowDegrees;
    using ii::bar::overflowColumns;
    TEST_CHECK(overflowColumns(0) == 0);
    TEST_CHECK(overflowColumns(1) == 1);
    TEST_CHECK(overflowColumns(2) == 2);
    TEST_CHECK(overflowColumns(4) == 2);
    TEST_CHECK(overflowColumns(5) == 3);
    TEST_CHECK(overflowColumns(10) == 4);
    TEST_CHECK(overflowArrowDegrees(false, false, false) == 0.0F);
    TEST_CHECK(overflowArrowDegrees(true, false, false) == 180.0F);
    TEST_CHECK(overflowArrowDegrees(false, false, true) == 180.0F);
    TEST_CHECK(overflowArrowDegrees(true, false, true) == 360.0F);
    TEST_CHECK(overflowArrowDegrees(false, true, false) == -90.0F);

    TrayItemInfo info = item(":1.1/a", "x");
    info.iconName = "nm-signal-75";
    info.iconThemePath = "/opt/x/icons";
    info.attentionIconName = "nm-error";
    TEST_CHECK(ii::bar::trayIconChoice(info).name == "nm-signal-75");
    TEST_CHECK(ii::bar::trayIconChoice(info).themePath == "/opt/x/icons");
    TEST_CHECK(!ii::bar::trayIconChoice(info).hasPixmap());
    info.needsAttention = true;
    TEST_CHECK(ii::bar::trayIconChoice(info).name == "nm-error");
    // An attention state without an attention icon keeps the normal one.
    info.attentionIconName.clear();
    TEST_CHECK(ii::bar::trayIconChoice(info).name == "nm-signal-75");
    info.iconArgb32.assign(4 * 2 * 2, 255);
    info.iconWidth = 2;
    info.iconHeight = 2;
    TEST_CHECK(ii::bar::trayIconChoice(info).hasPixmap());
    // A pixmap shorter than its size says is not used.
    info.iconHeight = 3;
    TEST_CHECK(!ii::bar::trayIconChoice(info).hasPixmap());

    TEST_CHECK(ii::bar::trayItemHasMenu(info) == false);
    info.menuObjectPath = "/MenuBar";
    TEST_CHECK(ii::bar::trayItemHasMenu(info));
    info.menuObjectPath = "/NO_DBUSMENU";
    TEST_CHECK(!ii::bar::trayItemHasMenu(info));

    using ii::bar::MenuButtonType;
    using ii::bar::MenuCheckState;
    TrayMenuEntry entry;
    TEST_CHECK(ii::bar::menuButtonType(entry) == MenuButtonType::None);
    entry.checkmark = true;
    TEST_CHECK(ii::bar::menuButtonType(entry) == MenuButtonType::CheckBox);
    entry.checkmark = false;
    entry.radio = true;
    TEST_CHECK(ii::bar::menuButtonType(entry) == MenuButtonType::RadioButton);
    TEST_CHECK(ii::bar::menuCheckState(entry) == MenuCheckState::PartiallyChecked);
    entry.toggleState = 0;
    TEST_CHECK(ii::bar::menuCheckState(entry) == MenuCheckState::Unchecked);
    entry.toggleState = 1;
    TEST_CHECK(ii::bar::menuCheckState(entry) == MenuCheckState::Checked);

    TrayMenuEntry plain;
    TrayMenuEntry icon;
    icon.iconName = "document-open";
    TrayMenuEntry data;
    data.iconData = {1, 2, 3};
    TEST_CHECK(ii::bar::menuColumns({plain}) == (ii::bar::MenuColumns{}));
    TEST_CHECK(ii::bar::menuColumns({plain, icon}) == (ii::bar::MenuColumns{.icon = true, .interaction = false}));
    TEST_CHECK(ii::bar::menuColumns({data, entry}) == (ii::bar::MenuColumns{.icon = true, .interaction = true}));
  }

  // Records what the tray widget and its items ask for.
  struct FakeHooks final : ii::bar::SysTrayHooks {
    Ids activated;
    std::vector<std::pair<std::string, std::uint32_t>> menus;
    std::vector<std::pair<std::string, bool>> hovers;
    int overflowToggles = 0;
    std::vector<const Node*> releasedNodes;
    std::string path;

    void activate(SysTrayItem& entry) override { activated.push_back(entry.item().itemName); }
    void toggleMenu(SysTrayItem& entry, std::uint32_t serial) override {
      menus.emplace_back(entry.item().itemName, serial);
    }
    void hoverChanged(SysTrayItem& entry, bool hovered) override {
      hovers.emplace_back(entry.item().itemName, hovered);
    }
    void toggleOverflow(SysTray& tray) override {
      ++overflowToggles;
      tray.setOverflowOpen(!tray.overflowOpen());
    }
    std::string iconPath(const ii::bar::TrayIconChoice& /*icon*/, int /*size*/) override { return path; }
    void released(const Node& node) noexcept override { releasedNodes.push_back(&node); }
  };

  void widgetCase() {
    const Appearance appearance;
    FakeHooks hooks;
    std::vector<TrayItemInfo> items{item(":1.1/a", "nm-applet"), item(":1.2/a", "Fcitx")};
    items[0].menuObjectPath = "/MenuBar";
    {
      SysTray tray(appearance, hooks, [&] { return items; });
      // The defaults: nm-applet in the bar, Fcitx behind the overflow button, and the separator.
      TEST_CHECK(idsOf(tray.pinnedItems()) == (Ids{"nm-applet"}));
      TEST_CHECK(tray.overflowButton().visible());
      TEST_CHECK(tray.separatorShown());
      TEST_CHECK(tray.pinnedItems()[0]->icon().monochrome());

      // Left press activates, right press opens the menu of an item that has one.
      SysTrayItem& applet = *tray.pinnedItems()[0];
      applet.dispatchPress(5.0F, 5.0F, BTN_LEFT, true, 0.0F, 0.0F, 41);
      applet.dispatchPress(5.0F, 5.0F, BTN_LEFT, false);
      TEST_CHECK(hooks.activated == (Ids{"nm-applet"}));
      applet.dispatchPress(5.0F, 5.0F, BTN_RIGHT, true, 0.0F, 0.0F, 42);
      TEST_CHECK(hooks.menus.size() == 1 && hooks.menus[0].first == "nm-applet" && hooks.menus[0].second == 42);
      applet.dispatchEnter(5.0F, 5.0F);
      applet.dispatchLeave();
      TEST_CHECK(
          hooks.hovers == (std::vector<std::pair<std::string, bool>>{{"nm-applet", true}, {"nm-applet", false}})
      );

      // The overflow button's press toggles the popup; the button follows, and the arrow turns (no animation here).
      tray.overflowButton().dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
      TEST_CHECK(hooks.overflowToggles == 1);
      TEST_CHECK(tray.overflowOpen());
      TEST_CHECK(tray.overflowButton().toggled());
      TEST_CHECK(tray.arrowDegrees() == 180.0F);
      tray.overflowButton().dispatchPress(5.0F, 5.0F, BTN_LEFT, false);
      tray.setOverflowOpen(false);
      TEST_CHECK(tray.arrowDegrees() == 0.0F);
      // A bottom bar turns the arrow over.
      tray.setOptions(TrayOptions{}, true);
      TEST_CHECK(tray.arrowDegrees() == 180.0F);

      // A refresh keeps the items that are still there.
      SysTrayItem* kept = tray.pinnedItems()[0];
      items.push_back(item(":1.3/a", "blueman"));
      items[0].title = "changed";
      tray.refresh();
      TEST_CHECK(idsOf(tray.pinnedItems()) == (Ids{"nm-applet", "blueman"}));
      TEST_CHECK(tray.pinnedItems()[0] == kept);
      TEST_CHECK(kept->item().title == "changed");

      // Options: nothing pinned and not inverted puts everything in the overflow menu.
      TrayOptions options;
      options.invertPinnedItems = false;
      options.pinnedItems.clear();
      options.monochromeIcons = false;
      hooks.releasedNodes.clear();
      tray.setOptions(options, false);
      TEST_CHECK(tray.pinnedItems().empty());
      TEST_CHECK(hooks.releasedNodes.size() == 2);
      TEST_CHECK(tray.overflowButton().visible());
      TEST_CHECK(tray.separatorShown());

      // Everything pinned: no overflow button. Monochrome follows the option.
      options.invertPinnedItems = true;
      tray.setOptions(options, false);
      TEST_CHECK(tray.pinnedItems().size() == 3);
      TEST_CHECK(!tray.overflowButton().visible());
      TEST_CHECK(!tray.pinnedItems()[0]->icon().monochrome());

      // A right press on an item without a menu does nothing.
      hooks.menus.clear();
      tray.pinnedItems()[1]->dispatchPress(5.0F, 5.0F, BTN_RIGHT, true);
      TEST_CHECK(hooks.menus.empty());

      // No items: no separator either (SystemTray.items is empty).
      items.clear();
      tray.refresh();
      TEST_CHECK(!tray.separatorShown());
      TEST_CHECK(!tray.overflowButton().visible());
      hooks.releasedNodes.clear();
    }
    // The tray tells the hooks it went.
    TEST_CHECK(hooks.releasedNodes.size() == 1);
  }

  struct FakeService {
    std::vector<TrayItemInfo> items{item(":1.1/a", "nm-applet"), item(":1.2/a", "Fcitx")};
    Ids activated;
    std::vector<Ids> written;
    bool writeOk = true;

    SysTrayHost::Service service() {
      return SysTrayHost::Service{
          .items = [this] { return items; },
          .activate = [this](const std::string& id) { activated.push_back(id); },
          .menuEntries = {},
          .triggerEntry = {},
          .menuOpened = {},
          .menuClosed = {},
          .iconPath = {},
          .themeIconPath = {},
          .setPinnedItems =
              [this](const Ids& pins) {
                written.push_back(pins);
                return writeOk;
              },
      };
    }
  };

  void hostCase() {
    const Appearance appearance;
    FakeService fake;
    SysTrayHost host(appearance, fake.service(), nullptr, nullptr);
    host.setOptions(TrayOptions{});
    TEST_CHECK(host.items().size() == 2);
    TEST_CHECK(host.isPinned("nm-applet"));
    TEST_CHECK(!host.isPinned("Fcitx"));

    // TrayService.togglePin: Fcitx is in the list, so it goes; nm-applet is not, so it is added.
    host.togglePin("Fcitx");
    host.togglePin("nm-applet");
    host.togglePin("");
    TEST_CHECK(fake.written == (std::vector<Ids>{Ids{}, Ids{"Fcitx", "nm-applet"}}));
    fake.writeOk = false;
    host.togglePin("x");
    TEST_CHECK(fake.written.size() == 3);

    {
      SysTray tray(appearance, host, [&host] { return host.items(); });
      SysTrayItem& applet = *tray.pinnedItems()[0];
      // Activation goes to the service by the item's D-Bus id.
      applet.dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
      TEST_CHECK(fake.activated == (Ids{":1.1/a"}));

      // Hover: the tooltip follows the item (no popup without a compositor).
      applet.dispatchEnter(5.0F, 5.0F);
      TEST_CHECK(host.tooltipItem() == &applet);
      TEST_CHECK(host.tooltipText() == "nm-applet");
      applet.dispatchLeave();
      TEST_CHECK(host.tooltipItem() == nullptr);

      // The overflow button opens and closes; another tray takes it over; a focus grab clear closes it.
      tray.overflowButton().dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
      TEST_CHECK(tray.overflowOpen());
      TEST_CHECK(host.overflowOwner() == &tray);
      tray.overflowButton().dispatchPress(5.0F, 5.0F, BTN_LEFT, false);
      tray.overflowButton().dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
      TEST_CHECK(!tray.overflowOpen());
      tray.overflowButton().dispatchPress(5.0F, 5.0F, BTN_LEFT, false);
      {
        SysTray other(appearance, host, [&host] { return host.items(); });
        host.toggleOverflow(tray);
        TEST_CHECK(tray.overflowOpen());
        host.toggleOverflow(other);
        TEST_CHECK(!tray.overflowOpen());
        TEST_CHECK(other.overflowOpen());
        TEST_CHECK(host.overflowOwner() == &other);
      }
      // The owner went: the host forgets it.
      TEST_CHECK(host.overflowOwner() == nullptr);
      host.toggleOverflow(tray);
      host.closePopups();
      TEST_CHECK(!tray.overflowOpen());

      // A hovered item that goes takes its tooltip with it.
      tray.pinnedItems()[0]->dispatchEnter(1.0F, 1.0F);
      fake.items.erase(fake.items.begin());
      tray.refresh();
      TEST_CHECK(host.tooltipItem() == nullptr);
    }
  }

  // An ARGB32 (network order) pixmap of one colour.
  std::vector<std::uint8_t> solidArgb(int side, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    std::vector<std::uint8_t> pixels;
    for (int i = 0; i < side * side; ++i) {
      pixels.insert(pixels.end(), {255, r, g, b});
    }
    return pixels;
  }

  void pixelCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);
    FakeHooks hooks;
    TrayItemInfo red = item(":1.1/a", "red");
    red.iconArgb32 = solidArgb(16, 255, 0, 0);
    red.iconWidth = 16;
    red.iconHeight = 16;
    std::vector<TrayItemInfo> items{red, item(":1.2/a", "Fcitx")};

    Node root;
    auto* tray =
        static_cast<SysTray*>(root.addChild(std::make_unique<SysTray>(appearance, hooks, [&] { return items; })));
    // Overflow button (24), the item (20) and the separator, 15 px apart, as tall as the bar.
    const LayoutSize size = tray->measure(renderer, LayoutConstraints::unconstrained());
    TEST_CHECK(size.width > 24.0F + 15.0F + 20.0F + 15.0F);
    TEST_CHECK(size.height == 24.0F);
    tray->arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = size.width, .height = 40.0F});
    TEST_CHECK(tray->overflowButton().x() == 0.0F);
    TEST_CHECK(tray->overflowButton().y() == 8.0F);
    SysTrayItem* icon = tray->pinnedItems()[0];
    TEST_CHECK(icon->x() == 39.0F);
    TEST_CHECK(icon->height() == 40.0F);
    TEST_CHECK(icon->icon().loaded());
    root.setSize(size.width, 40.0F);

    // Monochrome (the default): the red is mostly gone.
    gl_test::Image image = harness.render(root, size.width, 40.0F, 1.0F);
    const gl_test::Pixel mono = image.at(49, 20);
    TEST_NEAR(mono.a, 1.0F, 0.02F);
    TEST_CHECK(mono.r - mono.g < 0.35F);
    TEST_CHECK(mono.r > mono.g);
    // The separator dot has ink at the right end; the gap between button and item has none.
    TEST_NEAR(image.at(31, 20).a, 0.0F, 0.0F);
    float dot = 0.0F;
    for (std::uint32_t x = 74; x < static_cast<std::uint32_t>(size.width); ++x) {
      for (std::uint32_t y = 10; y < 30; ++y) {
        dot += image.at(x, y).a;
      }
    }
    TEST_CHECK(dot > 1.0F);

    // In colour the icon is red.
    TrayOptions colour;
    colour.monochromeIcons = false;
    tray->setOptions(colour, false);
    tray->arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = size.width, .height = 40.0F});
    image = harness.render(root, size.width, 40.0F, 1.0F);
    const gl_test::Pixel full = image.at(49, 20);
    TEST_NEAR(full.r, 1.0F, 0.02F);
    TEST_NEAR(full.g, 0.0F, 0.02F);
  }

  void wheelCase(gl_test::Harness& harness) {
    // BarContent.qml puts the tray inside barRightSideMouseArea. SysTrayItem's MouseArea has no onWheel and the
    // overflow RippleButton does not take the wheel, so a wheel over either reaches the area and changes the volume.
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);
    FakeHooks hooks;
    std::vector<TrayItemInfo> items{item(":1.1/a", "nm-applet"), item(":1.2/a", "Fcitx")};
    Node root;
    root.setSize(1920.0F, 40.0F);
    auto* area = static_cast<ii::bar::SideArea*>(
        root.addChild(std::make_unique<ii::bar::SideArea>(appearance, ii::bar::BarSide::Right))
    );
    area->setPosition(1500.0F, 0.0F);
    area->setSize(420.0F, 40.0F);
    auto* tray =
        static_cast<SysTray*>(area->addChild(std::make_unique<SysTray>(appearance, hooks, [&] { return items; })));
    const LayoutSize size = tray->measure(renderer, LayoutConstraints::unconstrained());
    tray->arrange(renderer, LayoutRect{.x = 100.0F, .y = 0.0F, .width = size.width, .height = 40.0F});
    std::vector<ii::bar::ScrollStep> steps;
    area->setOnScroll([&](ii::bar::ScrollStep step) { steps.push_back(step); });

    InputDispatcher dispatcher;
    dispatcher.setSceneRoot(&root);
    const auto centreOf = [](const Node& node) {
      float x = 0.0F;
      float y = 0.0F;
      Node::mapToScene(&node, node.width() / 2.0F, node.height() / 2.0F, x, y);
      return std::pair{x, y};
    };
    const auto wheelAt = [&](std::pair<float, float> at, int notches) {
      dispatcher.pointerMotion(at.first, at.second, 1);
      return dispatcher.pointerAxis(
          at.first, at.second, WL_POINTER_AXIS_VERTICAL_SCROLL, WL_POINTER_AXIS_SOURCE_WHEEL, 15.0 * notches, notches,
          120 * notches, static_cast<float>(notches)
      );
    };

    // The pointer is over the item: a press there is the item's.
    const auto applet = centreOf(*tray->pinnedItems()[0]);
    TEST_CHECK(applet.first > 1600.0F);
    TEST_CHECK(dispatcher.pointerButton(applet.first, applet.second, BTN_LEFT, true, 2, 0, false));
    (void)dispatcher.pointerButton(applet.first, applet.second, BTN_LEFT, false, 3, 0, false);
    TEST_CHECK(hooks.activated == (Ids{"nm-applet"}));
    // Its wheel is the area's.
    TEST_CHECK(wheelAt(applet, 1));
    TEST_CHECK(steps == (std::vector<ii::bar::ScrollStep>{ii::bar::ScrollStep::Down}));
    // So is the overflow button's (after the gesture gap, a fresh hit test).
    dispatcher.cancelPointerCapture();
    TEST_CHECK(tray->overflowButton().visible());
    TEST_CHECK(wheelAt(centreOf(tray->overflowButton()), -1));
    TEST_CHECK(steps.size() == 2 && steps[1] == ii::bar::ScrollStep::Up);
    TEST_CHECK(hooks.overflowToggles == 0);
  }

  void placementCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);
    // No tray service: the tray is there, empty, 5 px left of the right sidebar button.
    ii::bar::BarWidgets widgets(appearance, nullptr);
    ii::bar::BarScene scene(appearance);
    ii::bar::BarOptions options;
    const auto populate = [&](float outputWidth, bool created) {
      widgets.populate(
          ii::bar::BarPanel::SceneContext{
              .output = nullptr,
              .slots = scene.slots(),
              .options = options,
              .outputWidth = outputWidth,
              .created = created,
          }
      );
      scene.configure(renderer, options, 1920.0F, outputWidth);
    };
    populate(1920.0F, true);

    SysTray* tray = nullptr;
    ii::bar::RightSidebarButton* button = nullptr;
    std::vector<Node*> pending{scene.slots().right};
    while (!pending.empty()) {
      Node* node = pending.back();
      pending.pop_back();
      if (auto* found = dynamic_cast<SysTray*>(node); found != nullptr) {
        tray = found;
      }
      if (auto* found = dynamic_cast<ii::bar::RightSidebarButton*>(node); found != nullptr) {
        button = found;
      }
      for (const auto& child : node->children()) {
        pending.push_back(child.get());
      }
    }
    TEST_CHECK(tray != nullptr && button != nullptr);
    if (tray == nullptr || button == nullptr) {
      return;
    }
    TEST_CHECK(tray->visible());
    TEST_CHECK(tray->itemCount() == 0);
    TEST_NEAR(tray->x() + tray->width(), button->x() - 5.0F, 0.01F);
    TEST_NEAR(tray->height(), scene.slots().right->height(), 0.01F);

    // The tray is inside the right side area: the overflow popup is placed from the button's place in the scene.
    widgets.tray().toggleOverflow(*tray);
    float buttonX = 0.0F;
    float buttonY = 0.0F;
    Node::absolutePosition(&tray->overflowButton(), buttonX, buttonY);
    const ii::kit::PopupTarget& target = widgets.tray().overflowTarget();
    TEST_NEAR(target.x, buttonX, 0.01F);
    TEST_NEAR(target.y, buttonY, 0.01F);
    TEST_CHECK(target.x >= scene.slots().right->x() + tray->x() && scene.slots().right->x() > 0.0F);
    TEST_CHECK(target.width == tray->overflowButton().width());
    widgets.tray().closePopups();
    TEST_CHECK(!tray->overflowOpen());

    // Only at full width.
    populate(1100.0F, false);
    TEST_CHECK(!tray->visible());
    populate(1920.0F, false);
    TEST_CHECK(tray->visible());

    // tray.* options reach the scene's tray; the bar's bottom turns the arrow over.
    TEST_CHECK(widgets.setConfig(nlohmann::json::parse(R"({"tray": {"monochromeIcons": false}})")));
    options.bottom = true;
    populate(1920.0F, false);
    TEST_CHECK(!tray->options().monochromeIcons);
    TEST_CHECK(tray->arrowDegrees() == 180.0F);
    widgets.onTrayChanged();
    TEST_CHECK(tray->itemCount() == 0);
  }

} // namespace

int main() {
  optionsCase();
  splitCase();
  pinAndTooltipCase();
  helpersCase();
  widgetCase();
  hostCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  pixelCase(harness);
  wheelCase(harness);
  placementCase(harness);
  return 0;
}
