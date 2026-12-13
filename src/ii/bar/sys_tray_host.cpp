#include "ii/bar/sys_tray_host.h"

#include "core/deferred_call.h"
#include "core/log.h"
#include "core/ui_phase.h"
#include "dbus/tray/tray_service.h"
#include "ii/kit/popup.h"
#include "render/animation/animation_manager.h"
#include "render/render_context.h"
#include "render/render_target.h"
#include "render/scene/input_dispatcher.h"
#include "shell/tray/tray_theme_path_index.h"
#include "shell/wayland/hyprland/focus_grab_service.h"
#include "shell/wayland/layer_shell.h"
#include "shell/wayland/layer_surface.h"
#include "system/icon_resolver.h"
#include "wayland/popup_surface.h"
#include "wayland/wayland_connection.h"
#include "wayland/wayland_seat.h"
#include "xdg-shell-client-protocol.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <system_error>
#include <utility>

namespace ii::bar {

  namespace {

    constexpr Logger kLog("ii-tray");

    // Keep the popups on the output: slide along the edge, flip to the other side when there is no room.
    constexpr std::uint32_t kPopupAdjust = XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X
        | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y
        | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X
        | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y;

    std::int32_t px(float value) { return static_cast<std::int32_t>(std::lround(value)); }

    std::uint32_t extent(float value) { return static_cast<std::uint32_t>(std::max(1.0F, std::ceil(value))); }

    // trayPopupBounds() on the output a popup opens on.
    LayoutSize popupBoundsOn(const WaylandConnection& wayland, wl_output* output, const BarOptions& bar) {
      const WaylandOutput* known = wayland.findOutputByWl(output);
      return trayPopupBounds(
          bar, known != nullptr ? static_cast<float>(known->effectiveLogicalWidth()) : 0.0F,
          known != nullptr ? static_cast<float>(known->effectiveLogicalHeight()) : 0.0F
      );
    }

    // The icon a Quickshell IconImage shows for an item: an absolute path is the file itself; else the item's own
    // IconThemePath, then the icon theme.
    std::string
    resolveTrayIcon(IconResolver& resolver, const std::string& name, const std::string& themePath, int size) {
      if (name.empty()) {
        return {};
      }
      if (name.front() == '/') {
        std::error_code error;
        return std::filesystem::is_regular_file(name, error) ? name : std::string{};
      }
      if (!themePath.empty()) {
        if (std::string themed = tray::ThemePathIconStore::instance().resolve(themePath, name); !themed.empty()) {
          return themed;
        }
      }
      return resolver.resolve(name, size);
    }

  } // namespace

  std::uint32_t xdgAnchorFor(kit::PopupEdge edge) noexcept {
    switch (edge) {
    case kit::PopupEdge::Top:
      return XDG_POSITIONER_ANCHOR_TOP;
    case kit::PopupEdge::Bottom:
      return XDG_POSITIONER_ANCHOR_BOTTOM;
    case kit::PopupEdge::Left:
      return XDG_POSITIONER_ANCHOR_LEFT;
    case kit::PopupEdge::Right:
      return XDG_POSITIONER_ANCHOR_RIGHT;
    }
    return XDG_POSITIONER_ANCHOR_BOTTOM;
  }

  std::uint32_t xdgGravityFor(kit::PopupEdge edge) noexcept {
    switch (edge) {
    case kit::PopupEdge::Top:
      return XDG_POSITIONER_GRAVITY_TOP;
    case kit::PopupEdge::Bottom:
      return XDG_POSITIONER_GRAVITY_BOTTOM;
    case kit::PopupEdge::Left:
      return XDG_POSITIONER_GRAVITY_LEFT;
    case kit::PopupEdge::Right:
      return XDG_POSITIONER_GRAVITY_RIGHT;
    }
    return XDG_POSITIONER_GRAVITY_BOTTOM;
  }

  kit::PopupEdge trayMenuEdge(const BarOptions& bar) noexcept {
    if (bar.vertical) {
      return bar.bottom ? kit::PopupEdge::Left : kit::PopupEdge::Right;
    }
    return bar.bottom ? kit::PopupEdge::Top : kit::PopupEdge::Bottom;
  }

  TrayMenuAttach trayMenuAttach(const BarOptions& bar) noexcept {
    if (bar.vertical) {
      return TrayMenuAttach::Center;
    }
    return bar.bottom ? TrayMenuAttach::Bottom : TrayMenuAttach::Top;
  }

