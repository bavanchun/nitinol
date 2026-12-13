#pragma once

#include "ii/bar/sys_tray_model.h"
#include "ii/kit/animated_float.h"
#include "ii/kit/appearance.h"
#include "ii/kit/material_symbol.h"
#include "ii/kit/ripple_button.h"
#include "ii/kit/styled_text.h"
#include "render/scene/input_area.h"
#include "render/scene/node.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class Image;
class Renderer;

namespace ii::bar {

  class SysTray;
  class SysTrayItem;

  // What the tray's icons and overflow button ask of whoever owns the popups and talks to the tray service
  // (SysTrayHost). It must outlive every SysTray and SysTrayItem that uses it; they tell it when they go.
  class SysTrayHooks {
  public:
    virtual ~SysTrayHooks() = default;

    // Left press: item.activate().
    virtual void activate(SysTrayItem& item) = 0;
    // Right press on an item with a menu: open its menu, or close it when it is the one open. `serial` is the press's.
    virtual void toggleMenu(SysTrayItem& item, std::uint32_t serial) = 0;
    // The pointer entered or left the item (its tooltip).
    virtual void hoverChanged(SysTrayItem& item, bool hovered) = 0;
    // The overflow button's press: trayOverflowOpen = !trayOverflowOpen.
    virtual void toggleOverflow(SysTray& tray) = 0;
    // The file of a theme icon, or empty when the theme has none. `size` is in buffer pixels.
    [[nodiscard]] virtual std::string iconPath(const TrayIconChoice& icon, int size) = 0;
    // The node is being destroyed: drop any popup anchored on it.
    virtual void released(const Node& node) noexcept = 0;
  };

  // SystemTrayItem.icon drawn at the item's size. With tray.monochromeIcons it is SysTrayItem.qml's Desaturate (0.8)
  // under a ColorOverlay of the layer 0 text colour at 10 %: the image at 20 % saturation, with the same image above
  // it as an alpha mask in that colour. The theme icon is preferred; the pixmap is the fallback.
  class TrayIcon : public Node {
  public:
    explicit TrayIcon(const kit::Appearance& appearance);
    TrayIcon(kit::Appearance&&) = delete;
    TrayIcon(const kit::Appearance&&) = delete;

    // `path` is the resolved theme icon (empty for none); `choice` holds the pixmap fallback.
    void setSource(std::string path, const TrayIconChoice& choice);
    void setMonochrome(bool monochrome);
    [[nodiscard]] bool monochrome() const noexcept { return m_monochrome; }
    [[nodiscard]] const std::string& path() const noexcept { return m_path; }
    // A source is loaded (file or pixmap).
    [[nodiscard]] bool loaded() const noexcept;

    void setSize(float width, float height) override;

  protected:
    void doLayout(Renderer& renderer) override;

  private:
    void applyLook();

    const kit::Appearance& m_appearance;
    Image* m_image = nullptr;
    Image* m_overlay = nullptr;
    std::string m_path;
    std::vector<std::uint8_t> m_pixels;
    std::int32_t m_pixelsWidth = 0;
    std::int32_t m_pixelsHeight = 0;
    bool m_monochrome = true;
    bool m_dirty = false;
    bool m_loadedOnce = false;
  };

  // SysTrayItem.qml: one tray item, a 20 px wide area as tall as its row with the icon centred. Left press activates
  // the item, right press toggles its menu (items without one ignore it), hovering shows its tooltip.
  class SysTrayItem : public InputArea {
  public:
    static constexpr float kSize = 20.0F;

    SysTrayItem(const kit::Appearance& appearance, SysTrayHooks& hooks, const TrayItemInfo& item, bool monochrome);
    SysTrayItem(kit::Appearance&&, SysTrayHooks&, const TrayItemInfo&, bool) = delete;
    SysTrayItem(const kit::Appearance&&, SysTrayHooks&, const TrayItemInfo&, bool) = delete;
    ~SysTrayItem() override;

