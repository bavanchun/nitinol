#pragma once

#include "ii/bar/bar_layout.h"
#include "ii/bar/sys_tray.h"
#include "ii/bar/sys_tray_menu.h"
#include "ii/kit/appearance.h"
#include "ii/kit/popup.h"
#include "ii/kit/tooltip.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class FocusGrab;
class RenderContext;
class TrayService;
class WaylandConnection;
struct PointerEvent;
struct wl_output;

namespace ii::bar {

  // The xdg_positioner anchor and gravity of a Quickshell PopupAnchor edge.
  [[nodiscard]] std::uint32_t xdgAnchorFor(kit::PopupEdge edge) noexcept;
  [[nodiscard]] std::uint32_t xdgGravityFor(kit::PopupEdge edge) noexcept;

  // SysTrayItem.qml's menu anchor edges and gravity: away from the bar (below a top bar, above a bottom one, beside a
  // vertical one).
  [[nodiscard]] kit::PopupEdge trayMenuEdge(const BarOptions& bar) noexcept;
  // Where the menu's card sits in its window.
  [[nodiscard]] TrayMenuAttach trayMenuAttach(const BarOptions& bar) noexcept;
  // SysTrayItem.qml's PopupToolTip.anchorEdges: below the item on a top horizontal bar, else above it.
  [[nodiscard]] kit::PopupEdge trayTooltipEdge(const BarOptions& bar) noexcept;

  // The largest menu or tooltip window on an output of this logical size: half its width and its height less a
  // horizontal bar, so a client's long labels or many entries cannot outgrow the output. Unbounded along a dimension
  // the output does not report (0).
  [[nodiscard]] LayoutSize trayPopupBounds(const BarOptions& bar, float outputWidth, float outputHeight) noexcept;
  // The longest tooltip, in lines of its width-bounded text.
  inline constexpr int kTrayTooltipMaxLines = 8;

  // SysTray.qml's overflow grid: the unpinned items, Math.ceil(Math.sqrt(n)) columns, 10 px apart, each kSize square.
  class TrayOverflowGrid : public Node {
  public:
    static constexpr float kSpacing = 10.0F;

    TrayOverflowGrid(const kit::Appearance& appearance, SysTrayHooks& hooks);
    TrayOverflowGrid(kit::Appearance&&, SysTrayHooks&) = delete;
    TrayOverflowGrid(const kit::Appearance&&, SysTrayHooks&) = delete;
    ~TrayOverflowGrid() override;

    TrayOverflowGrid(const TrayOverflowGrid&) = delete;
    TrayOverflowGrid& operator=(const TrayOverflowGrid&) = delete;

    // Shows `items`, sizes the grid to them and places them.
    void setItems(const std::vector<TrayItemInfo>& items, bool monochrome);
    [[nodiscard]] const std::vector<SysTrayItem*>& items() const noexcept { return m_items; }

  private:
    const kit::Appearance& m_appearance;
    SysTrayHooks& m_hooks;
    std::vector<SysTrayItem*> m_items;
  };

  // What SysTray.qml, SysTrayItem.qml and TrayService.qml do outside the bar's own scene: activating items, the
  // overflow popup, the items' menus and tooltips, pinning, and the Hyprland focus grab that closes the popups on a
  // click elsewhere. One host serves the trays of every bar; one overflow popup, one menu and one tooltip are open at
  // most.
  //
  // Without a compositor connection (tests) the popups are not shown; the rest works.
  class SysTrayHost final : public SysTrayHooks {
  public:
    // The tray service and end-4's config as the host uses them. Every hook may be empty.
    struct Service {
      std::function<std::vector<TrayItemInfo>()> items;
      // item.activate(), by the service's item id.
      std::function<void(const std::string& itemId)> activate;
      std::function<std::vector<TrayMenuEntry>(const std::string& itemId, std::int32_t parentId)> menuEntries;
      std::function<void(const std::string& itemId, std::int32_t entryId)> triggerEntry;
      std::function<void(const std::string& itemId, std::int32_t parentId)> menuOpened;
      std::function<void(const std::string& itemId, std::int32_t parentId)> menuClosed;
      // The file of a tray item's theme icon (its own IconThemePath first), or empty.
      std::function<std::string(const TrayIconChoice& icon, int size)> iconPath;
      // The file of a menu entry's theme icon, or empty.
      std::function<std::string(const std::string& iconName, int size)> themeIconPath;
      // Writes tray.pinnedItems to end-4's config.json.
      std::function<bool(const std::vector<std::string>& pinnedItems)> setPinnedItems;
    };

    // The application's tray service (may be null) and the config writer.
    [[nodiscard]] static Service
    serviceFor(TrayService* tray, std::function<bool(const std::vector<std::string>&)> setPinnedItems);

