#pragma once

#include "ii/kit/appearance.h"
#include "ii/kit/material_symbol.h"
#include "ii/kit/styled_text.h"
#include "render/core/color.h"
#include "render/scene/node.h"
#include "render/scene/rect_node.h"

#include <functional>
#include <nlohmann/json_fwd.hpp>

class Renderer;

namespace ii {
  class LegacyState;
}

namespace ii::bar {

  // The key of config.json that shapes NotificationUnreadCount.qml.
  struct NotifCountOptions {
    // bar.indicators.notifications.showUnreadCount: the ping carries the number instead of being a small dot.
    bool showUnreadCount = false;

    [[nodiscard]] static NotifCountOptions fromJson(const nlohmann::json& root);
    bool operator==(const NotifCountOptions&) const = default;
  };

  // Notifications.silent and Notifications.unread, which `qs` owns and pushes (ii::LegacyState).
  struct NotifState {
    bool silent = false;
    int unread = 0;

    bool operator==(const NotifState&) const = default;
  };

  [[nodiscard]] NotifState notifStateFrom(const LegacyState& state);

  // BarContent.qml shows the whole indicator while `Notifications.silent || Notifications.unread > 0`.
  [[nodiscard]] bool notifRevealed(const NotifState& state) noexcept;
  // The ping on the bell: `!Notifications.silent && Notifications.unread > 0`.
  [[nodiscard]] bool notifPingShown(const NotifState& state) noexcept;
  // The bell for notifications, the paused bell while silent.
  [[nodiscard]] const char* notifIconName(const NotifState& state) noexcept;

  // NotificationUnreadCount.qml: the bell (19 px; paused while notifications are silent) with a ping at its top right
  // while there is something unread, a dot or, with showUnreadCount, a disc with the number.
  //
  // The widget is the content only. BarContent.qml wraps it in a Revealer that is open while revealed() and that
  // animates the width, height and right margin of the row it sits in; that wrapper is a kit piece still to come, and
  // until it exists the owner shows and hides the widget with revealed(). The widget reports its natural size either
  // way.
  //
  // refresh() reads the source (call it when the legacy state's notifSilent or notifUnread changed); the widget
  // redraws only when the state differs from the last read. The colour is the right sidebar button's text colour.
  //
  // Placement: in the right sidebar button's indicator row, between the keyboard layout indicator and the network
  // symbol; the row gives it a 15 px right margin while revealed.
  class NotifCount : public Node {
  public:
    using Source = std::function<NotifState()>;

    static constexpr float kDotSize = 8.0F;

    NotifCount(const kit::Appearance& appearance, NotifCountOptions options, Source source);
    NotifCount(kit::Appearance&&, NotifCountOptions, Source) = delete;
    NotifCount(const kit::Appearance&&, NotifCountOptions, Source) = delete;

    void refresh();
    void setOptions(const NotifCountOptions& options);
    void setColor(const Color& color);

    [[nodiscard]] const NotifState& state() const noexcept { return m_state; }
    [[nodiscard]] bool revealed() const noexcept { return notifRevealed(m_state); }
    [[nodiscard]] bool pingShown() const noexcept { return notifPingShown(m_state); }
    [[nodiscard]] const std::string& iconName() const noexcept { return m_icon->text(); }
    [[nodiscard]] const std::string& countText() const noexcept { return m_count->text(); }

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    void apply();
    // Sizes the bell and places the ping; returns the widget's size.
    LayoutSize place(Renderer& renderer);

    const kit::Appearance& m_appearance;
    NotifCountOptions m_options;
    Source m_source;
    NotifState m_state;
    bool m_loaded = false;
    kit::MaterialSymbol* m_icon = nullptr;
    RectNode* m_ping = nullptr;
    kit::StyledText* m_count = nullptr;
  };

} // namespace ii::bar
