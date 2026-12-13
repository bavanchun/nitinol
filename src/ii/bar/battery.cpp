#include "ii/bar/battery.h"

#include "dbus/upower/upower_service.h"
#include "ii/bar/option_reader.h"
#include "ii/kit/tokens.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace ii::bar {

  BatteryOptions BatteryOptions::fromJson(const nlohmann::json& root) {
    BatteryOptions options;
    options.low = option_reader::readInt(root, "/battery/low", options.low, 0, 100);
    options.hoverPopup = !option_reader::readBool(root, "/bar/tooltips/clickToShow", !options.hoverPopup);
    return options;
  }

  bool isLowBattery(double percentage, int low) noexcept { return percentage <= static_cast<double>(low) / 100.0; }

  const UPowerState* batteryDisplayState(const UPowerService& upower) noexcept {
    return upower.statePeripheralPath().empty() ? &upower.state() : nullptr;
  }

  BatteryReading batteryReadingFrom(const UPowerState* display, std::span<const UPowerDeviceInfo> devices) {
    BatteryReading state;
    const bool laptop =
        std::ranges::any_of(devices, [](const UPowerDeviceInfo& device) { return device.isLaptopBattery(); });
    if (display == nullptr || !laptop) {
      return state;
    }
    state.available = true;
    state.percentage = std::isfinite(display->percentage) ? std::clamp(display->percentage / 100.0, 0.0, 1.0) : 0.0;
    state.charging = display->state == ::BatteryState::Charging;
    return state;
  }

  BatteryReading batteryReadingFrom(const UPowerService& upower) {
    return batteryReadingFrom(batteryDisplayState(upower), upower.batteryDevices());
  }

  BatteryWidget::BatteryWidget(const kit::Appearance& appearance, BatteryOptions options, Source source)
      : m_appearance(appearance), m_options(options), m_source(std::move(source)) {
    setSize(kBarWidth, tokens::sizes::baseBarHeight);
    // No handler for the press itself: the area keeps it from reaching the group behind, as the MouseArea does.
    setOnEnter([this](const PointerData&) {
      if (m_options.hoverPopup && m_onHoverChanged) {
        m_onHoverChanged(true);
      }
    });
    setOnLeave([this] {
      if (m_options.hoverPopup && m_onHoverChanged) {
        m_onHoverChanged(false);
      }
    });
    m_bar = static_cast<kit::ClippedProgress*>(addChild(std::make_unique<kit::ClippedProgress>(appearance)));
    refresh();
  }

  void BatteryWidget::refresh() {
    const BatteryReading next = m_source ? m_source() : BatteryReading{};
    if (m_loaded && next == m_state) {
      return;
    }
    m_loaded = true;
    m_state = next;
    apply();
  }

  void BatteryWidget::setOptions(const BatteryOptions& options) {
    if (options == m_options) {
      return;
    }
    m_options = options;
    apply();
  }

  void BatteryWidget::setShortenedForm(ShortenedForm form) {
    if (form == m_form) {
      return;
    }
    m_form = form;
    apply();
  }

  Color BatteryWidget::highlightColor() const {
    const bool low = isLowBattery(m_state.percentage, m_options.low);
    return low && !m_state.charging ? m_appearance.m3colors().error : m_appearance.colors().colOnSecondaryContainer;
  }

  bool BatteryWidget::boltShown() const noexcept { return m_state.charging && m_state.percentage < 1.0; }

  void BatteryWidget::apply() {
    m_shown = m_state.available && m_form != ShortenedForm::HellaShortened;
    setVisible(m_shown);
    if (!m_shown) {
      return;
    }
    m_bar->setValue(static_cast<float>(m_state.percentage));
    m_bar->setHighlightColor(highlightColor());
    if (boltShown()) {
      m_bar->setLeadingIcon("bolt", kBoltSize, 1.0F, -2.0F, -2.0F);
    } else {
      m_bar->clearLeadingIcon();
    }
    markLayoutDirty();
  }

  void BatteryWidget::doLayout(Renderer& renderer) {
    m_bar->setPosition((width() - kBarWidth) / 2.0F, (height() - kBarHeight) / 2.0F);
    InputArea::doLayout(renderer);
  }

} // namespace ii::bar
