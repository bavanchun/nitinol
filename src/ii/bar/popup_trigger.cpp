#include "ii/bar/popup_trigger.h"

#include <utility>

namespace ii::bar {

  PopupTrigger::PopupTrigger(InputArea& area, InputArea::PointerCallback onPress, std::uint32_t passedOnButtons)
      : m_area(area), m_onPress(std::move(onPress)), m_passedOnButtons(passedOnButtons) {
    m_area.setOnEnter([this](const InputArea::PointerData&) {
      if (m_hoverEnabled) {
        set(true);
      }
    });
    m_area.setOnLeave([this] {
      m_held = false;
      set(false);
    });
    m_area.setOnMotion([this](const InputArea::PointerData& data) {
      if (m_held) {
        // QRectF::contains, as QQuickItem::contains tests the item's bounding rectangle.
        set(data.localX >= 0.0F
            && data.localY >= 0.0F
            && data.localX <= m_area.width()
            && data.localY <= m_area.height());
      }
    });
    m_area.setOnPress([this](const InputArea::PointerData& data) { press(data); });
    // A lost grab: the press never ends with a release here, so nothing is held any more.
    m_area.setOnCancel([this] {
      m_held = false;
      if (!m_hoverEnabled) {
        set(false);
      }
    });
  }

  void PopupTrigger::setHoverEnabled(bool enabled) {
    if (enabled == m_hoverEnabled) {
      return;
    }
    m_hoverEnabled = enabled;
    m_held = false;
    set(false);
  }

  void PopupTrigger::press(const InputArea::PointerData& data) {
    // Copied first: the handler may replace the area's callbacks.
    const auto onPress = m_onPress;
    if (onPress) {
      onPress(data);
    }
    if (!data.pressed) {
      // The release of the last held button. Qt resets containsMouse only without hover; with hover the dispatcher
      // reports a leave once the pointer turns out to be outside.
      m_held = false;
      if (!m_hoverEnabled) {
        set(false);
      }
      return;
    }
    if ((InputArea::buttonMask(data.button) & m_passedOnButtons) != 0) {
      // A press handed on ends any press in progress (QQuickMouseArea::setPressed clears every button).
      m_held = false;
      if (!m_hoverEnabled) {
        set(false);
      }
      return;
    }
    m_held = true;
    set(true);
  }

  void PopupTrigger::set(bool containsMouse) {
    if (containsMouse == m_containsMouse) {
      return;
    }
    m_containsMouse = containsMouse;
    if (m_onChanged) {
      // Copied: the handler may replace itself.
      const auto onChanged = m_onChanged;
      onChanged(containsMouse);
    }
  }

} // namespace ii::bar