  kit::PopupEdge trayTooltipEdge(const BarOptions& bar) noexcept {
    return !bar.bottom && !bar.vertical ? kit::PopupEdge::Bottom : kit::PopupEdge::Top;
  }

  LayoutSize trayPopupBounds(const BarOptions& bar, float outputWidth, float outputHeight) noexcept {
    const auto bound = [](float value) {
      return std::isfinite(value) && value > 0.0F ? std::floor(value) : std::numeric_limits<float>::max();
    };
    const float barHeight = bar.vertical ? 0.0F : kit::Appearance::barHeight(bar.cornerStyle);
    return LayoutSize{.width = bound(outputWidth / 2.0F), .height = bound(outputHeight - barHeight)};
  }

  TrayOverflowGrid::TrayOverflowGrid(const kit::Appearance& appearance, SysTrayHooks& hooks)
      : m_appearance(appearance), m_hooks(hooks) {}

  TrayOverflowGrid::~TrayOverflowGrid() {
    for (SysTrayItem* item : m_items) {
      (void)removeChild(item);
    }
  }

  void TrayOverflowGrid::setItems(const std::vector<TrayItemInfo>& items, bool monochrome) {
    syncTrayItems(*this, m_items, items, m_appearance, m_hooks, monochrome);
    const std::size_t columns = std::max<std::size_t>(1, overflowColumns(m_items.size()));
    const std::size_t rows = (m_items.size() + columns - 1) / columns;
    const std::size_t usedColumns = std::min(columns, m_items.size());
    const auto span = [](std::size_t count) {
      return count == 0 ? 0.0F
                        : static_cast<float>(count) * SysTrayItem::kSize + static_cast<float>(count - 1) * kSpacing;
    };
    setSize(span(usedColumns), span(rows));
    for (std::size_t i = 0; i < m_items.size(); ++i) {
      m_items[i]->setPosition(
          static_cast<float>(i % columns) * (SysTrayItem::kSize + kSpacing),
          static_cast<float>(i / columns) * (SysTrayItem::kSize + kSpacing)
      );
      m_items[i]->setSize(SysTrayItem::kSize, SysTrayItem::kSize);
    }
  }

  // A popup surface with its own animations, input and scene.
  struct SysTrayHost::Window {
    // Declared first so it outlives the surface and the scene that use it.
    AnimationManager animations;
    std::unique_ptr<Surface> surface;
    InputDispatcher dispatcher;
    std::unique_ptr<Node> root;
    bool pointerInside = false;

    void attach() {
      Node* scene = root.get();
      surface->setAnimationManager(&animations);
      surface->setConfigureCallback([this](std::uint32_t, std::uint32_t) { surface->requestLayout(); });
      surface->setPrepareFrameCallback([this, scene](bool, bool needsLayout) {
        if (needsLayout) {
          UiPhaseScope layoutPhase(UiPhase::Layout);
          scene->layout(surface->renderTarget().renderer());
        }
      });
      surface->setSceneRoot(scene);
      dispatcher.setSceneRoot(scene);
    }
  };

  SysTrayHost::Service
  SysTrayHost::serviceFor(TrayService* tray, std::function<bool(const std::vector<std::string>&)> setPinnedItems) {
    Service service;
    service.setPinnedItems = std::move(setPinnedItems);
    auto resolver = std::make_shared<IconResolver>();
    service.iconPath = [resolver](const TrayIconChoice& icon, int size) {
      return resolveTrayIcon(*resolver, icon.name, icon.themePath, size);
    };
    service.themeIconPath = [resolver](const std::string& name, int size) {
      return resolveTrayIcon(*resolver, name, {}, size);
    };
    if (tray == nullptr) {
      return service;
    }
    service.items = [tray] { return tray->items(); };
    service.activate = [tray](const std::string& id) {
      if (!tray->activateItem(id)) {
        kLog.debug("could not activate tray item {}", id);
      }
    };
    service.menuEntries = [tray](const std::string& id, std::int32_t parentId) {
      return parentId == 0 ? tray->menuEntries(id) : tray->menuEntriesForParent(id, parentId);
    };
    service.triggerEntry = [tray](const std::string& id, std::int32_t entryId) {
      if (!tray->activateMenuEntry(id, entryId)) {
        kLog.debug("could not trigger menu entry {} of tray item {}", entryId, id);
      }
    };
    service.menuOpened = [tray](const std::string& id, std::int32_t parentId) { tray->notifyMenuOpened(id, parentId); };
    service.menuClosed = [tray](const std::string& id, std::int32_t parentId) { tray->notifyMenuClosed(id, parentId); };
    return service;
  }

