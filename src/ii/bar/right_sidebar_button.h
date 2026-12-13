#pragma once

#include "ii/bar/notif_count.h"
#include "ii/bar/xkb.h"
#include "ii/kit/appearance.h"
#include "ii/kit/material_symbol.h"
#include "ii/kit/ripple_button.h"

#include <functional>
#include <memory>

class Renderer;
struct NetworkState;

namespace ii::bar {

  // Network.qml's materialSymbol, including the strict signal thresholds.
  [[nodiscard]] const char* networkIconFor(const NetworkState& state) noexcept;

  // BarContent.qml's right sidebar button: a round ripple button around a row of status indicators, 10 px of padding
  // across and 5 px along, toggled (secondary container colours, on-secondary-container text) while the right
  // sidebar is open. A press toggles the right sidebar (setOnToggle).
  //
  // The keyboard layout and notification count precede the always-visible network symbol. Visible indicators
  // sit 15 px apart. The speaker, microphone and Bluetooth indicators are still pending.
  //
  // The NotifCount Revealer (width, height and margin animated on reveal) is not ported; the count shows and hides at
  // once. The text colour switches at once too (the QML animates it over elementMoveFast). The idle background is
  // transparent: the right side area whose hover the QML shows there is not ported.
  //
  // Placement: the right end of BarSlots::right, Appearance.rounding.screenRounding in, centred on the bar.
  class RightSidebarButton : public kit::RippleButton {
  public:
    static constexpr float kPaddingX = 10.0F;
    static constexpr float kPaddingY = 5.0F;
    static constexpr float kIndicatorSpacing = 15.0F;

    RightSidebarButton(
        const kit::Appearance& appearance, std::unique_ptr<XkbIndicator> xkb, std::unique_ptr<NotifCount> notifications
    );
    RightSidebarButton(kit::Appearance&&, std::unique_ptr<XkbIndicator>, std::unique_ptr<NotifCount>) = delete;
    RightSidebarButton(const kit::Appearance&&, std::unique_ptr<XkbIndicator>, std::unique_ptr<NotifCount>) = delete;

    // GlobalStates.sidebarRightOpen.
    void setOpen(bool open);
    void setNetwork(const NetworkState& state);
    void setOnToggle(std::function<void()> action) { m_onToggle = std::move(action); }
    // Re-reads the indicators' visibility after one of them refreshed.
    void indicatorsChanged();

    [[nodiscard]] XkbIndicator& xkb() noexcept { return *m_xkb; }
    [[nodiscard]] NotifCount& notifications() noexcept { return *m_notifications; }
    [[nodiscard]] const kit::MaterialSymbol& network() const noexcept { return *m_network; }
    // rightSidebarButton.colText.
    [[nodiscard]] Color textColor() const noexcept;

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    // Places the indicators in the row; returns the row's size.
    LayoutSize placeRow(Renderer& renderer);

    const kit::Appearance& m_appearance;
    Node* m_row = nullptr;
    XkbIndicator* m_xkb = nullptr;
    NotifCount* m_notifications = nullptr;
    kit::MaterialSymbol* m_network = nullptr;
    std::function<void()> m_onToggle;
  };

} // namespace ii::bar
