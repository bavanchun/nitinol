#include "ii/bar/side_area.h"

#include "ii/kit/anim.h"
#include "ii/kit/tokens.h"
#include "render/core/renderer.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <linux/input-event-codes.h>
#include <utility>
#include <wayland-client-protocol.h>

namespace ii::bar {

  ScrollStep scrollStepFor(float steps) noexcept {
    if (steps < 0.0F) {
      return ScrollStep::Up;
    }
    return steps > 0.0F ? ScrollStep::Down : ScrollStep::None;
  }

  float volumeStep(float volume) noexcept { return volume < 0.1F ? 0.01F : 0.02F; }

  float volumeAfterScroll(float volume, ScrollStep step) noexcept {
    switch (step) {
    case ScrollStep::Up:
      return std::min(1.0F, volume + volumeStep(volume));
    case ScrollStep::Down:
      return std::max(0.0F, volume - volumeStep(volume));
    case ScrollStep::None:
      break;
    }
    return volume;
  }

  float VolumeScrollTarget::step(std::uint32_t sinkId, float current, ScrollStep step, Clock::time_point now) noexcept {
    const bool held = m_sinkId == sinkId && now - m_at <= kHold;
    m_target = volumeAfterScroll(held ? m_target : current, step);
    m_sinkId = sinkId;
    m_at = now;
    return m_target;
  }

  bool ScrollStepPacer::push(ScrollStep step, Clock::time_point now) {
    if (step == ScrollStep::None) {
      return false;
    }
    if (m_queue.empty() && (!m_lastSent.has_value() || now - *m_lastSent >= kInterval)) {
      m_lastSent = now;
      return true;
    }
    if (m_queue.size() < kMaxQueued) {
      m_queue.push_back(step);
    }
    return false;
  }

  ScrollStep ScrollStepPacer::pop(Clock::time_point now) {
    if (m_queue.empty()) {
      return ScrollStep::None;
    }
    const ScrollStep step = m_queue.front();
    m_queue.pop_front();
    m_lastSent = now;
    return step;
  }

  const char* brightnessHintIcon(int gamma) noexcept { return gamma == 100 ? "light_mode" : "wb_twilight"; }

  kit::RippleButton::Colors sideButtonColors(const kit::Appearance& appearance, bool areaHovered) {
    const auto& c = appearance.colors();
    return kit::RippleButton::Colors{
        .background = areaHovered ? c.colLayer1Hover : kit::color_utils::transparentize(c.colLayer1Hover, 1.0F),
        .backgroundHover = c.colLayer1Hover,
        .backgroundToggled = c.colSecondaryContainer,
        .backgroundToggledHover = c.colSecondaryContainerHover,
        .ripple = c.colLayer1Active,
        .rippleToggled = c.colSecondaryContainerActive,
    };
  }

  void ScrollFocus::scrolled(float x, float y) noexcept {
    m_x = x;
    m_y = y;
    m_tracking = true;
  }

  bool ScrollFocus::moved(float x, float y) noexcept {
    if (!m_tracking) {
      return false;
    }
    const float dx = x - m_x;
    const float dy = y - m_y;
    if (std::sqrt(dx * dx + dy * dy) <= kMoveThreshold) {
      return false;
    }
    m_tracking = false;
    return true;
  }

  bool ScrollFocus::left() noexcept { return std::exchange(m_tracking, false); }

  ScrollHint::ScrollHint(const kit::Appearance& appearance, BarSide side)
      : m_side(side), m_fraction(
                          *this, 0.0F, static_cast<float>(tokens::anim::elementMoveEnter::duration_ms),
                          kit::bezier(tokens::anim::elementMoveEnter::curve), [this](float fraction) {
                            setVisible(m_reveal || fraction > 0.0F);
                            markLayoutDirty();
                          }
                      ) {
    setClipChildren(true);
    setAcceptedButtons(0);
    setVisible(false);

    auto content = std::make_unique<Node>();
    content->setHitTestVisible(false);
    const Color color = appearance.colors().colSubtext;
    const auto symbol = [&](const char* name) {
      auto node = std::make_unique<kit::MaterialSymbol>(name, kIconSize);
      node->setColor(color);
      node->setHitTestVisible(false);
      return static_cast<kit::MaterialSymbol*>(content->addChild(std::move(node)));
    };
    m_up = symbol("keyboard_arrow_up");
    m_icon = symbol("");
    m_down = symbol("keyboard_arrow_down");
    m_content = addChild(std::move(content));

    setOnEnter([this](const PointerData&) {
      m_tooltipTimer.start(std::chrono::milliseconds(kTooltipDelayMs), [this] { setTooltipShown(true); });
    });
    setOnLeave([this] {
      m_tooltipTimer.stop();
      setTooltipShown(false);
    });
  }

  ScrollHint::~ScrollHint() {
    m_tooltipTimer.stop();
    if (m_tooltipShown && m_onTooltipChanged) {
      m_onTooltipChanged(false);
    }
  }

  void ScrollHint::setReveal(bool reveal) {
    if (reveal == m_reveal) {
      return;
    }
    m_reveal = reveal;
    if (reveal) {
      setVisible(true);
    }
    m_fraction.set(reveal ? 1.0F : 0.0F);
  }

