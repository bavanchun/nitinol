#include "ii/kit/round_corner.h"

#include <memory>

namespace ii::kit {

  RoundCorner::RoundCorner(Corner corner, float size, const Color& color)
      : m_corner(corner), m_size(size), m_color(color) {
    setClipChildren(true);
    m_disc = static_cast<RectNode*>(addChild(std::make_unique<RectNode>()));
    update();
  }

  void RoundCorner::setColor(const Color& color) {
    m_color = color;
    update();
  }

  void RoundCorner::setCorner(Corner corner) {
    m_corner = corner;
    update();
  }

  void RoundCorner::setCornerSize(float size) {
    m_size = size;
    update();
  }

  void RoundCorner::update() {
    setSize(m_size, m_size);

    // The disc is centred on the corner opposite the ear, so its square's origin is one side back from that corner.
    const bool right = m_corner == Corner::TopRight || m_corner == Corner::BottomRight;
    const bool bottom = m_corner == Corner::BottomLeft || m_corner == Corner::BottomRight;
    m_disc->setPosition(right ? -m_size : 0.0F, bottom ? -m_size : 0.0F);
    m_disc->setSize(2.0F * m_size, 2.0F * m_size);

    RoundedRectStyle style;
    style.fill = m_color;
    style.radius = Radii(m_size);
    style.invertFill = true;
    m_disc->setStyle(style);
  }

} // namespace ii::kit
