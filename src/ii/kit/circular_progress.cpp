#include "ii/kit/circular_progress.h"

#include "ii/kit/appearance.h"
#include "ii/kit/text_layout.h"
#include "render/core/renderer.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace ii::kit {

  CircularProgress::CircularProgress(const Appearance& appearance, float size)
      : m_size(size), m_color(appearance.colors().colOnSecondaryContainer) {
    setSize(size, size);

    m_track = static_cast<RectNode*>(addChild(std::make_unique<RectNode>()));
    m_track->setSize(size, size);
    m_ring = static_cast<RingNode*>(addChild(std::make_unique<RingNode>()));

    auto maskRoot = std::make_unique<Node>();
    maskRoot->setSize(size, size);
    auto percent = std::make_unique<TextNode>();
    percent->setFontFamily(appearance.fonts().numbers);
    percent->setOpticalSizing(false);
    percent->setFontSize(12.0F);
    percent->setFontWeight(FontWeight::Medium);
    percent->setColor(rgba(0.0F, 0.0F, 0.0F, 1.0F));
    m_percent = static_cast<TextNode*>(maskRoot->addChild(std::move(percent)));
    m_maskRoot = setMask(std::move(maskRoot));
    setMaskInverted(true);

    updatePercentText();
    updateRing();
  }

  void CircularProgress::setAnimationManager(AnimationManager* manager) {
    const bool attach = animationManager() == nullptr && manager != nullptr;
    LayerNode::setAnimationManager(manager);
    if (attach && m_pendingAnimation && m_animationEnabled && m_value != 0.0F) {
      m_pendingAnimation = false;
      const float value = m_value;
      m_value = 0.0F;
      m_shown = 0.0F;
      setValue(value);
    }
  }

  void CircularProgress::setValue(float value) {
    if (std::isnan(value)) return;
    value = std::clamp(value, 0.0F, 1.0F);
    if (value == m_value) {
      return;
    }
    m_value = value;
    updatePercentText();

    AnimationManager* manager = animationManager();
    if (m_animation != 0 && manager != nullptr) {
      manager->cancel(m_animation);
    }
    m_animation = 0;
    if (manager == nullptr || !m_animationEnabled) {
      m_pendingAnimation = manager == nullptr && m_animationEnabled;
      m_shown = value;
      updateRing();
      return;
    }
    m_animation = manager->animate(
        m_shown, value, kAnimationMs, Easing::EaseOutCubic,
        [this](float shown) {
          m_shown = shown;
          updateRing();
        },
        [this] { m_animation = 0; }, this
    );
  }

  void CircularProgress::setColor(const Color& color) {
    if (color == m_color) {
      return;
    }
    m_color = color;
    updateRing();
  }

  void CircularProgress::setLightBleedingCompensation(bool enabled) {
    if (enabled == m_compensateBleeding) {
      return;
    }
    m_compensateBleeding = enabled;
    updateRing();
  }

  MaterialSymbol* CircularProgress::setIcon(std::string name, float iconSize, float fill) {
    auto icon = std::make_unique<MaterialSymbol>(std::move(name), iconSize, fill);
    icon->setColor(rgba(0.0F, 0.0F, 0.0F, 1.0F));
    if (m_percent != nullptr) {
      m_maskRoot->removeChild(m_percent);
      m_percent = nullptr;
    }
    if (m_icon != nullptr) {
      m_maskRoot->removeChild(m_icon);
    }
    m_icon = static_cast<MaterialSymbol*>(m_maskRoot->addChild(std::move(icon)));
    return m_icon;
  }

  void CircularProgress::updatePercentText() {
    if (m_percent != nullptr) {
      m_percent->setText(std::to_string(static_cast<int>(std::lround(m_value * 100.0F))));
    }
  }

  void CircularProgress::updateRing() {
    RoundedRectStyle trackStyle;
    trackStyle.fill = color_utils::transparentize(m_color, 0.5F);
    trackStyle.radius = Radii(m_size / 2.0F);
    m_track->setStyle(trackStyle);

    // The ring shader derives the sector radius from the node size (size / 2 - thickness / 2), while Qt's arc
    // radius is size / 2 - lineWidth / 2 - 0.5 when compensating. Shrinking the node by one pixel, centred, gives
    // the same radius.
    const float inset = m_compensateBleeding ? 0.5F : 0.0F;
    m_ring->setPosition(inset, inset);
    m_ring->setSize(m_size - 2.0F * inset, m_size - 2.0F * inset);

    RingStyle style;
    style.fill = m_color;
    style.track = Color{0.0F, 0.0F, 0.0F, 0.0F};
    style.thickness = kLineWidth;
    style.progress = m_shown;
    style.pie = true;
    m_ring->setStyle(style);
  }

  void CircularProgress::doLayout(Renderer& renderer) {
    LayerNode::doLayout(renderer);
    if (m_percent != nullptr) {
      centerTextNode(renderer, *m_percent, m_size, m_size);
    }
    if (m_icon != nullptr) {
      centerTextNode(renderer, *m_icon, m_size, m_size);
    }
  }

} // namespace ii::kit
