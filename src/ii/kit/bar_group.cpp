#include "ii/kit/bar_group.h"

#include "ii/kit/tokens.h"
#include "render/core/renderer.h"

#include <utility>

namespace ii::kit {

  BarGroup::BarGroup(const Appearance& appearance, bool vertical, bool borderless)
      : m_appearance(appearance), m_vertical(vertical), m_borderless(borderless) {
    m_plate = static_cast<RectNode*>(addChild(std::make_unique<RectNode>()));

    auto items = std::make_unique<Flex>();
    items->setDirection(vertical ? FlexDirection::Vertical : FlexDirection::Horizontal);
    items->setAlign(FlexAlign::Center);
    items->setGap(vertical ? kVerticalItemSpacing : kItemSpacing);
    items->setPadding(m_padding);
    m_items = static_cast<Flex*>(addChild(std::move(items)));
    updatePlate();
  }

  Node* BarGroup::addItem(std::unique_ptr<Node> item) { return m_items->addChild(std::move(item)); }

  void BarGroup::setBorderless(bool borderless) {
    m_borderless = borderless;
    updatePlate();
  }

  void BarGroup::setPadding(float padding) {
    m_padding = padding;
    m_items->setPadding(padding);
    markLayoutDirty();
  }

  void BarGroup::updatePlate() {
    RoundedRectStyle style;
    style.fill = m_borderless ? Color{0.0F, 0.0F, 0.0F, 0.0F} : m_appearance.colors().colLayer1;
    style.radius = Radii(static_cast<float>(tokens::rounding::small));
    m_plate->setStyle(style);
  }

  LayoutSize BarGroup::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
    const LayoutSize items = m_items->measure(renderer, LayoutConstraints::unconstrained());
    const LayoutSize size = m_vertical ? LayoutSize{.width = tokens::sizes::baseVerticalBarWidth, .height = items.height}
                                       : LayoutSize{.width = items.width, .height = tokens::sizes::baseBarHeight};
    return constraints.constrain(size);
  }

  void BarGroup::doArrange(Renderer& renderer, const LayoutRect& rect) {
    setPosition(rect.x, rect.y);
    setSize(rect.width, rect.height);
    if (m_vertical) {
      m_plate->setPosition(kPlateInset, 0.0F);
      m_plate->setSize(rect.width - 2.0F * kPlateInset, rect.height);
    } else {
      m_plate->setPosition(0.0F, kPlateInset);
      m_plate->setSize(rect.width, rect.height - 2.0F * kPlateInset);
    }
    m_items->arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = rect.width, .height = rect.height});
  }

} // namespace ii::kit
