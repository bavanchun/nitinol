#pragma once

#include "dbus/tray/tray_service.h"
#include "ii/bar/sys_tray_model.h"
#include "ii/kit/animated_float.h"
#include "ii/kit/appearance.h"
#include "ii/kit/material_symbol.h"
#include "ii/kit/ripple_button.h"
#include "ii/kit/styled_text.h"
#include "render/scene/box_shadow_node.h"
#include "render/scene/input_area.h"
#include "render/scene/node.h"
#include "render/scene/rect_node.h"

#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

class Image;
class Renderer;
class ScrollView;

namespace ii::bar {

  // A tray item's dbusmenu as the menu reads it (QsMenuOpener / QsMenuEntry). Every hook may be empty.
  struct TrayMenuSource {
    // The entries under `parentId` (0 is the root), visible ones only, in order.
    std::function<std::vector<TrayMenuEntry>(std::int32_t parentId)> entries;
    // QsMenuEntry.triggered().
    std::function<void(std::int32_t entryId)> trigger;
    // A page of the menu opened or closed (the dbusmenu "opened" / "closed" events of the parent entry).
    std::function<void(std::int32_t parentId)> opened;
    std::function<void(std::int32_t parentId)> closed;
    // The file of an entry's theme icon, or empty.
    std::function<std::string(const std::string& iconName, int size)> iconPath;
  };

  // SysTrayMenuEntry.qml: one row of the menu, a ripple button 36 px tall with 12 px of padding: the check box or
  // radio column, the icon column, the label (13 px) and a chevron for a submenu, 8 px apart. A release triggers the
  // entry and dismisses the menu, or opens its submenu. Only the left button is taken, so a right click reaches the
  // menu (back). Separators are SysTrayMenuSeparator. The label is one line, cut with an ellipsis when the row is
  // narrower than it (the menu is bounded by the output; the QML's window is not).
  class SysTrayMenuEntry : public kit::RippleButton {
  public:
    static constexpr float kHeight = 36.0F;
    static constexpr float kPadding = 12.0F;
    static constexpr float kSpacing = 8.0F;
    static constexpr float kColumn = 20.0F;

    SysTrayMenuEntry(
        const kit::Appearance& appearance, const TrayMenuEntry& entry, MenuColumns columns, float radius,
        const std::function<std::string(const std::string&, int)>& iconPath
    );
    SysTrayMenuEntry(
        kit::Appearance&&, const TrayMenuEntry&, MenuColumns, float,
        const std::function<std::string(const std::string&, int)>&
    ) = delete;
    SysTrayMenuEntry(
        const kit::Appearance&&, const TrayMenuEntry&, MenuColumns, float,
        const std::function<std::string(const std::string&, int)>&
    ) = delete;

    // Shows `entry` in place: the button, with its hover and press state, stays.
    void setEntry(
        const kit::Appearance& appearance, const TrayMenuEntry& entry, MenuColumns columns,
        const std::function<std::string(const std::string&, int)>& iconPath
    );

    [[nodiscard]] const TrayMenuEntry& entry() const noexcept { return m_entry; }
    [[nodiscard]] MenuColumns columns() const noexcept { return m_columns; }
    // What the interaction column shows.
    [[nodiscard]] const kit::MaterialSymbol* checkSymbol() const noexcept { return m_check; }
    [[nodiscard]] const RectNode* radioRing() const noexcept { return m_radioRing; }
    [[nodiscard]] const RectNode* radioDot() const noexcept { return m_radioDot; }
    [[nodiscard]] const kit::StyledText& label() const noexcept { return *m_label; }
    [[nodiscard]] bool hasChevron() const noexcept { return m_chevron != nullptr; }
    [[nodiscard]] const std::string& iconFile() const noexcept { return m_iconSource; }

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    float rowWidth(Renderer& renderer);

    TrayMenuEntry m_entry;
    MenuColumns m_columns;
    Node* m_row = nullptr;
    kit::MaterialSymbol* m_check = nullptr;
    RectNode* m_radioRing = nullptr;
    RectNode* m_radioDot = nullptr;
    Image* m_icon = nullptr;
    std::string m_iconSource;
    bool m_iconDirty = false;
    kit::StyledText* m_label = nullptr;
    kit::MaterialSymbol* m_chevron = nullptr;
  };

  // A separator entry: a 1 px line in the outline variant colour, 4 px above and below.
  class SysTrayMenuSeparator : public Node {
  public:
    static constexpr float kMargin = 4.0F;

    explicit SysTrayMenuSeparator(const Color& color);

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    RectNode* m_line = nullptr;
  };

  // One page of SysTrayMenu.qml (its SubMenu): a back button on a submenu, the pin entry on the first page, a 1 px
  // line in the subtext colour 4 px above and below, then the entries. The entries are read when the page is made
  // and on refresh(), which keeps the row of every entry whose id stays (its hover and press state too), as the
  // QML's Repeater keeps the delegates of a model that updates; the page tells the source it opened when made and
  // that it closed when destroyed.
  class SysTrayMenuPage : public Node {
  public:
    // The back and pin entries' content: a symbol and a label, 8 px apart.
    struct SymbolRow {
      kit::MaterialSymbol* symbol = nullptr;
      kit::StyledText* label = nullptr;
    };

    struct Actions {
      std::function<void()> back;
      std::function<void()> togglePin;
      std::function<void()> dismiss;
      std::function<void(std::int32_t entryId)> openSubmenu;
    };

