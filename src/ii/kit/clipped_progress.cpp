#include "ii/kit/clipped_progress.h"

#include "ii/kit/text_layout.h"
#include "ii/kit/tokens.h"
#include "render/core/renderer.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace ii::kit {

  ClippedProgress::ClippedProgress(const Appearance& appearance, bool vertical)
      : m_vertical(vertical), m_highlight(appearance.colors().colOnSecondaryContainer) {
    auto pill = std::make_unique<LayerNode>();
    m_track = static_cast<RectNode*>(pill->addChild(std::make_unique<RectNode>()));
    m_fill = static_cast<RectNode*>(pill->addChild(std::make_unique<RectNode>()));
    m_pillMask = static_cast<RectNode*>(pill->setMask(std::make_unique<RectNode>()));
    m_pill = static_cast<LayerNode*>(addChild(std::move(pill)));

    auto textRoot = std::make_unique<Node>();
    auto text = std::make_unique<TextNode>();
    text->setFontFamily(appearance.fonts().numbers);
    text->setFontSize(13.0F);
    text->setColor(rgba(0.0F, 0.0F, 0.0F, 1.0F));
    m_text = static_cast<TextNode*>(textRoot->addChild(std::move(text)));
    m_textRoot = setMask(std::move(textRoot));
    setMaskInverted(true);

    update();
  }

  void ClippedProgress::setBarSize(float width, float height) {
    m_barWidth = width;
    m_barHeight = height;
    update();
  }

  void ClippedProgress::setValue(float value) {
    value = std::clamp(value, 0.0F, 1.0F);
    if (value == m_value) {
      return;
    }
    m_value = value;
    update();
  }

  void ClippedProgress::setHighlightColor(const Color& color) {
    m_highlight = color;
    update();
  }

  void ClippedProgress::setRadius(float radius) {
    m_radius = radius;
    update();
  }

  void ClippedProgress::setText(std::string text) {
    m_customText = true;
    m_text->setText(std::move(text));
    update();
  }

  void
  ClippedProgress::setLeadingIcon(std::string name, float iconSize, float fill, float marginLeft, float marginRight) {
    m_iconMarginLeft = marginLeft;
    m_iconMarginRight = marginRight;
    if (m_icon == nullptr) {
      auto icon = std::make_unique<MaterialSymbol>(std::move(name), iconSize, fill);
      icon->setColor(rgba(0.0F, 0.0F, 0.0F, 1.0F));
      m_icon = static_cast<MaterialSymbol*>(m_textRoot->addChild(std::move(icon)));
    } else {
      m_icon->setText(std::move(name));
      m_icon->setIconSize(iconSize);
      m_icon->setFill(fill);
    }
    markLayoutDirty();
  }

  void ClippedProgress::clearLeadingIcon() {
    if (m_icon == nullptr) {
      return;
    }
    m_textRoot->removeChild(m_icon);
    m_icon = nullptr;
    markLayoutDirty();
  }

  void ClippedProgress::update() {
    if (!m_customText) {
      m_text->setText(std::to_string(static_cast<int>(std::lround(m_value * 100.0F))));
    }
    // Font.Medium with a three-character text, Font.DemiBold otherwise.
    m_text->setFontWeight(
        std::ranges::count_if(m_text->text(), [](unsigned char c) { return (c & 0xc0U) != 0x80U; }) > 2
            ? FontWeight::Medium
            : FontWeight::SemiBold
    );

    setSize(m_barWidth, m_barHeight);
    m_textRoot->setSize(m_barWidth, m_barHeight);
    m_pill->setSize(m_barWidth, m_barHeight);
    m_pillMask->setSize(m_barWidth, m_barHeight);
    m_track->setSize(m_barWidth, m_barHeight);

    const float radius = std::min(m_radius, std::min(m_barWidth, m_barHeight) / 2.0F);
    RoundedRectStyle trackStyle;
    trackStyle.fill = color_utils::transparentize(m_highlight, 0.5F);
    trackStyle.radius = Radii(radius);
    m_track->setStyle(trackStyle);

    RoundedRectStyle maskStyle;
    maskStyle.fill = rgba(1.0F, 1.0F, 1.0F, 1.0F);
    maskStyle.radius = Radii(radius);
    m_pillMask->setStyle(maskStyle);

    RoundedRectStyle fillStyle;
    fillStyle.fill = m_highlight;
    fillStyle.radius = Radii(static_cast<float>(tokens::rounding::unsharpen));
    m_fill->setStyle(fillStyle);
    if (m_vertical) {
      const float height = m_barHeight * m_value;
      m_fill->setPosition(0.0F, m_barHeight - height);
      m_fill->setSize(m_barWidth, height);
    } else {
      m_fill->setPosition(0.0F, 0.0F);
      m_fill->setSize(m_barWidth * m_value, m_barHeight);
    }
  }

  void ClippedProgress::doLayout(Renderer& renderer) {
    LayerNode::doLayout(renderer);
    if (m_icon == nullptr) {
      centerTextNode(renderer, *m_text, m_barWidth, m_barHeight);
      return;
    }
    const TextMetrics iconMetrics = renderer.measureText(m_icon->text(), m_icon->fontSize(), m_icon->font());
    const TextMetrics textMetrics = renderer.measureText(m_text->text(), m_text->fontSize(), m_text->font());
    const float iconCell = iconMetrics.width + m_iconMarginLeft + m_iconMarginRight;
    const float left = (m_barWidth - (iconCell + textMetrics.width)) / 2.0F;
    m_icon->setPosition(
        left + m_iconMarginLeft, (m_barHeight - (iconMetrics.bottom - iconMetrics.top)) / 2.0F - iconMetrics.top
    );
    m_text->setPosition(
        left + iconCell, (m_barHeight - (textMetrics.bottom - textMetrics.top)) / 2.0F - textMetrics.top
    );
  }

} // namespace ii::kit