    SysTrayItem(const SysTrayItem&) = delete;
    SysTrayItem& operator=(const SysTrayItem&) = delete;

    void setItem(const TrayItemInfo& item);
    void setMonochrome(bool monochrome) { m_icon->setMonochrome(monochrome); }
    [[nodiscard]] const TrayItemInfo& item() const noexcept { return m_item; }
    [[nodiscard]] TrayIcon& icon() const noexcept { return *m_icon; }

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    SysTrayHooks& m_hooks;
    TrayItemInfo m_item;
    TrayIcon* m_icon = nullptr;
    bool m_iconDirty = true;
  };

  // Keeps `items` (children of `parent`) in line with `infos`, in their order: an item whose service id is still
  // there is kept (with its hover and press state) and updated, new ones are added, gone ones are removed.
  void syncTrayItems(
      Node& parent, std::vector<SysTrayItem*>& items, const std::vector<TrayItemInfo>& infos,
      const kit::Appearance& appearance, SysTrayHooks& hooks, bool monochrome
  );

  // SysTray.qml: the overflow button (when some items are in the overflow menu), the pinned items, and a "•"
  // separator (while there is any tray item at all), 15 px apart in a row as tall as the bar.
  //
  // refresh() reads the items again (call it when the tray changed). The overflow popup and the menus are the
  // hooks' business: setOverflowOpen() only turns the button and its arrow.
  //
  // Placement: the bar's right section, 5 px left of the right sidebar button, only at full width
  // (BarContent.qml: `visible: useShortenedForm === 0`, `invertSide: bar.bottom`).
  class SysTray : public Node {
  public:
    using ItemSource = std::function<std::vector<TrayItemInfo>()>;

    static constexpr float kColumnSpacing = 15.0F;
    static constexpr float kOverflowButtonSize = 24.0F;

    SysTray(const kit::Appearance& appearance, SysTrayHooks& hooks, ItemSource items);
    SysTray(kit::Appearance&&, SysTrayHooks&, ItemSource) = delete;
    SysTray(const kit::Appearance&&, SysTrayHooks&, ItemSource) = delete;
    ~SysTray() override;

    SysTray(const SysTray&) = delete;
    SysTray& operator=(const SysTray&) = delete;

    void setOptions(const TrayOptions& options, bool invertSide);
    void refresh();
    void setOverflowOpen(bool open);

    [[nodiscard]] bool overflowOpen() const noexcept { return m_overflowOpen; }
    [[nodiscard]] const TrayOptions& options() const noexcept { return m_options; }
    [[nodiscard]] const TraySplit& split() const noexcept { return m_split; }
    [[nodiscard]] std::size_t itemCount() const noexcept { return m_itemCount; }
    [[nodiscard]] kit::RippleButton& overflowButton() const noexcept { return *m_overflowButton; }
    [[nodiscard]] const kit::MaterialSymbol& overflowArrow() const noexcept { return *m_arrow; }
    [[nodiscard]] const std::vector<SysTrayItem*>& pinnedItems() const noexcept { return m_items; }
    [[nodiscard]] bool separatorShown() const noexcept;
    // The arrow's rotation as drawn now, in degrees.
    [[nodiscard]] float arrowDegrees() const noexcept { return m_rotation.value(); }

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    void apply();
    float place(Renderer& renderer, float height);

    const kit::Appearance& m_appearance;
    SysTrayHooks& m_hooks;
    ItemSource m_source;
    TrayOptions m_options;
    TraySplit m_split;
    std::size_t m_itemCount = 0;
    bool m_invertSide = false;
    bool m_overflowOpen = false;
    kit::RippleButton* m_overflowButton = nullptr;
    Node* m_arrowHolder = nullptr;
    kit::MaterialSymbol* m_arrow = nullptr;
    kit::StyledText* m_separator = nullptr;
    std::vector<SysTrayItem*> m_items;
    kit::AnimatedFloat m_rotation;
  };

} // namespace ii::bar
