#include "ii/bar/sys_tray.h"

#include "ii/kit/anim.h"
#include "ii/kit/tokens.h"
#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "ui/controls/image.h"
#include "ui/palette.h"

#include <algorithm>
#include <cmath>
#include <linux/input-event-codes.h>
#include <numbers>
#include <unordered_map>
#include <utility>

namespace ii::bar {

  namespace {

    constexpr float kMoveFastMs = static_cast<float>(tokens::anim::elementMoveFast::duration_ms);
    // Desaturate.desaturation 0.8 leaves a fifth of the colour.
    constexpr float kMonochromeSaturation = 0.2F;
    // ColorUtils.transparentize(colOnLayer0, 0.9).
    constexpr float kMonochromeOverlayAlpha = 0.1F;

    float degreesToRadians(float degrees) { return degrees * std::numbers::pi_v<float> / 180.0F; }

  } // namespace

  TrayIcon::TrayIcon(const kit::Appearance& appearance) : m_appearance(appearance) {
    setHitTestVisible(false);
    auto image = std::make_unique<Image>();
    image->setFit(ImageFit::Contain);
    image->setHitTestVisible(false);
    m_image = static_cast<Image*>(addChild(std::move(image)));
    auto overlay = std::make_unique<Image>();
    overlay->setFit(ImageFit::Contain);
    overlay->setHitTestVisible(false);
    m_overlay = static_cast<Image*>(addChild(std::move(overlay)));
    applyLook();
  }

  void TrayIcon::setSource(std::string path, const TrayIconChoice& choice) {
    const bool usePixels = path.empty() && choice.hasPixmap();
    const std::vector<std::uint8_t> none;
    const std::vector<std::uint8_t>& pixels = usePixels ? *choice.pixels : none;
    const std::int32_t pixelsWidth = usePixels ? choice.width : 0;
    const std::int32_t pixelsHeight = usePixels ? choice.height : 0;
    if (path == m_path
        && pixels == m_pixels
        && pixelsWidth == m_pixelsWidth
        && pixelsHeight == m_pixelsHeight
        && m_loadedOnce) {
      return;
    }
    m_path = std::move(path);
    m_pixels = pixels;
    m_pixelsWidth = pixelsWidth;
    m_pixelsHeight = pixelsHeight;
    m_loadedOnce = true;
    m_dirty = true;
    markLayoutDirty();
  }

  void TrayIcon::setMonochrome(bool monochrome) {
    if (monochrome == m_monochrome) {
      return;
    }
    m_monochrome = monochrome;
    applyLook();
  }

  bool TrayIcon::loaded() const noexcept {
    return m_image->loadState() == ImageLoadState::Ready || m_image->loadState() == ImageLoadState::Loading;
  }

  void TrayIcon::applyLook() {
    m_image->setSaturation(m_monochrome ? kMonochromeSaturation : 1.0F);
    Color overlay = m_appearance.colors().colOnLayer0;
    overlay.a = kMonochromeOverlayAlpha;
    m_overlay->setForegroundTint(fixedColorSpec(overlay));
    m_overlay->setVisible(m_monochrome);
    markPaintDirty();
  }

  void TrayIcon::setSize(float width, float height) {
    Node::setSize(width, height);
    m_image->setSize(width, height);
    m_overlay->setSize(width, height);
  }

  void TrayIcon::doLayout(Renderer& renderer) {
    if (m_dirty) {
      m_dirty = false;
      const int target = static_cast<int>(std::round(std::max(width(), height())));
      for (Image* image : {m_image, m_overlay}) {
        if (!m_path.empty()) {
          image->setSourceFile(renderer, m_path, ImageSourceOptions{.targetSize = target, .mipmap = true});
        } else if (!m_pixels.empty()) {
          (void)image->setSourceRaw(
              renderer, m_pixels.data(), m_pixels.size(), m_pixelsWidth, m_pixelsHeight, 0, PixmapFormat::ARGB, true
          );
        } else {
          image->clear(renderer);
        }
      }
    }
    Node::doLayout(renderer);
  }

