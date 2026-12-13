#include "ii/bar/right_sidebar_button.h"

#include "dbus/bluetooth/bluetooth_service.h"
#include "dbus/network/network_types.h"
#include "ii/bar/side_area.h"
#include "ii/kit/anim.h"
#include "ii/kit/tokens.h"
#include "pipewire/pipewire_service.h"
#include "render/core/renderer.h"

#include <algorithm>
#include <array>
#include <utility>

namespace ii::bar {

  namespace {

    constexpr float kRevealMs = static_cast<float>(tokens::anim::elementMoveEnter::duration_ms);
    constexpr float kMoveFastMs = static_cast<float>(tokens::anim::elementMoveFast::duration_ms);

    bool defaultMuted(const std::vector<AudioNode>& nodes) noexcept {
      const auto node = std::ranges::find_if(nodes, [](const AudioNode& n) { return n.isDefault; });
      return node != nodes.end() && node->muted;
    }

  } // namespace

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

  AudioMute audioMuteFrom(const AudioState& state) noexcept {
    return AudioMute{.speaker = defaultMuted(state.sinks), .mic = defaultMuted(state.sources)};
  }

  BluetoothIndicator
  bluetoothIndicatorFrom(const BluetoothState& state, const std::vector<BluetoothDeviceInfo>& devices) noexcept {
    return BluetoothIndicator{
        .available = state.adapterPresent,
        .enabled = state.adapterPresent && state.powered,
        .connected = std::ranges::any_of(devices, [](const BluetoothDeviceInfo& device) { return device.connected; }),
    };
  }

  const char* bluetoothIconFor(const BluetoothIndicator& indicator) noexcept {
    if (indicator.connected) {
      return "bluetooth_connected";
    }
    return indicator.enabled ? "bluetooth" : "bluetooth_disabled";
  }

  RightSidebarButton::RightSidebarButton(
      const kit::Appearance& appearance, std::unique_ptr<XkbIndicator> xkb, std::unique_ptr<NotifCount> notifications
  )
      : kit::RippleButton(appearance), m_appearance(appearance) {
    setColors(sideButtonColors(appearance, false));
    setButtonRadius(static_cast<float>(tokens::rounding::full));
    setOnDown([this] {
      if (m_onToggle) {
        m_onToggle();
      }
    });

    const auto symbol = [](const char* name) {
      auto node = std::make_unique<kit::MaterialSymbol>(name, tokens::font_px::larger);
      node->setHitTestVisible(false);
      return node;
    };

    auto row = std::make_unique<Node>();
    row->setHitTestVisible(false);
    xkb->setHitTestVisible(false);
    notifications->setHitTestVisible(false);

    auto speaker = symbol("volume_off");
    m_speakerSymbol = speaker.get();
    m_speaker = makeReveal(*row, std::move(speaker));
    auto mic = symbol("mic_off");
    m_micSymbol = mic.get();
    m_mic = makeReveal(*row, std::move(mic));
    m_xkb = static_cast<XkbIndicator*>(row->addChild(std::move(xkb)));
    m_notifications = notifications.get();
    m_notification = makeReveal(*row, std::move(notifications));
    m_network = static_cast<kit::MaterialSymbol*>(row->addChild(symbol(networkIconFor({}))));
    m_bluetooth = static_cast<kit::MaterialSymbol*>(row->addChild(symbol(bluetoothIconFor({}))));
    m_bluetooth->setVisible(false);
    m_row = setContent(std::move(row));

    setRevealed(m_notification, m_notifications->revealed());
    m_displayedText = textColor();
    applyTextColor(m_displayedText);
  }

  RightSidebarButton::~RightSidebarButton() = default;

  RightSidebarButton::Reveal RightSidebarButton::makeReveal(Node& row, std::unique_ptr<Node> content) {
    auto box = std::make_unique<Node>();
    box->setClipChildren(true);
    box->setHitTestVisible(false);
    box->setVisible(false);
    Reveal reveal;
    reveal.content = box->addChild(std::move(content));
    reveal.content->setVisible(false);
    reveal.box = row.addChild(std::move(box));
    const auto relayout = [this](float) { markLayoutDirty(); };
    reveal.fraction = std::make_unique<kit::AnimatedFloat>(
        *this, 0.0F, kRevealMs, kit::bezier(tokens::anim::elementMoveEnter::curve), relayout
    );
    reveal.margin = std::make_unique<kit::AnimatedFloat>(
        *this, 0.0F, kMoveFastMs, kit::bezier(tokens::anim::elementMoveFast::curve), relayout
    );
    return reveal;
  }

  void RightSidebarButton::setRevealed(Reveal& reveal, bool revealed) {
    reveal.revealed = revealed;
    reveal.fraction->set(revealed ? 1.0F : 0.0F);
    reveal.margin->set(revealed ? kIndicatorSpacing : 0.0F);
    syncReveal(reveal);
    markLayoutDirty();
  }

  void RightSidebarButton::syncReveal(Reveal& reveal) {
    // Revealer.qml: visible while revealed or while its width is on the way back to 0.
    const bool visible = reveal.revealed || reveal.fraction->value() > 0.0F;
    reveal.box->setVisible(visible);
    reveal.content->setVisible(visible);
  }

