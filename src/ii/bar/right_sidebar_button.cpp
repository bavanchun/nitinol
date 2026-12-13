#include "ii/bar/right_sidebar_button.h"

#include "ii/kit/tokens.h"

#include <algorithm>
#include <array>
#include <utility>

namespace ii::bar {

  RightSidebarButton::RightSidebarButton(
      const kit::Appearance& appearance, std::unique_ptr<XkbIndicator> xkb, std::unique_ptr<NotifCount> notifications
  )
      : kit::RippleButton(appearance), m_appearance(appearance) {
    const auto& c = appearance.colors();
    setColors(
        kit::RippleButton::Colors{
            .background = kit::color_utils::transparentize(c.colLayer1Hover, 1.0F),
            .backgroundHover = c.colLayer1Hover,
            .backgroundToggled = c.colSecondaryContainer,
            .backgroundToggledHover = c.colSecondaryContainerHover,
            .ripple = c.colLayer1Active,
            .rippleToggled = c.colSecondaryContainerActive,
        }
    );
    setButtonRadius(static_cast<float>(tokens::rounding::full));
    setOnDown([this] {
      if (m_onToggle) {
        m_onToggle();
      }
    });

    auto row = std::make_unique<Node>();
    row->setHitTestVisible(false);
    xkb->setHitTestVisible(false);
    notifications->setHitTestVisible(false);
    m_xkb = static_cast<XkbIndicator*>(row->addChild(std::move(xkb)));
    m_notifications = static_cast<NotifCount*>(row->addChild(std::move(notifications)));
    m_row = setContent(std::move(row));
    m_notifications->setVisible(m_notifications->revealed());
    setOpen(false);
  }

  Color RightSidebarButton::textColor() const noexcept {
    return toggled() ? m_appearance.m3colors().onSecondaryContainer : m_appearance.colors().colOnLayer0;
  }

  void RightSidebarButton::setOpen(bool open) {
    setToggled(open);
    const Color color = textColor();
    m_xkb->setColor(color);
    m_notifications->setColor(color);
  }

  void RightSidebarButton::indicatorsChanged() {
    m_notifications->setVisible(m_notifications->revealed());
    markLayoutDirty();
  }

  LayoutSize RightSidebarButton::placeRow(Renderer& renderer) {
    m_notifications->setVisible(m_notifications->revealed());
    const auto unconstrained = LayoutConstraints::unconstrained();
    struct Item {
      Node* node;
      LayoutSize size;
    };
    std::array<Item, 2> items{{{m_xkb, {}}, {m_notifications, {}}}};
    float width = 0.0F;
    float height = 0.0F;
    int present = 0;
    for (Item& item : items) {
      if (!item.node->visible()) {
        continue;
      }
      item.size = item.node->measure(renderer, unconstrained);
      width += item.size.width;
      height = std::max(height, item.size.height);
      ++present;
    }
    if (present > 1) {
      width += kIndicatorSpacing * static_cast<float>(present - 1);
    }

    // RowLayout centres each item across the row.
    float x = 0.0F;
    for (const Item& item : items) {
      if (!item.node->visible()) {
        continue;
      }
      item.node->arrange(
          renderer,
          LayoutRect{
              .x = x, .y = (height - item.size.height) / 2.0F, .width = item.size.width, .height = item.size.height
          }
      );
      x += item.size.width + kIndicatorSpacing;
    }
    return LayoutSize{.width = width, .height = height};
  }

  LayoutSize RightSidebarButton::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
    const LayoutSize row = placeRow(renderer);
    return constraints.constrain(
        LayoutSize{.width = row.width + 2.0F * kPaddingX, .height = row.height + 2.0F * kPaddingY}
    );
  }

  void RightSidebarButton::doLayout(Renderer& renderer) {
    const LayoutSize row = placeRow(renderer);
    if (!sizeAssignedByLayout()) {
      setSize(row.width + 2.0F * kPaddingX, row.height + 2.0F * kPaddingY);
    }
    m_row->setSize(row.width, row.height);
    m_row->setPosition((width() - row.width) / 2.0F, (height() - row.height) / 2.0F);
    // The indicators were arranged by placeRow; the rest of the button (background, ripple) lays itself out.
    for (const auto& child : children()) {
      if (child.get() != m_row && child->visible()) {
        child->layout(renderer);
      }
    }
  }

} // namespace ii::bar