  SysTrayItem::SysTrayItem(
      const kit::Appearance& appearance, SysTrayHooks& hooks, const TrayItemInfo& item, bool monochrome
  )
      : m_hooks(hooks), m_item(item) {
    m_icon = static_cast<TrayIcon*>(addChild(std::make_unique<TrayIcon>(appearance)));
    m_icon->setMonochrome(monochrome);
    setAcceptedButtons(InputArea::buttonMask({BTN_LEFT, BTN_RIGHT}));
    setOnPress([this](const PointerData& data) {
      if (!data.pressed) {
        return;
      }
      if (data.button == BTN_LEFT) {
        m_hooks.activate(*this);
      } else if (data.button == BTN_RIGHT && trayItemHasMenu(m_item)) {
        m_hooks.toggleMenu(*this, data.serial);
      }
    });
    setOnEnter([this](const PointerData&) { m_hooks.hoverChanged(*this, true); });
    setOnLeave([this] { m_hooks.hoverChanged(*this, false); });
  }

  SysTrayItem::~SysTrayItem() { m_hooks.released(*this); }

  void SysTrayItem::setItem(const TrayItemInfo& item) {
    // The icon is looked up again: a theme path may have been indexed since. TrayIcon keeps a source that did not
    // change.
    m_item = item;
    m_iconDirty = true;
    markLayoutDirty();
  }

  LayoutSize SysTrayItem::doMeasure(Renderer& /*renderer*/, const LayoutConstraints& constraints) {
    return constraints.constrain(LayoutSize{.width = kSize, .height = kSize});
  }

  void SysTrayItem::doLayout(Renderer& renderer) {
    if (!sizeAssignedByLayout() && (width() <= 0.0F || height() <= 0.0F)) {
      setSize(kSize, kSize);
    }
    if (m_iconDirty) {
      m_iconDirty = false;
      const TrayIconChoice choice = trayIconChoice(m_item);
      const int raster = std::max(32, static_cast<int>(std::round(kSize * 2.0F)));
      m_icon->setSource(choice.name.empty() ? std::string{} : m_hooks.iconPath(choice, raster), choice);
    }
    // IconImage fills the item and keeps the icon's aspect: a kSize square in the middle.
    const float side = std::min(width(), height());
    m_icon->setPosition((width() - side) / 2.0F, (height() - side) / 2.0F);
    m_icon->setSize(side, side);
    InputArea::doLayout(renderer);
  }

  void syncTrayItems(
      Node& parent, std::vector<SysTrayItem*>& items, const std::vector<TrayItemInfo>& infos,
      const kit::Appearance& appearance, SysTrayHooks& hooks, bool monochrome
  ) {
    std::unordered_map<std::string, SysTrayItem*> existing;
    for (SysTrayItem* item : items) {
      existing.emplace(item->item().id, item);
    }
    std::vector<SysTrayItem*> next;
    next.reserve(infos.size());
    for (const TrayItemInfo& info : infos) {
      if (const auto it = existing.find(info.id); it != existing.end()) {
        it->second->setItem(info);
        it->second->setMonochrome(monochrome);
        next.push_back(it->second);
        existing.erase(it);
      } else {
        next.push_back(
            static_cast<SysTrayItem*>(
                parent.addChild(std::make_unique<SysTrayItem>(appearance, hooks, info, monochrome))
            )
        );
      }
    }
    for (auto& [id, item] : existing) {
      (void)parent.removeChild(item);
    }
    items = std::move(next);
    parent.markLayoutDirty();
  }

  SysTray::SysTray(const kit::Appearance& appearance, SysTrayHooks& hooks, ItemSource items)
      : m_appearance(appearance), m_hooks(hooks), m_source(std::move(items)),
        m_rotation(*this, 0.0F, kMoveFastMs, kit::bezier(tokens::anim::elementMoveFast::curve), [this](float degrees) {
          if (m_arrowHolder != nullptr) {
            m_arrowHolder->setRotation(degreesToRadians(degrees));
          }
        }) {
    const auto& c = appearance.colors();
    auto button = std::make_unique<kit::RippleButton>(appearance);
    kit::RippleButton::Colors colors = kit::RippleButton::Colors::fromAppearance(appearance);
    colors.backgroundToggled = c.colSecondaryContainer;
    colors.backgroundToggledHover = c.colSecondaryContainerHover;
    colors.rippleToggled = c.colSecondaryContainerActive;
    button->setColors(colors);
    button->setSize(kOverflowButtonSize, kOverflowButtonSize);
    button->setOnDown([this] { m_hooks.toggleOverflow(*this); });

    auto holder = std::make_unique<Node>();
    holder->setHitTestVisible(false);
    holder->setSize(kOverflowButtonSize, kOverflowButtonSize);
    auto arrow = std::make_unique<kit::MaterialSymbol>("expand_more", static_cast<float>(tokens::font_px::larger));
    arrow->setHitTestVisible(false);
    m_arrow = static_cast<kit::MaterialSymbol*>(holder->addChild(std::move(arrow)));
    m_arrowHolder = button->setContent(std::move(holder));
    m_overflowButton = static_cast<kit::RippleButton*>(addChild(std::move(button)));

    auto separator = std::make_unique<kit::StyledText>(appearance);
    separator->setPixelSize(static_cast<float>(tokens::font_px::larger));
    separator->setColor(c.colSubtext);
    separator->setText("•");
    m_separator = static_cast<kit::StyledText*>(addChild(std::move(separator)));

    apply();
    refresh();
  }

