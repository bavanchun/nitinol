#include "ii/bar/right_sidebar_button.h"

#include "dbus/network/network_types.h"
#include "ii/kit/tokens.h"

#include <algorithm>
#include <array>
#include <utility>

namespace ii::bar {

  const char* networkIconFor(const NetworkState& state) noexcept {
    if (state.kind == NetworkConnectivity::Wired && state.connected) {
      return "lan";
    }
    if (!state.wirelessEnabled) {
      return "signal_wifi_off";
    }
    if (state.kind != NetworkConnectivity::Wireless) {
      return "wifi_find";
    }
    if (!state.connected) {
      return state.resolving ? "signal_wifi_statusbar_not_connected" : "wifi_find";
    }
    if (state.limited) {
      return "signal_wifi_bad";
    }
    const auto strength = state.signalStrength;
    if (strength > 83) {
      return "signal_wifi_4_bar";
    }
    if (strength > 67) {
      return "network_wifi";
    }
    if (strength > 50) {
      return "network_wifi_3_bar";
    }
    if (strength > 33) {
      return "network_wifi_2_bar";
    }
    return strength > 17 ? "network_wifi_1_bar" : "signal_wifi_0_bar";
  }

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
    auto network = std::make_unique<kit::MaterialSymbol>(networkIconFor({}), tokens::font_px::larger);
    network->setHitTestVisible(false);
    m_network = static_cast<kit::MaterialSymbol*>(row->addChild(std::move(network)));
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
    m_network->setColor(color);
  }

  void RightSidebarButton::setNetwork(const NetworkState& state) { m_network->setText(networkIconFor(state)); }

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
    // MaterialSymbol is a baseline-positioned TextNode. Measure the glyph like NotifCount does.
    const TextMetrics glyph = renderer.measureText(m_network->text(), m_network->fontSize(), m_network->font());
    float width = glyph.width;
    float height = glyph.bottom - glyph.top;
    std::array<Item, 2> items{{{m_xkb, {}}, {m_notifications, {}}}};
    for (Item& item : items) {
      if (!item.node->visible()) {
        continue;
      }
      item.size = item.node->measure(renderer, unconstrained);
      width += item.size.width + kIndicatorSpacing;
      height = std::max(height, item.size.height);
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
    m_network->setPosition(x, (height - glyph.top - glyph.bottom) / 2.0F);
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
