#include "render/scene/box_shadow_node.h"

#include "render/scene/rect_node.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace {

  float shadowBlurRadius(const BoxShadowStyle& style) noexcept {
    return std::max(style.blur, 0.0F) * BoxShadowNode::kBlurToRadius;
  }

  // The shadow rectangle's radius for a caster radius grown by the spread, never negative.
  float grown(float radius, float spread) noexcept { return std::max(radius + spread, 0.0F); }

} // namespace

BoxShadowNode::BoxShadowNode() {
  auto shadow = std::make_unique<RectNode>();
  m_shadow = static_cast<RectNode*>(addChild(std::move(shadow)));
  setHitTestVisible(false);
}

void BoxShadowNode::setStyle(const BoxShadowStyle& style) {
  if (m_style == style) {
    return;
  }
  m_style = style;
  setBlurRadius(shadowBlurRadius(style));
  relayout();
}

void BoxShadowNode::setBox(float x, float y, float width, float height) {
  if (m_boxX == x && m_boxY == y && m_boxWidth == width && m_boxHeight == height) {
    return;
  }
  m_boxX = x;
  m_boxY = y;
  m_boxWidth = width;
  m_boxHeight = height;
  relayout();
}

float BoxShadowNode::bleedFor(const BoxShadowStyle& style) noexcept {
  const float shift = std::max(std::abs(style.offsetX), std::abs(style.offsetY));
  return std::ceil(shadowBlurRadius(style) + std::max(style.spread, 0.0F) + shift);
}

void BoxShadowNode::relayout() {
  const float pad = bleed();
  setPosition(m_boxX - pad, m_boxY - pad);
  setSize(m_boxWidth + pad * 2.0F, m_boxHeight + pad * 2.0F);

  const float spread = m_style.spread;
  // Never invert a rectangle that shrinks past its own size.
  const float width = std::max(m_boxWidth + spread * 2.0F, 0.0F);
  const float height = std::max(m_boxHeight + spread * 2.0F, 0.0F);
  m_shadow->setPosition(pad + m_style.offsetX - spread, pad + m_style.offsetY - spread);
  m_shadow->setSize(width, height);

  RoundedRectStyle rect;
  rect.fill = m_style.color;
  rect.radius = Radii(
      grown(m_style.radius.tl, spread), grown(m_style.radius.tr, spread), grown(m_style.radius.br, spread),
      grown(m_style.radius.bl, spread)
  );
  m_shadow->setStyle(rect);
}