  SysTray::~SysTray() {
    m_hooks.released(*this);
    // The items tell the hooks as they go, while the tray is still whole.
    for (SysTrayItem* item : m_items) {
      (void)removeChild(item);
    }
    m_items.clear();
  }

  void SysTray::setOptions(const TrayOptions& options, bool invertSide) {
    const bool changed = !(options == m_options) || invertSide != m_invertSide;
    m_options = options;
    m_invertSide = invertSide;
    if (changed) {
      refresh();
      apply();
    }
  }

  void SysTray::refresh() {
    std::vector<TrayItemInfo> all = m_source ? m_source() : std::vector<TrayItemInfo>{};
    m_itemCount = all.size();
    m_split = splitTrayItems(all, m_options);
    syncTrayItems(*this, m_items, m_split.pinned, m_appearance, m_hooks, m_options.monochromeIcons);
    const bool overflow = !m_split.unpinned.empty();
    m_overflowButton->setVisible(overflow);
    m_separator->setVisible(separatorShown());
    markLayoutDirty();
  }

  void SysTray::setOverflowOpen(bool open) {
    if (open == m_overflowOpen) {
      return;
    }
    m_overflowOpen = open;
    apply();
  }

  bool SysTray::separatorShown() const noexcept { return m_itemCount > 0; }

  void SysTray::apply() {
    const auto& c = m_appearance.colors();
    m_overflowButton->setToggled(m_overflowOpen);
    m_arrow->setColor(m_overflowOpen ? c.colOnSecondaryContainer : c.colOnLayer2);
    m_rotation.set(overflowArrowDegrees(m_overflowOpen, false, m_invertSide));
    markPaintDirty();
  }

  float SysTray::place(Renderer& renderer, float height) {
    float x = 0.0F;
    bool first = true;
    const auto advance = [&](float width) {
      if (!first) {
        x += kColumnSpacing;
      }
      first = false;
      const float left = x;
      x += width;
      return left;
    };

    if (m_overflowButton->visible()) {
      const float left = advance(kOverflowButtonSize);
      m_overflowButton->setPosition(left, (height - kOverflowButtonSize) / 2.0F);
      m_overflowButton->setSize(kOverflowButtonSize, kOverflowButtonSize);
      // The symbol's ink centred in the button, which the holder turns about its centre.
      const TextMetrics glyph = renderer.measureText(m_arrow->text(), m_arrow->fontSize(), m_arrow->font());
      m_arrow->setPosition(
          (kOverflowButtonSize - glyph.width) / 2.0F, kOverflowButtonSize / 2.0F - (glyph.top + glyph.bottom) / 2.0F
      );
    }
    for (SysTrayItem* item : m_items) {
      const float left = advance(SysTrayItem::kSize);
      item->setPosition(left, 0.0F);
      item->setSize(SysTrayItem::kSize, height);
    }
    if (m_separator->visible()) {
      m_separator->measure(renderer);
      const float left = advance(m_separator->width());
      m_separator->setPosition(left, (height - m_separator->height()) / 2.0F);
    }
    return x;
  }

  LayoutSize SysTray::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
    const float width = place(renderer, kOverflowButtonSize);
    return constraints.constrain(LayoutSize{.width = width, .height = width > 0.0F ? kOverflowButtonSize : 0.0F});
  }

  void SysTray::doLayout(Renderer& renderer) {
    const float height = sizeAssignedByLayout() ? this->height() : tokens::sizes::baseBarHeight;
    const float width = place(renderer, height);
    if (!sizeAssignedByLayout()) {
      setSize(width, height);
    }
    Node::doLayout(renderer);
  }

} // namespace ii::bar