  SysTrayHost::SysTrayHost(
      const kit::Appearance& appearance, Service service, WaylandConnection* wayland, RenderContext* renderContext
  )
      : m_appearance(appearance), m_service(std::move(service)), m_wayland(wayland), m_renderContext(renderContext) {
    if (m_wayland != nullptr) {
      // A theme path indexed after its icon was first looked up: the icons are looked up again.
      m_themeListener = tray::ThemePathIconStore::instance().addListener([this] {
        if (m_onIconsChanged) {
          m_onIconsChanged();
        }
      });
    }
  }

  SysTrayHost::~SysTrayHost() {
    *m_alive = false;
    if (m_themeListener != 0) {
      tray::ThemePathIconStore::instance().removeListener(m_themeListener);
    }
    m_shuttingDown = true;
    m_focusGrab.reset();
    m_tooltip.reset();
    m_menu.reset();
    m_overflow.reset();
    m_retired.clear();
  }

  void SysTrayHost::setOptions(const TrayOptions& options) {
    if (options == m_options) {
      return;
    }
    m_options = options;
    onTrayChanged();
  }

  std::vector<TrayItemInfo> SysTrayHost::items() const {
    return m_service.items ? m_service.items() : std::vector<TrayItemInfo>{};
  }

  void SysTrayHost::onTrayChanged() {
    syncOverflow();
    if (m_menuScene != nullptr) {
      m_menuScene->refresh();
    }
  }

  void SysTrayHost::togglePin(const std::string& id) {
    if (id.empty() || !m_service.setPinnedItems) {
      return;
    }
    if (!m_service.setPinnedItems(togglePinnedItem(m_options.pinnedItems, id))) {
      kLog.warn("could not write tray.pinnedItems");
    }
  }

  bool SysTrayHost::isPinned(const std::string& id) const {
    return trayItemShownPinned(splitTrayItems(items(), m_options), id);
  }

  void SysTrayHost::activate(SysTrayItem& item) {
    if (m_service.activate) {
      m_service.activate(item.item().id);
    }
  }

  void SysTrayHost::toggleMenu(SysTrayItem& item, std::uint32_t serial) {
    if (m_menuAnchor == &item) {
      closeMenu();
      return;
    }
    closeMenu();
    openMenu(item, serial);
  }

  void SysTrayHost::hoverChanged(SysTrayItem& item, bool hovered) {
    if (hovered) {
      showTooltip(item);
    } else if (m_tooltipItem == &item) {
      hideTooltip();
    }
  }

  void SysTrayHost::toggleOverflow(SysTray& tray) {
    if (m_overflowOwner == &tray) {
      // trayOverflowOpen = !trayOverflowOpen
      const bool open = !tray.overflowOpen();
      tray.setOverflowOpen(open);
      if (open && m_wayland != nullptr) {
        m_overflowOutput = m_wayland->lastPointerOutput();
      }
    } else {
      if (m_overflowOwner != nullptr) {
        m_overflowOwner->setOverflowOpen(false);
      }
      closeOverflowWindow();
      m_overflowOwner = &tray;
      m_overflowOutput = m_wayland != nullptr ? m_wayland->lastPointerOutput() : nullptr;
      tray.setOverflowOpen(true);
    }
    float x = 0.0F;
    float y = 0.0F;
    const kit::RippleButton& button = tray.overflowButton();
    Node::absolutePosition(&button, x, y);
    m_overflowTarget = kit::PopupTarget{.x = x, .y = y, .width = button.width(), .height = button.height()};
    syncOverflow();
  }

  std::string SysTrayHost::iconPath(const TrayIconChoice& icon, int size) {
    return m_service.iconPath ? m_service.iconPath(icon, size) : std::string{};
  }

  void SysTrayHost::released(const Node& node) noexcept {
    if (m_shuttingDown) {
      return;
    }
    if (m_overflowOwner != nullptr && &node == static_cast<const Node*>(m_overflowOwner)) {
      m_overflowOwner = nullptr;
      closeOverflowWindow();
    }
    if (&node == m_menuAnchor) {
      closeMenu();
    }
    if (&node == m_tooltipItem) {
      hideTooltip();
    }
  }