  void ScrollHint::setIcon(std::string_view icon) {
    if (icon != m_icon->text()) {
      m_icon->setText(std::string(icon));
      markLayoutDirty();
    }
  }

  void ScrollHint::setTooltipShown(bool shown) {
    if (shown == m_tooltipShown) {
      return;
    }
    m_tooltipShown = shown;
    if (m_onTooltipChanged) {
      m_onTooltipChanged(shown && !m_tooltipText.empty());
    }
  }

  LayoutSize ScrollHint::place(Renderer& renderer) {
    // A Column: the symbols stacked at x = 0, kSpacing apart. MaterialSymbol is baseline-positioned, so each one is
    // placed by its glyph box.
    float width = 0.0F;
    float y = 0.0F;
    bool first = true;
    for (kit::MaterialSymbol* symbol : std::array{m_up, m_icon, m_down}) {
      const TextMetrics glyph = renderer.measureText(symbol->text(), symbol->fontSize(), symbol->font());
      if (!first) {
        y += kSpacing;
      }
      first = false;
      symbol->setPosition(0.0F, y - glyph.top);
      y += glyph.bottom - glyph.top;
      width = std::max(width, glyph.width);
    }
    const LayoutSize content{.width = width, .height = std::max(0.0F, y)};
    m_content->setSize(content.width, content.height);
    const float revealed = content.width * m_fraction.value();
    // The content hugs the edge away from the screen's, so the growing width uncovers it from the screen's edge.
    m_content->setPosition(m_side == BarSide::Left ? revealed - content.width : 0.0F, 0.0F);
    return LayoutSize{.width = revealed, .height = content.height};
  }

  LayoutSize ScrollHint::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
    return constraints.constrain(place(renderer));
  }

  void ScrollHint::doLayout(Renderer& renderer) {
    const LayoutSize size = place(renderer);
    if (!sizeAssignedByLayout()) {
      setSize(size.width, size.height);
    }
  }

  SideArea::SideArea(const kit::Appearance& appearance, BarSide side) : m_side(side) {
    m_hint = static_cast<ScrollHint*>(addChild(std::make_unique<ScrollHint>(appearance, side)));
    setAcceptedButtons(buttonMask(BTN_LEFT));
    setOnPress([this](const PointerData& data) {
      if (data.pressed && data.button == BTN_LEFT && m_onPressed) {
        m_onPressed();
      }
    });
    setOnAxisHandler([this](const PointerData& data) { return onAxis(data); });
  }

  SideArea::~SideArea() = default;

  bool SideArea::onAxis(const PointerData& data) {
    if (data.axis != WL_POINTER_AXIS_VERTICAL_SCROLL) {
      return false;
    }
    // The rest of a scroll gesture still reaches the area after the pointer left it; it steps, but there is nothing
    // to move away from.
    if (m_containsPointer) {
      m_focus.scrolled(data.localX, data.localY);
    }
    const ScrollStep step = scrollStepFor(data.scrollSteps());
    if (step != ScrollStep::None && m_onScroll) {
      m_onScroll(step);
    }
    return true;
  }

  void SideArea::setContainsPointer(bool contains) {
    if (contains == m_containsPointer) {
      return;
    }
    m_containsPointer = contains;
    m_hint->setReveal(contains);
    // FocusedScrollMouseArea's onContainsMouseChanged runs before its onExited stops the tracking.
    if (!contains && m_focus.left() && m_onMovedAway) {
      m_onMovedAway();
    }
    if (m_onContainsPointer) {
      m_onContainsPointer(contains);
    }
  }

  void SideArea::pointerMoved(float x, float y) {
    if (m_focus.moved(x, y) && m_onMovedAway) {
      m_onMovedAway();
    }
  }

  void SideArea::doLayout(Renderer& renderer) {
    // The section's widgets place themselves in the room the scene gave the area; the hint sits at the bar's edge.
    InputArea::doLayout(renderer);
    if (m_hint->visible()) {
      const float x = m_side == BarSide::Left ? 0.0F : width() - m_hint->width();
      m_hint->setPosition(x, (height() - m_hint->height()) / 2.0F);
    }
  }

  void SideHoverTracker::hoverChanged(InputArea* next) {
    SideArea* side = nullptr;
    for (Node* node = next; node != nullptr; node = node->parent()) {
      if (auto* area = dynamic_cast<SideArea*>(node); area != nullptr) {
        side = area;
        break;
      }
    }
    SideArea* previous = current();
    if (side == previous) {
      return;
    }
    m_current = side;
    m_currentLifetime = side != nullptr ? side->lifetime() : std::weak_ptr<void>{};
    if (previous != nullptr) {
      previous->setContainsPointer(false);
    }
    if (side != nullptr) {
      side->setContainsPointer(true);
    }
  }

  void SideHoverTracker::pointerMoved(float sceneX, float sceneY) {
    SideArea* side = current();
    float x = 0.0F;
    float y = 0.0F;
    if (side != nullptr && Node::mapFromScene(side, sceneX, sceneY, x, y)) {
      side->pointerMoved(x, y);
    }
  }

  SideArea* SideHoverTracker::current() const noexcept { return m_currentLifetime.expired() ? nullptr : m_current; }

} // namespace ii::bar
