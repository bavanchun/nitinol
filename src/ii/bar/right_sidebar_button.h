#pragma once

#include "ii/bar/notif_count.h"
#include "ii/bar/xkb.h"
#include "ii/kit/animated_float.h"
#include "ii/kit/appearance.h"
#include "ii/kit/material_symbol.h"
#include "ii/kit/ripple_button.h"
#include "render/animation/animation_manager.h"

#include <functional>
#include <memory>
#include <vector>

class Renderer;
struct AudioState;
struct BluetoothDeviceInfo;
struct BluetoothState;
struct NetworkState;

namespace ii::bar {

  // Network.qml's materialSymbol, including the strict signal thresholds.
  [[nodiscard]] const char* networkIconFor(const NetworkState& state) noexcept;

  // Audio.sink.audio.muted and Audio.source.audio.muted: the default output's and input's mute (false without one).
  struct AudioMute {
    bool speaker = false;
    bool mic = false;
    bool operator==(const AudioMute&) const = default;
  };
  [[nodiscard]] AudioMute audioMuteFrom(const AudioState& state) noexcept;

  // BluetoothStatus.qml: `available` while there is an adapter, `enabled` while it is powered, `connected` while any
  // device is connected.
  struct BluetoothIndicator {
    bool available = false;
    bool enabled = false;
    bool connected = false;
    bool operator==(const BluetoothIndicator&) const = default;
  };
  [[nodiscard]] BluetoothIndicator
  bluetoothIndicatorFrom(const BluetoothState& state, const std::vector<BluetoothDeviceInfo>& devices) noexcept;
  // bluetooth_connected while connected, else bluetooth while enabled, else bluetooth_disabled.
  [[nodiscard]] const char* bluetoothIconFor(const BluetoothIndicator& indicator) noexcept;

  // BarContent.qml's right sidebar button: a round ripple button around a row of status indicators, 10 px of padding
  // across and 5 px along, toggled (secondary container colours, on-secondary-container text) while the right
  // sidebar is open. A press toggles the right sidebar (setOnToggle). Its idle background is the layer 1 hover colour
  // while the pointer is in the right side area (setAreaHovered).
  //
  // The row, in order: the speaker muted (volume_off) and microphone muted (mic_off) symbols, the keyboard layout,
  // the notification count, the network symbol, and the Bluetooth symbol while there is an adapter. The speaker,
  // microphone and notification indicators are Revealers: on reveal their width grows from 0 to the content's
  // (elementMoveEnter) and the 15 px after them from 0 (elementMoveFast); hiding runs both back. The keyboard layout
  // is followed by 15 px while shown; the Bluetooth symbol is preceded by 15 px. The indicators' colour (colText)
  // follows the toggle over elementMoveFast.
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
    ~RightSidebarButton() override;

    // GlobalStates.sidebarRightOpen.
    void setOpen(bool open);
    void setNetwork(const NetworkState& state);
    void setMuted(const AudioMute& mute);
    void setBluetooth(const BluetoothIndicator& indicator);
    // The pointer is in the right side area (barRightSideMouseArea.hovered).
    void setAreaHovered(bool hovered);
    void setOnToggle(std::function<void()> action) { m_onToggle = std::move(action); }
    // Re-reads the indicators' visibility after one of them refreshed.
    void indicatorsChanged();

    [[nodiscard]] XkbIndicator& xkb() noexcept { return *m_xkb; }
    [[nodiscard]] NotifCount& notifications() noexcept { return *m_notifications; }
    [[nodiscard]] const kit::MaterialSymbol& network() const noexcept { return *m_network; }
    [[nodiscard]] const kit::MaterialSymbol& speakerMuted() const noexcept { return *m_speakerSymbol; }
    [[nodiscard]] const kit::MaterialSymbol& micMuted() const noexcept { return *m_micSymbol; }
    [[nodiscard]] const kit::MaterialSymbol& bluetooth() const noexcept { return *m_bluetooth; }
    // rightSidebarButton.colText, the colour the indicators go to.
    [[nodiscard]] Color textColor() const noexcept;
    [[nodiscard]] bool areaHovered() const noexcept { return m_areaHovered; }

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    // A Revealer of the row: `box` clips `content` to the revealed width; `fraction` is that width over the content's
    // and `margin` the space after it.
    struct Reveal {
      Node* box = nullptr;
      Node* content = nullptr;
      std::unique_ptr<kit::AnimatedFloat> fraction;
      std::unique_ptr<kit::AnimatedFloat> margin;
      bool revealed = false;
    };

    Reveal makeReveal(Node& row, std::unique_ptr<Node> content);
    void setRevealed(Reveal& reveal, bool revealed);
    void syncReveal(Reveal& reveal);
    void applyTextColor(const Color& color);
    // Places the indicators in the row; returns the row's size.
    LayoutSize placeRow(Renderer& renderer);

    const kit::Appearance& m_appearance;
    Node* m_row = nullptr;
    XkbIndicator* m_xkb = nullptr;
    NotifCount* m_notifications = nullptr;
    kit::MaterialSymbol* m_network = nullptr;
    kit::MaterialSymbol* m_speakerSymbol = nullptr;
    kit::MaterialSymbol* m_micSymbol = nullptr;
    kit::MaterialSymbol* m_bluetooth = nullptr;
    Reveal m_speaker;
    Reveal m_mic;
    Reveal m_notification;
    Color m_displayedText;
    AnimationManager::Id m_textAnimation = 0;
    bool m_areaHovered = false;
    std::function<void()> m_onToggle;
  };

} // namespace ii::bar