  void SysTrayHost::closePopups() {
    if (m_overflowOwner != nullptr) {
      m_overflowOwner->setOverflowOpen(false);
    }
    // The menu first: it may be a child of the overflow popup.
    closeMenu();
    closeOverflowWindow();
  }

  TrayMenuSource SysTrayHost::menuSource(const std::string& itemId) const {
    const Service& service = m_service;
    return TrayMenuSource{
        .entries =
            [&service, itemId](std::int32_t parentId) {
              return service.menuEntries ? service.menuEntries(itemId, parentId) : std::vector<TrayMenuEntry>{};
            },
        .trigger =
            [&service, itemId](std::int32_t entryId) {
              if (service.triggerEntry) {
                service.triggerEntry(itemId, entryId);
              }
            },
        .opened =
            [&service, itemId](std::int32_t parentId) {
              if (service.menuOpened) {
                service.menuOpened(itemId, parentId);
              }
            },
        .closed =
            [&service, itemId](std::int32_t parentId) {
              if (service.menuClosed) {
                service.menuClosed(itemId, parentId);
              }
            },
        .iconPath = service.themeIconPath,
    };
  }

  void SysTrayHost::syncOverflow() {
    // StyledPopup.active: trayOverflowOpen && unpinnedItems.length > 0. Running out of overflow items hides the popup
    // but leaves trayOverflowOpen as it was, as SysTray.qml does. The split is taken from the current options rather
    // than the owner's cached one, which only catches up on the next relayout (a pin from an overflow menu).
    const TraySplit split = splitTrayItems(items(), m_options);
    const bool shown = m_overflowOwner != nullptr
        && m_overflowOwner->overflowOpen()
        && !split.unpinned.empty()
        && m_wayland != nullptr
        && m_renderContext != nullptr
        && m_overflowOutput != nullptr;
    if (!shown) {
      closeOverflowWindow();
      return;
    }

    const bool created = m_overflow == nullptr;
    std::unique_ptr<Node> grid;
    if (created) {
      grid = std::make_unique<TrayOverflowGrid>(m_appearance, *this);
      m_overflowGrid = static_cast<TrayOverflowGrid*>(grid.get());
    } else {
      // Keep the items (their hover and press state): move the grid into the new card.
      grid = m_overflowGrid->parent()->removeChild(m_overflowGrid);
    }
    m_overflowGrid->setItems(split.unpinned, m_options.monochromeIcons);

    const WaylandOutput* output = m_wayland->findOutputByWl(m_overflowOutput);
    kit::PopupBarLayout layout(
        output != nullptr ? static_cast<float>(output->effectiveLogicalWidth()) : 0.0F,
        output != nullptr ? static_cast<float>(output->effectiveLogicalHeight()) : 0.0F
    );
    layout.vertical = m_bar.vertical;
    layout.bottom = m_bar.bottom;
    layout.barHeight = kit::Appearance::barHeight(m_bar.cornerStyle);
    layout.verticalBarWidth = kit::Appearance::verticalBarWidth(m_bar.cornerStyle);
    const kit::PopupPlacement placement =
        kit::placePopup(layout, m_overflowTarget, m_overflowGrid->width(), m_overflowGrid->height());

    auto card = std::make_unique<kit::PopupCard>(m_appearance);
    card->setContent(std::move(grid), placement);
    const std::vector<InputRect> region{InputRect{
        .x = px(placement.cardX),
        .y = px(placement.cardY),
        .width = px(placement.cardWidth),
        .height = px(placement.cardHeight),
    }};

    if (!created) {
      auto previous = std::move(m_overflow->root);
      m_overflow->root = std::move(card);
      m_overflow->attach();
      previous.reset();
      auto* surface = static_cast<LayerSurface*>(m_overflow->surface.get());
      surface->setMargins(placement.marginTop, placement.marginRight, placement.marginBottom, placement.marginLeft);
      surface->setAnchorAndSize(placement.anchor, placement.width, placement.height);
      surface->setInputRegion(region);
      surface->requestLayout();
      return;
    }

    auto window = std::make_unique<Window>();
    window->root = std::move(card);
    window->root->setAnimationManager(&window->animations);
    window->surface = std::make_unique<LayerSurface>(
        *m_wayland,
        LayerSurfaceConfig{
            .nameSpace = kit::Popup::kNamespace,
            .layer = LayerShellLayer::Overlay,
            .anchor = placement.anchor,
            .width = placement.width,
            .height = placement.height,
            .exclusiveZone = -1,
            .marginTop = placement.marginTop,
            .marginRight = placement.marginRight,
            .marginBottom = placement.marginBottom,
            .marginLeft = placement.marginLeft,
            .keyboard = LayerShellKeyboard::None,
            .defaultWidth = placement.width,
            .defaultHeight = placement.height,
        }
    );
    window->surface->setRenderContext(m_renderContext);
    window->attach();
    if (!static_cast<LayerSurface*>(window->surface.get())->initialize(m_overflowOutput)) {
      kLog.warn("failed to initialize the tray overflow popup");
      m_overflowGrid = nullptr;
      return;
    }
    window->surface->setInputRegion(region);
    m_overflow = std::move(window);
    scheduleGrab();
  }

