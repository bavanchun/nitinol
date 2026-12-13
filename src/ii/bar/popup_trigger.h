#pragma once

#include "render/scene/input_area.h"

#include <cstdint>
#include <functional>

namespace ii::bar {

  // The `containsMouse` of the MouseArea a StyledPopup watches (`active: hoverTarget.containsMouse`), for the
  // battery, clock, resources and weather widgets of the bar.
  //
  // With hover on (!bar.tooltips.clickToShow) it is true while the pointer is over the area. With hover off the
  // MouseArea gets no hover events, and Qt's containsMouse is then true only while a press of an accepted button is
  // held: it turns true on the press, follows whether the held pointer is inside the area as it moves (dragging out
  // hides the popup, dragging back shows it), and turns false on the release wherever it happens. With either
  // setting a held press makes it follow the pointer, as QQuickMouseArea::mouseMoveEvent does.
  //
  // A press the QML hands on (`mouse.accepted = false`, the weather's right button) is not held; with hover off it
  // leaves containsMouse false, as QQuickMouseArea::setPressed does for a rejected press.
  //
  // The trigger takes over the area's enter, leave, motion, press and cancel callbacks; a widget that acts on presses
  // itself passes that handler in, and it runs first for every press and release.
  class PopupTrigger {
  public:
    // `passedOnButtons`: a buttonMask() of the buttons whose presses the QML does not accept.
    explicit PopupTrigger(InputArea& area, InputArea::PointerCallback onPress = {}, std::uint32_t passedOnButtons = 0);

    PopupTrigger(const PopupTrigger&) = delete;
    PopupTrigger& operator=(const PopupTrigger&) = delete;

    // The MouseArea's hoverEnabled: !bar.tooltips.clickToShow. A change drops containsMouse until the next event.
    void setHoverEnabled(bool enabled);
    [[nodiscard]] bool hoverEnabled() const noexcept { return m_hoverEnabled; }

    // Fires on every change of containsMouse; the popup shows while it is true.
    void setOnChanged(std::function<void(bool)> callback) { m_onChanged = std::move(callback); }
    [[nodiscard]] bool containsMouse() const noexcept { return m_containsMouse; }

  private:
    void set(bool containsMouse);
    void press(const InputArea::PointerData& data);

    InputArea& m_area;
    InputArea::PointerCallback m_onPress;
    std::uint32_t m_passedOnButtons;
    bool m_hoverEnabled = true;
    bool m_containsMouse = false;
    // An accepted press is held: motion updates containsMouse.
    bool m_held = false;
    std::function<void(bool)> m_onChanged;
  };

} // namespace ii::bar
