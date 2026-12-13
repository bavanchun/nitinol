// SysTrayMenu: the pages built from a fake dbusmenu (pin entry, line, entries, columns, check boxes and radio buttons,
// icons), triggering, submenus and going back, the opened/closed events, the popup anchoring helpers, and the menu
// laid out and drawn for real.

#include "ii/bar/sys_tray_host.h"
#include "ii/bar/sys_tray_menu.h"
#include "ii/kit/appearance.h"
#include "ii/kit/tooltip.h"
#include "render/scene/node.h"
#include "ui/controls/scroll_view.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"
#include "xdg-shell-client-protocol.h"

#include <cmath>
#include <cstdint>
#include <linux/input-event-codes.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {

  using ii::bar::SysTrayMenu;
  using ii::bar::SysTrayMenuEntry;
  using ii::bar::SysTrayMenuPage;
  using ii::bar::SysTrayMenuSeparator;
  using ii::bar::TrayMenuAttach;
  using ii::bar::TrayMenuSource;
  using ii::kit::Appearance;
  using Ids = std::vector<std::int32_t>;

  TrayMenuEntry entry(std::int32_t id, std::string label) {
    TrayMenuEntry out;
    out.id = id;
    out.label = std::move(label);
    return out;
  }

  // A dbusmenu: the root has an item with an icon, a check box, a separator, a radio button and a submenu.
  struct FakeMenu {
    std::map<std::int32_t, std::vector<TrayMenuEntry>> pages;
    Ids triggered;
    Ids opened;
    Ids closed;
    std::vector<std::string> iconLookups;

    FakeMenu() {
      TrayMenuEntry open = entry(1, "Open");
      open.iconName = "document-open";
      TrayMenuEntry check = entry(2, "Notifications");
      check.checkmark = true;
      check.toggleState = 1;
      TrayMenuEntry separator = entry(3, "");
      separator.separator = true;
      TrayMenuEntry radio = entry(4, "Wired");
      radio.radio = true;
      radio.toggleState = 0;
      TrayMenuEntry more = entry(5, "More");
      more.hasSubmenu = true;
      pages[0] = {open, check, separator, radio, more};
      TrayMenuEntry data = entry(6, "About");
      data.iconData = {0x89, 'P', 'N', 'G'};
      pages[5] = {data, entry(7, "Quit")};
    }

    TrayMenuSource source() {
      return TrayMenuSource{
          .entries = [this](std::int32_t parent) { return pages[parent]; },
          .trigger = [this](std::int32_t id) { triggered.push_back(id); },
          .opened = [this](std::int32_t parent) { opened.push_back(parent); },
          .closed = [this](std::int32_t parent) { closed.push_back(parent); },
          .iconPath =
              [this](const std::string& name, int /*size*/) {
                iconLookups.push_back(name);
                return std::string("/icons/") + name + ".svg";
              },
      };
    }
  };

  struct Calls {
    int dismissed = 0;
    int pinToggles = 0;
    int resized = 0;
    bool pinned = false;

    SysTrayMenu::Callbacks callbacks() {
      return SysTrayMenu::Callbacks{
          .dismiss = [this] { ++dismissed; },
          .togglePin = [this] { ++pinToggles; },
          .pinned = [this] { return pinned; },
          .resized = [this] { ++resized; },
      };
    }
  };

  template <typename T> T* rowAt(SysTrayMenuPage& page, std::size_t index) {
    return index < page.rows().size() ? dynamic_cast<T*>(page.rows()[index]) : nullptr;
  }

  void click(InputArea& area) {
    area.dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    area.dispatchPress(5.0F, 5.0F, BTN_LEFT, false);
  }

  void pagesCase() {
    const Appearance appearance;
    FakeMenu fake;
    Calls calls;
    {
      SysTrayMenu menu(appearance, fake.source(), "nm-applet", TrayMenuAttach::Top, calls.callbacks());
      TEST_CHECK(menu.depth() == 1);
      TEST_CHECK(fake.opened == (Ids{0}));
      SysTrayMenuPage& root = menu.currentPage();
      TEST_CHECK(root.backButton() == nullptr);
      TEST_CHECK(root.pinButton() != nullptr && root.pinButton()->visible());
      TEST_CHECK(root.pinLabel()->text() == "Pin");
      TEST_CHECK(root.rows().size() == 5);

      // Every entry reserves both columns, as some sibling has an icon and some a check box.
      auto* open = rowAt<SysTrayMenuEntry>(root, 0);
      TEST_CHECK(open != nullptr && open->iconFile() == "/icons/document-open.svg");
      TEST_CHECK(open->checkSymbol() == nullptr && open->radioRing() == nullptr);
      TEST_CHECK(open->label().text() == "Open");
      auto* check = rowAt<SysTrayMenuEntry>(root, 1);
      TEST_CHECK(check != nullptr && check->checkSymbol() != nullptr && check->checkSymbol()->text() == "check");
      TEST_CHECK(rowAt<SysTrayMenuSeparator>(root, 2) != nullptr);
      auto* radio = rowAt<SysTrayMenuEntry>(root, 3);
      TEST_CHECK(radio != nullptr && radio->radioRing() != nullptr && radio->radioDot() == nullptr);
      auto* more = rowAt<SysTrayMenuEntry>(root, 4);
      TEST_CHECK(more != nullptr && more->hasChevron());

      // Triggering an entry dismisses the menu.
      click(*open);
      TEST_CHECK(fake.triggered == (Ids{1}));
      TEST_CHECK(calls.dismissed == 1);

      // The pin entry toggles the pin and keeps the menu.
      click(*root.pinButton());
      TEST_CHECK(calls.pinToggles == 1);
      TEST_CHECK(calls.dismissed == 1);
      calls.pinned = true;
      menu.refresh();
      TEST_CHECK(root.pinLabel()->text() == "Unpin");

      // A submenu entry pushes its page: a back button, no pin entry, its own entries.
      const int resizedBefore = calls.resized;
      click(*more);
      TEST_CHECK(fake.triggered == (Ids{1}));
      TEST_CHECK(menu.depth() == 2);
      TEST_CHECK(fake.opened == (Ids{0, 5}));
      TEST_CHECK(calls.resized > resizedBefore);
      SysTrayMenuPage& sub = menu.currentPage();
      TEST_CHECK(sub.parentId() == 5);
      TEST_CHECK(sub.backButton() != nullptr);
      TEST_CHECK(sub.pinButton() != nullptr && !sub.pinButton()->visible());
      TEST_CHECK(!root.pinButton()->visible());
      TEST_CHECK(!root.visible() && sub.visible());
      // The data icon goes in as a data URI.
      auto* about = rowAt<SysTrayMenuEntry>(sub, 0);
      TEST_CHECK(about != nullptr && about->iconFile() == "data:image/png;base64,iVBORw==");

      // The back button goes back.
      sub.backButton()->dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
      TEST_CHECK(menu.depth() == 1);
      TEST_CHECK(root.visible() && root.pinButton()->visible());

      // A right press over the menu also goes back, but never past the first page.
      click(*more);
      TEST_CHECK(menu.depth() == 2);
      menu.dispatchPress(5.0F, 5.0F, BTN_RIGHT, true);
      TEST_CHECK(menu.depth() == 1);
      menu.dispatchPress(5.0F, 5.0F, BTN_RIGHT, true);
      TEST_CHECK(menu.depth() == 1);
      // The entries take only the left button, so a right press on one reaches the menu.
      TEST_CHECK(!more->acceptsButton(BTN_RIGHT));

      // New entries: the page is rebuilt.
      fake.pages[0] = {entry(9, "Only")};
      menu.refresh();
      TEST_CHECK(menu.currentPage().rows().size() == 1);
    }
    // Every page opened was closed.
    TEST_CHECK(fake.closed.size() == fake.opened.size());

    // No tray item id: no pin entry.
    SysTrayMenu anonymous(appearance, fake.source(), "", TrayMenuAttach::Top, calls.callbacks());
    TEST_CHECK(anonymous.currentPage().pinButton() == nullptr);
  }

  void reuseCase() {
    const Appearance appearance;
    FakeMenu fake;
    Calls calls;
    SysTrayMenu menu(appearance, fake.source(), "nm-applet", TrayMenuAttach::Top, calls.callbacks());
    SysTrayMenuPage& root = menu.currentPage();
    auto* check = rowAt<SysTrayMenuEntry>(root, 1);
    auto* radio = rowAt<SysTrayMenuEntry>(root, 3);
    auto* separator = rowAt<SysTrayMenuSeparator>(root, 2);
    TEST_CHECK(check != nullptr && radio != nullptr && separator != nullptr);

    // The pointer is over the check box entry and pressing it when the app updates its menu (as it does after
    // AboutToShow): the entry's label and state change, one entry goes, a new one comes.
    check->dispatchEnter(5.0F, 5.0F);
    check->dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    TEST_CHECK(check->hovered() && check->pressed());
    TrayMenuEntry renamed = fake.pages[0][1];
    renamed.label = "Do not disturb";
    renamed.toggleState = 0;
    fake.pages[0] = {renamed, fake.pages[0][2], entry(8, "New"), fake.pages[0][3], fake.pages[0][4]};
    menu.refresh();

    // The same rows, with their state; the content follows the entries.
    TEST_CHECK(root.rows().size() == 5);
    TEST_CHECK(rowAt<SysTrayMenuEntry>(root, 0) == check);
    TEST_CHECK(check->hovered() && check->pressed());
    TEST_CHECK(check->label().text() == "Do not disturb");
    TEST_CHECK(check->checkSymbol() == nullptr);
    TEST_CHECK(rowAt<SysTrayMenuSeparator>(root, 1) == separator);
    auto* added = rowAt<SysTrayMenuEntry>(root, 2);
    TEST_CHECK(added != nullptr && added->label().text() == "New");
    TEST_CHECK(rowAt<SysTrayMenuEntry>(root, 3) == radio);
    // The release completes the click that began before the update.
    check->dispatchPress(5.0F, 5.0F, BTN_LEFT, false);
    TEST_CHECK(fake.triggered == (Ids{2}));
    TEST_CHECK(calls.dismissed == 1);

    // An id that turns into a separator gets a separator row.
    TrayMenuEntry line = entry(8, "");
    line.separator = true;
    fake.pages[0] = {renamed, line};
    menu.refresh();
    TEST_CHECK(rowAt<SysTrayMenuEntry>(root, 0) == check);
    TEST_CHECK(rowAt<SysTrayMenuSeparator>(root, 1) != nullptr);
    TEST_CHECK(root.rows().size() == 2);
  }

  void boundsCase() {
    using ii::bar::BarOptions;
    using ii::bar::trayPopupBounds;
    BarOptions bar;
    LayoutSize bounds = trayPopupBounds(bar, 1920.0F, 1080.0F);
    TEST_NEAR(bounds.width, 960.0F, 0.0F);
    TEST_NEAR(bounds.height, 1040.0F, 0.0F);
    bar.vertical = true;
    bounds = trayPopupBounds(bar, 1707.0F, 1067.0F);
    TEST_NEAR(bounds.width, 853.0F, 0.0F);
    TEST_NEAR(bounds.height, 1067.0F, 0.0F);
    // An output without a size bounds nothing.
    bounds = trayPopupBounds(bar, 0.0F, 0.0F);
    TEST_CHECK(bounds.width > 1.0e30F && bounds.height > 1.0e30F);
  }

  void anchorCase() {
    using ii::bar::BarOptions;
    using ii::kit::PopupEdge;
    BarOptions bar;
    TEST_CHECK(ii::bar::trayMenuEdge(bar) == PopupEdge::Bottom);
    TEST_CHECK(ii::bar::trayMenuAttach(bar) == TrayMenuAttach::Top);
    TEST_CHECK(ii::bar::trayTooltipEdge(bar) == PopupEdge::Bottom);
    bar.bottom = true;
    TEST_CHECK(ii::bar::trayMenuEdge(bar) == PopupEdge::Top);
    TEST_CHECK(ii::bar::trayMenuAttach(bar) == TrayMenuAttach::Bottom);
    TEST_CHECK(ii::bar::trayTooltipEdge(bar) == PopupEdge::Top);
    bar.vertical = true;
    TEST_CHECK(ii::bar::trayMenuEdge(bar) == PopupEdge::Left);
    TEST_CHECK(ii::bar::trayMenuAttach(bar) == TrayMenuAttach::Center);
    bar.bottom = false;
    TEST_CHECK(ii::bar::trayMenuEdge(bar) == PopupEdge::Right);
    TEST_CHECK(ii::bar::trayTooltipEdge(bar) == PopupEdge::Top);

    TEST_CHECK(ii::bar::xdgAnchorFor(PopupEdge::Bottom) == XDG_POSITIONER_ANCHOR_BOTTOM);
    TEST_CHECK(ii::bar::xdgGravityFor(PopupEdge::Bottom) == XDG_POSITIONER_GRAVITY_BOTTOM);
    TEST_CHECK(ii::bar::xdgAnchorFor(PopupEdge::Left) == XDG_POSITIONER_ANCHOR_LEFT);
    TEST_CHECK(ii::bar::xdgGravityFor(PopupEdge::Top) == XDG_POSITIONER_GRAVITY_TOP);
  }

  void boundedCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);
    FakeMenu fake;
    const std::string longLabel(400, 'W');
    fake.pages[0] = {entry(1, longLabel)};
    for (std::int32_t id = 2; id < 102; ++id) {
      fake.pages[0].push_back(entry(id, "Recent file " + std::to_string(id)));
    }
    Calls calls;
    Node root;
    auto* menu = static_cast<SysTrayMenu*>(root.addChild(
        std::make_unique<SysTrayMenu>(appearance, fake.source(), "app", TrayMenuAttach::Top, calls.callbacks())
    ));

    // Unbounded, the window follows the long label and the hundred rows.
    const LayoutSize natural = menu->windowSize(renderer);
    TEST_CHECK(natural.width > 600.0F);
    TEST_CHECK(natural.height > 100.0F * 36.0F);

    // Bounded: the window keeps to the room, the label is cut to its row and the page scrolls.
    menu->setMaxWindowSize(320.0F, 500.0F);
    const LayoutSize size = menu->windowSize(renderer);
    TEST_NEAR(size.width, 320.0F, 0.0F);
    TEST_NEAR(size.height, 500.0F, 0.0F);
    menu->setSize(size.width, size.height);
    menu->layout(renderer);
    TEST_NEAR(menu->card().height(), 500.0F - 20.0F, 1.0F);
    const ScrollView& view = menu->scrollView();
    TEST_CHECK(view.scrollable());
    const float pageHeight = 36.0F + 9.0F + 101.0F * 36.0F;
    TEST_NEAR(view.maxScrollOffset(), pageHeight - (500.0F - 28.0F), 1.0F);
    auto* first = rowAt<SysTrayMenuEntry>(menu->currentPage(), 0);
    TEST_CHECK(first != nullptr);
    TEST_CHECK(first->width() <= 320.0F - 28.0F);
    TEST_CHECK(first->label().width() <= first->width() - first->label().x());
    TEST_CHECK(first->label().width() > 100.0F);

    // Scrolling moves the page up under the card's top.
    float before = 0.0F;
    float y = 0.0F;
    Node::absolutePosition(first, y, before);
    menu->scrollView().setScrollOffset(200.0F);
    menu->layout(renderer);
    float after = 0.0F;
    Node::absolutePosition(first, y, after);
    TEST_NEAR(before - after, 200.0F, 0.5F);
    // A submenu, or going back, shows its page from the top.
    fake.pages[0][0].hasSubmenu = true;
    fake.pages[5] = {entry(7, "Quit")};
    menu->refresh();
    menu->push(5);
    TEST_NEAR(menu->scrollView().scrollOffset(), 0.0F, 0.0F);

    // A tooltip with a long text wraps within its width and stops after its lines.
    ii::kit::TooltipBubble bubble(appearance);
    bubble.setText(std::string(2000, 'x') + " " + std::string(2000, 'y'));
    bubble.setMaxText(300.0F, ii::bar::kTrayTooltipMaxLines);
    bubble.layout(renderer);
    TEST_CHECK(bubble.implicitWidth() <= 300.0F + 2.0F * ii::kit::TooltipBubble::kHorizontalPadding + 0.5F);
    TEST_CHECK(bubble.implicitHeight() < 20.0F * static_cast<float>(ii::bar::kTrayTooltipMaxLines) + 10.0F);
  }

  void pixelCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);
    FakeMenu fake;
    // No icons, so nothing waits on the texture cache.
    fake.pages[0][0].iconName.clear();
    Calls calls;
    Node root;
    auto* menu = static_cast<SysTrayMenu*>(root.addChild(
        std::make_unique<SysTrayMenu>(appearance, fake.source(), "nm-applet", TrayMenuAttach::Top, calls.callbacks())
    ));

    // The window: the page plus 4 px of padding and the 10 px elevation margin on each side. The page: the pin entry
    // (36), the line (1 + 4 + 4), four 36 px entries and the separator (1 + 4 + 4).
    const LayoutSize size = menu->windowSize(renderer);
    const float pageHeight = 36.0F + 9.0F + 4.0F * 36.0F + 9.0F;
    TEST_NEAR(size.height, pageHeight + 8.0F + 20.0F, 1.0F);
    TEST_CHECK(size.width > 100.0F);
    menu->setSize(size.width, size.height);
    menu->layout(renderer);
    TEST_NEAR(menu->card().x(), 10.0F, 0.01F);
    TEST_NEAR(menu->card().y(), 10.0F, 0.01F);
    TEST_NEAR(menu->card().width(), size.width - 20.0F, 0.01F);
    TEST_NEAR(menu->card().height(), pageHeight + 8.0F, 1.0F);
    SysTrayMenuPage& page = menu->currentPage();
    TEST_NEAR(page.pinButton()->height(), 36.0F, 0.01F);
    TEST_NEAR(page.pinButton()->width(), size.width - 28.0F, 1.0F);
    auto* first = rowAt<SysTrayMenuEntry>(page, 0);
    TEST_NEAR(first->y(), 36.0F + 9.0F, 0.01F);
    // No icons on this page, so only the check/radio column: the label at 12 + 20 + 8.
    TEST_NEAR(first->label().x(), 40.0F, 0.01F);

    root.setSize(size.width, size.height);
    const gl_test::Image image = harness.render(root, size.width, size.height, 1.0F);
    // The card is layer 0, opaque; the corners of the window are clear.
    const gl_test::Pixel inside = image.at(static_cast<std::uint32_t>(size.width / 2.0F), 12);
    const Color layer0 = appearance.colors().colLayer0;
    TEST_NEAR(inside.a, 1.0F, 0.02F);
    TEST_NEAR(inside.r, layer0.r, 0.03F);
    TEST_NEAR(inside.g, layer0.g, 0.03F);
    TEST_NEAR(image.at(1, 1).a, 0.0F, 0.05F);
    // The label text of the first entry has ink.
    float ink = 0.0F;
    const auto top = static_cast<std::uint32_t>(10.0F + 4.0F + first->y());
    for (std::uint32_t y = top; y < top + 36; ++y) {
      for (std::uint32_t x = 56; x < 90; ++x) {
        const gl_test::Pixel p = image.at(x, y);
        ink += std::abs(p.r - layer0.r);
      }
    }
    TEST_CHECK(ink > 5.0F);

    // A bottom bar puts the card at the bottom of the window.
    SysTrayMenu bottom(appearance, fake.source(), "nm-applet", TrayMenuAttach::Bottom, calls.callbacks());
    const LayoutSize bottomSize = bottom.windowSize(renderer);
    bottom.setSize(bottomSize.width, bottomSize.height + 40.0F);
    bottom.layout(renderer);
    TEST_NEAR(bottom.card().y() + bottom.card().height(), bottomSize.height + 40.0F - 10.0F, 0.01F);
  }

} // namespace

int main() {
  pagesCase();
  reuseCase();
  boundsCase();
  anchorCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  boundedCase(harness);
  pixelCase(harness);
  return 0;
}