  Color RightSidebarButton::textColor() const noexcept {
    return toggled() ? m_appearance.m3colors().onSecondaryContainer : m_appearance.colors().colOnLayer0;
  }

  void RightSidebarButton::applyTextColor(const Color& color) {
    m_displayedText = color;
    m_xkb->setColor(color);
    m_notifications->setColor(color);
    m_network->setColor(color);
    m_speakerSymbol->setColor(color);
    m_micSymbol->setColor(color);
    m_bluetooth->setColor(color);
  }

  void RightSidebarButton::setOpen(bool open) {
    setToggled(open);
    // Behavior on colText: elementMoveFast's colour animation.
    const Color target = textColor();
    AnimationManager* manager = animationManager();
    if (m_textAnimation != 0 && manager != nullptr) {
      manager->cancel(m_textAnimation);
    }
    m_textAnimation = 0;
    if (manager == nullptr || m_displayedText == target) {
      applyTextColor(target);
      return;
    }
    m_textAnimation = kit::animateColor(
        *manager, this, m_displayedText, target, kMoveFastMs, kit::bezier(tokens::anim::elementMoveFast::curve),
        [this](const Color& color) { applyTextColor(color); }
    );
  }

  void RightSidebarButton::setNetwork(const NetworkState& state) { m_network->setText(networkIconFor(state)); }

  void RightSidebarButton::setMuted(const AudioMute& mute) {
    if (mute.speaker != m_speaker.revealed) {
      setRevealed(m_speaker, mute.speaker);
    }
    if (mute.mic != m_mic.revealed) {
      setRevealed(m_mic, mute.mic);
    }
  }

  void RightSidebarButton::setBluetooth(const BluetoothIndicator& indicator) {
    m_bluetooth->setVisible(indicator.available);
    m_bluetooth->setText(bluetoothIconFor(indicator));
  }

  void RightSidebarButton::setAreaHovered(bool hovered) {
    if (hovered == m_areaHovered) {
      return;
    }
    m_areaHovered = hovered;
    setColors(sideButtonColors(m_appearance, hovered));
  }

  void RightSidebarButton::indicatorsChanged() {
    const bool revealed = m_notifications->revealed();
    if (revealed != m_notification.revealed) {
      setRevealed(m_notification, revealed);
    }
    markLayoutDirty();
  }

  LayoutSize RightSidebarButton::placeRow(Renderer& renderer) {
    for (Reveal* reveal : {&m_speaker, &m_mic, &m_notification}) {
      syncReveal(*reveal);
    }

    // One item of the RowLayout: `node` is what is placed (a Revealer's box or the item itself), `content` what is
    // drawn. A MaterialSymbol is baseline-positioned, so it is measured and placed by its glyph box.
    struct Item {
      Node* node = nullptr;
      Node* content = nullptr;
      const Reveal* reveal = nullptr;
      float leading = 0.0F;
      float trailing = 0.0F;
      LayoutSize size;
      float glyphTop = 0.0F;
      bool symbol = false;
      float shownWidth = 0.0F;
    };
    std::array<Item, 6> items{{
        {.node = m_speaker.box, .content = m_speakerSymbol, .reveal = &m_speaker},
        {.node = m_mic.box, .content = m_micSymbol, .reveal = &m_mic},
        {.node = m_xkb, .content = m_xkb, .trailing = kIndicatorSpacing},
        {.node = m_notification.box, .content = m_notifications, .reveal = &m_notification},
        {.node = m_network, .content = m_network},
        {.node = m_bluetooth, .content = m_bluetooth, .leading = kIndicatorSpacing},
    }};

    const auto unconstrained = LayoutConstraints::unconstrained();
    float width = 0.0F;
    float height = 0.0F;
    for (Item& item : items) {
      if (!item.node->visible()) {
        continue;
      }
      if (auto* symbol = dynamic_cast<kit::MaterialSymbol*>(item.content); symbol != nullptr) {
        const TextMetrics glyph = renderer.measureText(symbol->text(), symbol->fontSize(), symbol->font());
        item.size = LayoutSize{.width = glyph.width, .height = glyph.bottom - glyph.top};
        item.glyphTop = glyph.top;
        item.symbol = true;
      } else {
        item.size = item.content->measure(renderer, unconstrained);
      }
      item.shownWidth = item.size.width;
      if (item.reveal != nullptr) {
        item.shownWidth *= item.reveal->fraction->value();
        item.trailing = item.reveal->margin->value();
      }
      width += item.leading + item.shownWidth + item.trailing;
      height = std::max(height, item.size.height);
    }

    // RowLayout centres each item across the row; a Revealer's content sits at its start, clipped to its width.
    float x = 0.0F;
    for (const Item& item : items) {
      if (!item.node->visible()) {
        continue;
      }
      x += item.leading;
      float contentX = x;
      if (item.reveal != nullptr) {
        item.node->setPosition(x, 0.0F);
        item.node->setSize(item.shownWidth, height);
        contentX = 0.0F;
      }
      const float top = (height - item.size.height) / 2.0F;
      if (item.symbol) {
        item.content->setPosition(contentX, top - item.glyphTop);
      } else {
        item.content->arrange(
            renderer, LayoutRect{.x = contentX, .y = top, .width = item.size.width, .height = item.size.height}
        );
      }
      x += item.shownWidth + item.trailing;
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