  void SysTrayHost::openMenu(SysTrayItem& item, std::uint32_t serial) {
    if (m_wayland == nullptr || m_renderContext == nullptr) {
      return;
    }
    // The menu hangs off the surface the item was pressed on: the bar, or the overflow popup.
    wl_surface* parentSurface = m_wayland->lastPointerSurface();
    zwlr_layer_surface_v1* parent = m_wayland->extension<LayerShell>().layerSurfaceFor(parentSurface);
    wl_output* output = m_wayland->lastPointerOutput();
    if (parent == nullptr || output == nullptr) {
      kLog.debug("tray menu: no surface to anchor to");
      return;
    }

    const TrayItemInfo& info = item.item();
    auto menu = std::make_unique<SysTrayMenu>(
        m_appearance, menuSource(info.id), trayItemId(info), trayMenuAttach(m_bar),
        SysTrayMenu::Callbacks{
            .dismiss = [this] { closeMenu(); },
            .togglePin = [this, id = trayItemId(info)] { togglePin(id); },
            .pinned = [this, id = trayItemId(info)] { return isPinned(id); },
            .resized = [this] { resizeMenu(); },
        }
    );
    const LayoutSize bounds = popupBoundsOn(*m_wayland, output, m_bar);
    menu->setMaxWindowSize(bounds.width, bounds.height);
    ScaledRenderer measure(*m_renderContext, 1.0F);
    const LayoutSize size = menu->windowSize(measure);
    menu->setSize(size.width, size.height);

    float x = 0.0F;
    float y = 0.0F;
    Node::absolutePosition(&item, x, y);
    const kit::PopupEdge edge = trayMenuEdge(m_bar);
    // On Hyprland the focus grab closes the menu on a click elsewhere, and an xdg_popup grab would fight it.
    const bool focusGrab = m_wayland->extension<FocusGrabService>().available();
    const PopupSurfaceConfig config{
        .anchorX = px(x),
        .anchorY = px(y),
        .anchorWidth = std::max(1, px(item.width())),
        .anchorHeight = std::max(1, px(item.height())),
        .width = extent(size.width),
        .height = extent(size.height),
        .anchor = xdgAnchorFor(edge),
        .gravity = xdgGravityFor(edge),
        .constraintAdjustment = kPopupAdjust,
        .serial = serial != 0 ? serial : m_wayland->lastInputSerial(),
        .grab = !focusGrab,
    };

    auto window = std::make_unique<Window>();
    m_menuScene = menu.get();
    window->root = std::move(menu);
    window->root->setAnimationManager(&window->animations);
    auto surface = std::make_unique<PopupSurface>(*m_wayland);
    surface->setRenderContext(m_renderContext);
    // popup_done arrives inside the surface's own handler; it is closed after that returns.
    surface->setDismissedCallback([this, alive = std::weak_ptr<bool>(m_alive), raw = window.get()] {
      DeferredCall::callLater([this, alive, raw] {
        if (const auto guard = alive.lock(); guard && *guard && m_menu.get() == raw) {
          closeMenu();
        }
      });
    });
    auto* popup = surface.get();
    window->surface = std::move(surface);
    window->attach();
    const Window* raw = window.get();
    m_menu = std::move(window);
    m_menuAnchor = &item;
    // The initial roundtrip dispatches events, which may already have replaced or closed this menu.
    if (!popup->initialize(LayerShell::popupAttach(parent), output, config)) {
      kLog.warn("failed to initialize the tray menu popup");
      if (m_menu.get() == raw) {
        closeMenu();
      }
      return;
    }
    scheduleGrab();
  }