    // `wayland` and `renderContext` may be null: no popups then.
    SysTrayHost(
        const kit::Appearance& appearance, Service service, WaylandConnection* wayland, RenderContext* renderContext
    );
    SysTrayHost(kit::Appearance&&, Service, WaylandConnection*, RenderContext*) = delete;
    SysTrayHost(const kit::Appearance&&, Service, WaylandConnection*, RenderContext*) = delete;
    ~SysTrayHost() override;

    SysTrayHost(const SysTrayHost&) = delete;
    SysTrayHost& operator=(const SysTrayHost&) = delete;

    void setOptions(const TrayOptions& options);
    void setBarOptions(const BarOptions& bar) { m_bar = bar; }
    // Called when an icon theme path finished indexing, so the trays look their icons up again.
    void setOnIconsChanged(std::function<void()> callback) { m_onIconsChanged = std::move(callback); }

    [[nodiscard]] std::vector<TrayItemInfo> items() const;
    // The tray changed: the open overflow popup and menu follow (the bars' trays are refreshed by their owner).
    void onTrayChanged();
    // Pointer events on the popups; true when the event was theirs.
    bool onPointerEvent(const PointerEvent& event);
    // TrayService.togglePin(id): writes the configured list with the id added or removed.
    void togglePin(const std::string& id);
    // TrayService.isPinned(id).
    [[nodiscard]] bool isPinned(const std::string& id) const;
    // Closes the overflow popup and the menu (HyprlandFocusGrab.onCleared).
    void closePopups();
    // PopupToolTip.qml on another item of a bar (the side areas' scroll hints). The host shows one tooltip at a time,
    // the tray's included: an xdg popup on the surface under the pointer, anchored to `anchor` (placed in scene
    // coordinates) at `edge`. hideTooltip(anchor) hides it while it is still that item's; so does released(anchor).
    void showTooltip(const Node& anchor, std::string text, kit::PopupEdge edge);
    void hideTooltip(const Node& anchor);

    [[nodiscard]] const SysTray* overflowOwner() const noexcept { return m_overflowOwner; }
    // Where the overflow popup was last placed from: the overflow button, in its scene's coordinates.
    [[nodiscard]] const kit::PopupTarget& overflowTarget() const noexcept { return m_overflowTarget; }
    [[nodiscard]] const Node* menuAnchor() const noexcept { return m_menuAnchor; }
    [[nodiscard]] const Node* tooltipItem() const noexcept { return m_tooltipItem; }
    [[nodiscard]] const std::string& tooltipText() const noexcept { return m_tooltipText; }

    // SysTrayHooks.
    void activate(SysTrayItem& item) override;
    void toggleMenu(SysTrayItem& item, std::uint32_t serial) override;
    void hoverChanged(SysTrayItem& item, bool hovered) override;
    void toggleOverflow(SysTray& tray) override;
    [[nodiscard]] std::string iconPath(const TrayIconChoice& icon, int size) override;
    void released(const Node& node) noexcept override;

  private:
    struct Window;

    [[nodiscard]] TrayMenuSource menuSource(const std::string& itemId) const;
    void syncOverflow();
    void openMenu(SysTrayItem& item, std::uint32_t serial);
    void resizeMenu();
    void showTooltip(SysTrayItem& item);
    void closeMenu();
    void closeOverflowWindow();
    void hideTooltip();
    // Takes a window out of service; it is destroyed on the next turn of the event loop, as it may be the one whose
    // event is being handled.
    void retire(std::unique_ptr<Window> window);
    void scheduleGrab();
    [[nodiscard]] bool routeTo(Window& window, const PointerEvent& event);

    const kit::Appearance& m_appearance;
    Service m_service;
    WaylandConnection* m_wayland;
    RenderContext* m_renderContext;
    TrayOptions m_options;
    BarOptions m_bar;
    std::function<void()> m_onIconsChanged;
    std::uint64_t m_themeListener = 0;

    SysTray* m_overflowOwner = nullptr;
    wl_output* m_overflowOutput = nullptr;
    kit::PopupTarget m_overflowTarget;
    std::unique_ptr<Window> m_overflow;
    TrayOverflowGrid* m_overflowGrid = nullptr;

    const Node* m_menuAnchor = nullptr;
    std::unique_ptr<Window> m_menu;
    SysTrayMenu* m_menuScene = nullptr;

    const Node* m_tooltipItem = nullptr;
    std::string m_tooltipText;
    std::unique_ptr<Window> m_tooltip;

    std::vector<std::unique_ptr<Window>> m_retired;
    std::unique_ptr<FocusGrab> m_focusGrab;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    bool m_shuttingDown = false;
  };

} // namespace ii::bar
