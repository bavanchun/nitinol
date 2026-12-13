#include "ii/bar/notif_count.h"

#include "ii/bar/option_reader.h"
#include "ii/kit/tokens.h"
#include "ii/legacy_state.h"
#include "render/core/renderer.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

namespace ii::bar {

  NotifCountOptions NotifCountOptions::fromJson(const nlohmann::json& root) {
    NotifCountOptions options;
    options.showUnreadCount =
        option_reader::readBool(root, "/bar/indicators/notifications/showUnreadCount", options.showUnreadCount);
    return options;
  }

  NotifState notifStateFrom(const LegacyState& state) {
    return NotifState{.silent = state.notifSilent(), .unread = state.notifUnread()};
  }

  bool notifRevealed(const NotifState& state) noexcept { return state.silent || state.unread > 0; }

  bool notifPingShown(const NotifState& state) noexcept { return !state.silent && state.unread > 0; }

  const char* notifIconName(const NotifState& state) noexcept {
    return state.silent ? "notifications_paused" : "notifications";
  }

  NotifCount::NotifCount(const kit::Appearance& appearance, NotifCountOptions options, Source source)
      : m_appearance(appearance), m_options(options), m_source(std::move(source)) {
    auto icon = std::make_unique<kit::MaterialSymbol>(
        notifIconName(NotifState{}), static_cast<float>(tokens::font_px::larger), 0.0F
    );
    icon->setColor(appearance.colors().colOnLayer0);
    m_icon = static_cast<kit::MaterialSymbol*>(addChild(std::move(icon)));

    auto ping = std::make_unique<RectNode>();
    ping->setZIndex(1);
    m_ping = static_cast<RectNode*>(addChild(std::move(ping)));

    auto count = std::make_unique<kit::StyledText>(appearance);
    count->setPixelSize(static_cast<float>(tokens::font_px::smallest));
    count->setColor(appearance.colors().colLayer0);
    count->setZIndex(2);
    m_count = static_cast<kit::StyledText*>(addChild(std::move(count)));

    refresh();
  }

  void NotifCount::refresh() {
    const NotifState next = m_source ? m_source() : NotifState{};
    if (m_loaded && next == m_state) {
      return;
    }
    m_loaded = true;
    m_state = next;
    apply();
  }

  void NotifCount::setOptions(const NotifCountOptions& options) {
    if (options == m_options) {
      return;
    }
    m_options = options;
    apply();
  }

  void NotifCount::setColor(const Color& color) { m_icon->setColor(color); }

  void NotifCount::apply() {
    m_icon->setText(notifIconName(m_state));
    const bool ping = pingShown();
    m_ping->setVisible(ping);
    m_count->setVisible(ping && m_options.showUnreadCount);
    if (ping && m_options.showUnreadCount) {
      m_count->setText(std::to_string(m_state.unread));
    }
    markLayoutDirty();
  }

  LayoutSize NotifCount::place(Renderer& renderer) {
    const TextMetrics metrics = renderer.measureText(m_icon->text(), m_icon->fontSize(), m_icon->font());
    const LayoutSize size{.width = metrics.width, .height = metrics.bottom - metrics.top};
    m_icon->setPosition(0.0F, -metrics.top);

    if (pingShown()) {
      float diameter = kDotSize;
      if (m_options.showUnreadCount) {
        m_count->measure(renderer);
        diameter = std::max(m_count->width(), m_count->height());
        m_ping->setPosition(size.width - diameter, 0.0F);
        m_count->setPosition(
            size.width - diameter + (diameter - m_count->width()) / 2.0F, (diameter - m_count->height()) / 2.0F
        );
      } else {
        // rightMargin 1, topMargin 3 when it is only a dot.
        m_ping->setPosition(size.width - diameter - 1.0F, 3.0F);
      }
      m_ping->setSize(diameter, diameter);
      RoundedRectStyle style;
      style.fill = m_appearance.colors().colOnLayer0;
      style.radius = Radii(diameter / 2.0F);
      m_ping->setStyle(style);
    }
    return size;
  }

  LayoutSize NotifCount::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
    return constraints.constrain(place(renderer));
  }

  void NotifCount::doLayout(Renderer& renderer) {
    const LayoutSize size = place(renderer);
    if (!sizeAssignedByLayout()) {
      setSize(size.width, size.height);
    }
    Node::doLayout(renderer);
  }

} // namespace ii::bar