    SysTrayMenuPage(
        const kit::Appearance& appearance, const TrayMenuSource& source, std::int32_t parentId, bool subMenu,
        bool pinnable, Actions actions
    );
    SysTrayMenuPage(kit::Appearance&&, const TrayMenuSource&, std::int32_t, bool, bool, Actions) = delete;
    SysTrayMenuPage(const kit::Appearance&&, const TrayMenuSource&, std::int32_t, bool, bool, Actions) = delete;
    ~SysTrayMenuPage() override;

    SysTrayMenuPage(const SysTrayMenuPage&) = delete;
    SysTrayMenuPage& operator=(const SysTrayMenuPage&) = delete;

    void refresh();
    // The pin entry shows only while the stack is one page deep; its label follows TrayService.isPinned.
    void setPinEntry(bool shown, bool pinned);

    [[nodiscard]] std::int32_t parentId() const noexcept { return m_parentId; }
    [[nodiscard]] const std::vector<Node*>& rows() const noexcept { return m_rows; }
    [[nodiscard]] kit::RippleButton* backButton() const noexcept { return m_back; }
    [[nodiscard]] kit::RippleButton* pinButton() const noexcept { return m_pin; }
    [[nodiscard]] const kit::StyledText* pinLabel() const noexcept { return m_pinRow.label; }

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    struct Item {
      Node* node;
      float topMargin;
      float bottomMargin;
    };

    [[nodiscard]] std::vector<Item> items() const;
    LayoutSize place(Renderer& renderer, float width, bool apply);

    const kit::Appearance& m_appearance;
    const TrayMenuSource& m_source;
    std::int32_t m_parentId;
    Actions m_actions;
    std::vector<TrayMenuEntry> m_entries;
    kit::RippleButton* m_back = nullptr;
    kit::RippleButton* m_pin = nullptr;
    SymbolRow m_backRow;
    SymbolRow m_pinRow;
    RectNode* m_line = nullptr;
    std::vector<Node*> m_rows;
  };

  // Where the menu's card sits in its window, following the bar (SysTrayMenu.qml's popupBackground anchors).
  enum class TrayMenuAttach : std::uint8_t { Top, Bottom, Center };

  // SysTrayMenu.qml: the scene of a tray item's menu window. A card (layer 0, window rounding, 1 px border, shadow)
  // one elevation margin inside the window, with 4 px of padding around a stack of pages. The window is as wide and
  // tall as the largest page in the stack; the card takes the window's width and the current page's height, and grows
  // or shrinks to it (elementResize). A right or back button press over the menu goes back a page.
  //
  // Unlike the QML, the window is bounded (setMaxWindowSize, the output's room): labels are cut to the width, and a
  // page taller than the room scrolls, as the shell's own tray menu does.
  class SysTrayMenu : public InputArea {
  public:
    static constexpr float kPadding = 4.0F;

    struct Callbacks {
      // The menu should close (an entry was triggered).
      std::function<void()> dismiss;
      // TrayService.togglePin(trayItemId).
      std::function<void()> togglePin;
      // TrayService.isPinned(trayItemId).
      std::function<bool()> pinned;
      // The window size changed (a page was pushed or popped, or the entries changed).
      std::function<void()> resized;
    };

    // `trayItemId` empty hides the pin entry.
    SysTrayMenu(
        const kit::Appearance& appearance, TrayMenuSource source, std::string trayItemId, TrayMenuAttach attach,
        Callbacks callbacks
    );
    SysTrayMenu(kit::Appearance&&, TrayMenuSource, std::string, TrayMenuAttach, Callbacks) = delete;
    SysTrayMenu(const kit::Appearance&&, TrayMenuSource, std::string, TrayMenuAttach, Callbacks) = delete;
    ~SysTrayMenu() override;

    SysTrayMenu(const SysTrayMenu&) = delete;
    SysTrayMenu& operator=(const SysTrayMenu&) = delete;

    // The entries or the pin state changed: every page reads them again.
    void refresh();
    void push(std::int32_t parentId);
    // Goes back a page; the first page stays.
    void pop();
    [[nodiscard]] std::size_t depth() const noexcept { return m_pages.size(); }
    [[nodiscard]] SysTrayMenuPage& currentPage() const noexcept { return *m_pages.back(); }

    // The largest window the menu may take; unbounded by default.
    void setMaxWindowSize(float width, float height);
    // The window's size: the largest page in the stack plus padding and the elevation margin, within the maximum.
    [[nodiscard]] LayoutSize windowSize(Renderer& renderer);
    // The view the current page scrolls in.
    [[nodiscard]] const ScrollView& scrollView() const noexcept { return *m_scroll; }
    [[nodiscard]] ScrollView& scrollView() noexcept { return *m_scroll; }
    // The card as drawn now, in the window.
    [[nodiscard]] const RectNode& card() const noexcept { return *m_card; }

    void setAnimationManager(AnimationManager* manager) override;

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    void pagesChanged();
    void applyCardHeight(float height);
    SysTrayMenuPage::Actions pageActions();

    const kit::Appearance& m_appearance;
    TrayMenuSource m_source;
    std::string m_trayItemId;
    TrayMenuAttach m_attach;
    Callbacks m_callbacks;
    BoxShadowNode* m_shadow = nullptr;
    RectNode* m_card = nullptr;
    ScrollView* m_scroll = nullptr;
    Node* m_stack = nullptr;
    LayoutSize m_maxWindow{.width = std::numeric_limits<float>::max(), .height = std::numeric_limits<float>::max()};
    std::vector<SysTrayMenuPage*> m_pages;
    // Popped pages, removed at the next layout (a page may be popped by its own back button).
    std::vector<std::unique_ptr<Node>> m_popped;
    kit::AnimatedFloat m_cardOpacity;
    kit::AnimatedFloat m_cardHeight;
    bool m_cardHeightSet = false;
  };

} // namespace ii::bar