  void SysTrayHost::resizeMenu() {
    if (m_menu == nullptr || m_menuScene == nullptr || m_renderContext == nullptr) {
      return;
    }
    ScaledRenderer measure(*m_renderContext, 1.0F);
    const LayoutSize size = m_menuScene->windowSize(measure);
    if (size.width == m_menuScene->width() && size.height == m_menuScene->height()) {
      m_menu->surface->requestLayout();
      return;
    }
    m_menuScene->setSize(size.width, size.height);
    (void)static_cast<PopupSurface*>(m_menu->surface.get())->resize(extent(size.width), extent(size.height), false);
    m_menu->surface->requestLayout();
  }

  void SysTrayHost::showTooltip(SysTrayItem& item) {
    showTooltip(item, trayTooltip(item.item(), m_options), trayTooltipEdge(m_bar));
  }

  void SysTrayHost::hideTooltip(const Node& anchor) {
    if (m_tooltipItem == &anchor) {
      hideTooltip();
    }
  }

  void SysTrayHost::showTooltip(const Node& item, std::string text, kit::PopupEdge edge) {
    hideTooltip();
    m_tooltipItem = &item;
    m_tooltipText = std::move(text);
    if (m_wayland == nullptr || m_renderContext == nullptr) {
      return;
    }
    wl_surface* parentSurface = m_wayland->lastPointerSurface();
    zwlr_layer_surface_v1* parent = m_wayland->extension<LayerShell>().layerSurfaceFor(parentSurface);
    wl_output* output = m_wayland->lastPointerOutput();
    if (parent == nullptr || output == nullptr) {
      return;
    }

    auto bubble = std::make_unique<kit::TooltipBubble>(m_appearance);
    bubble->setText(m_tooltipText);
    // The text wraps (PopupToolTip's Text.Wrap) within the room on the output, cut after a few lines; the window
    // adds the bubble's padding and margin on each side.
    const LayoutSize bounds = popupBoundsOn(*m_wayland, output, m_bar);
    bubble->setMaxText(bounds.width - 4.0F * kit::TooltipBubble::kHorizontalPadding, kTrayTooltipMaxLines);
    ScaledRenderer measure(*m_renderContext, 1.0F);
    bubble->layout(measure);
    float x = 0.0F;
    float y = 0.0F;
    Node::absolutePosition(&item, x, y);
    const kit::TooltipPlacement placement =
        kit::placeTooltip(x, y, item.width(), item.height(), bubble->implicitWidth(), bubble->implicitHeight(), edge);
    bubble->setPosition(placement.bubbleX, placement.bubbleY);
    auto root = std::make_unique<Node>();
    root->setSize(placement.width, placement.height);
    auto* shownBubble = static_cast<kit::TooltipBubble*>(root->addChild(std::move(bubble)));

    auto window = std::make_unique<Window>();
    window->root = std::move(root);
    window->root->setAnimationManager(&window->animations);
    auto surface = std::make_unique<PopupSurface>(*m_wayland);
    surface->setRenderContext(m_renderContext);
    auto* popup = surface.get();
    window->surface = std::move(surface);
    window->attach();
    const Window* raw = window.get();
    m_tooltip = std::move(window);
    const PopupSurfaceConfig config{
        .anchorX = px(placement.anchorX),
        .anchorY = px(placement.anchorY),
        .anchorWidth = std::max(1, px(placement.anchorWidth)),
        .anchorHeight = std::max(1, px(placement.anchorHeight)),
        .width = extent(placement.width),
        .height = extent(placement.height),
        .anchor = xdgAnchorFor(placement.anchor),
        .gravity = xdgGravityFor(placement.gravity),
        .constraintAdjustment = placement.constraintAdjustment,
        .grab = false,
    };
    // The initial roundtrip dispatches events, which may already have replaced or hidden this tooltip.
    const bool initialized = popup->initialize(LayerShell::popupAttach(parent), output, config);
    if (m_tooltip.get() != raw) {
      return;
    }
    if (!initialized) {
      kLog.debug("failed to initialize the bar tooltip");
      hideTooltip();
      return;
    }
    // PopupToolTip.qml: `mask: Region { item: null }`, the pointer goes through.
    popup->setInputRegion({});
    shownBubble->setShown(true);
  }

  void SysTrayHost::closeMenu() {
    m_menuAnchor = nullptr;
    m_menuScene = nullptr;
    if (m_menu != nullptr) {
      retire(std::move(m_menu));
      scheduleGrab();
    }
  }

  void SysTrayHost::closeOverflowWindow() {
    m_overflowGrid = nullptr;
    if (m_overflow != nullptr) {
      retire(std::move(m_overflow));
      scheduleGrab();
    }
  }

  void SysTrayHost::hideTooltip() {
    m_tooltipItem = nullptr;
    m_tooltipText.clear();
    if (m_tooltip != nullptr) {
      retire(std::move(m_tooltip));
    }
  }

  void SysTrayHost::retire(std::unique_ptr<Window> window) {
    if (window == nullptr) {
      return;
    }
    // Hidden at once: the surface goes away now, the scene (which may be dispatching) on the next turn.
    window->surface.reset();
    const bool scheduled = !m_retired.empty();
    m_retired.push_back(std::move(window));
    if (scheduled || m_shuttingDown) {
      return;
    }
    DeferredCall::callLater([this, alive = std::weak_ptr<bool>(m_alive)] {
      if (const auto guard = alive.lock(); guard && *guard) {
        auto retired = std::move(m_retired);
        m_retired.clear();
        retired.clear();
      }
    });
  }

  void SysTrayHost::scheduleGrab() {
    if (m_wayland == nullptr || !m_wayland->extension<FocusGrabService>().available()) {
      return;
    }
    // HyprlandFocusGrab { windows: [overflow popup, active menu] }. The surfaces must be mapped before the grab is
    // committed, so it is done on the next turn.
    DeferredCall::callLater([this, alive = std::weak_ptr<bool>(m_alive)] {
      const auto guard = alive.lock();
      if (!guard || !*guard) {
        return;
      }
      m_focusGrab.reset();
      if (m_overflow == nullptr && m_menu == nullptr) {
        return;
      }
      m_focusGrab = m_wayland->extension<FocusGrabService>().createGrab();
      if (m_focusGrab == nullptr) {
        return;
      }
      m_focusGrab->setOnCleared([this, alive = std::weak_ptr<bool>(m_alive)] {
        if (const auto inner = alive.lock(); inner && *inner) {
          closePopups();
        }
      });
      for (const Window* window : {m_overflow.get(), m_menu.get()}) {
        if (window != nullptr && window->surface != nullptr) {
          m_focusGrab->addSurface(window->surface->wlSurface());
        }
      }
      m_focusGrab->commit();
    });
  }

  bool SysTrayHost::routeTo(Window& window, const PointerEvent& event) {
    if (window.surface == nullptr) {
      return false;
    }
    const bool onSurface = event.surface != nullptr && event.surface == window.surface->wlSurface();
    const auto x = static_cast<float>(event.sx);
    const auto y = static_cast<float>(event.sy);
    switch (event.type) {
    case PointerEvent::Type::Enter:
      if (!onSurface) {
        return false;
      }
      window.pointerInside = true;
      window.dispatcher.pointerEnter(x, y, event.serial);
      return true;
    case PointerEvent::Type::Leave:
      if (!onSurface) {
        return false;
      }
      window.pointerInside = false;
      window.dispatcher.pointerLeave();
      return true;
    case PointerEvent::Type::Motion:
      if (!onSurface && !window.pointerInside) {
        return false;
      }
      window.dispatcher.pointerMotion(x, y, 0);
      return true;
    case PointerEvent::Type::Button:
      if (!onSurface && !window.pointerInside) {
        return false;
      }
      (void)window.dispatcher.pointerButton(x, y, event.button, event.pressed, event.serial, event.time, event.touch);
      return true;
    case PointerEvent::Type::Axis:
      if (!onSurface && !window.pointerInside) {
        return false;
      }
      (void)window.dispatcher.pointerAxis(
          x, y, event.axis, event.axisSource, event.axisValue, event.axisDiscrete, event.axisValue120, event.axisLines,
          event.axisGestureSerial
      );
      return true;
    }
    return false;
  }

  bool SysTrayHost::onPointerEvent(const PointerEvent& event) {
    // The menu first: it sits above the overflow popup it may have come from.
    if (m_menu != nullptr && routeTo(*m_menu, event)) {
      return true;
    }
    return m_overflow != nullptr && routeTo(*m_overflow, event);
  }

} // namespace ii::bar
