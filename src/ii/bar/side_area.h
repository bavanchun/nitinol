#pragma once

#include "core/timer_manager.h"
#include "ii/kit/animated_float.h"
#include "ii/kit/appearance.h"
#include "ii/kit/material_symbol.h"
#include "ii/kit/ripple_button.h"
#include "render/scene/input_area.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

class Renderer;

namespace ii::bar {

  // Which end of the bar a side area covers.
  enum class BarSide : std::uint8_t { Left, Right };

  // One wheel step of FocusedScrollMouseArea.qml: scrollUp for a step away from the user, scrollDown towards.
  enum class ScrollStep : std::uint8_t { None, Up, Down };

  // InputArea::PointerData::scrollSteps() (positive = down, as Wayland reports it) as a step.
  [[nodiscard]] ScrollStep scrollStepFor(float steps) noexcept;

  // Audio.qml's volume step: 1 % below 10 %, 2 % from there on.
  [[nodiscard]] float volumeStep(float volume) noexcept;
  // Audio.qml's incrementVolume (min(1, v + step)) and decrementVolume (v - step, never below 0) for one wheel step.
  // A volume above 100 % comes back to 100 % on the next step up, as in the QML.
  [[nodiscard]] float volumeAfterScroll(float volume, ScrollStep step) noexcept;

  // The bar's volume wheel: Audio.qml's step, taken from the volume the last step asked for rather than the live one
  // while the same sink is being scrolled. Quickshell's volume setter updates at once; here the WirePlumber read-back
  // of an earlier write can land between two notches and would make the next one repeat or drop a step.
  class VolumeScrollTarget {
  public:
    using Clock = std::chrono::steady_clock;
    // How long after a step the next one on the same sink still starts from its target (PipeWireService's hold).
    static constexpr std::chrono::milliseconds kHold{800};

    // The volume one `step` on `sinkId` asks for, whose live volume is `current`, at `now`; remembered as the target.
    [[nodiscard]] float step(std::uint32_t sinkId, float current, ScrollStep step, Clock::time_point now) noexcept;

  private:
    std::optional<std::uint32_t> m_sinkId;
    float m_target = 0.0F;
    Clock::time_point m_at;
  };

  // Paces the left wheel's brightness steps, each one a `qs ipc call` process of the legacy shell (end-4 steps
  // in-process; a detent wheel can spin hundreds of notches a second). A step goes out at once when the last one went
  // at least kInterval ago and none waits; otherwise it waits its turn, in order, one going out every kInterval. At
  // most kMaxQueued wait, the full 0-100 % range at Brightness.qml's 5 % steps; further notches are dropped.
  class ScrollStepPacer {
  public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::milliseconds kInterval{50};
    static constexpr std::size_t kMaxQueued = 20;

    // A notch at `now`. True: send it now. False: it waits (or was dropped, or was None).
    [[nodiscard]] bool push(ScrollStep step, Clock::time_point now);
    // The oldest waiting step, to send at `now` (None when nothing waits). Call it every kInterval while pending().
    [[nodiscard]] ScrollStep pop(Clock::time_point now);
    [[nodiscard]] bool pending() const noexcept { return !m_queue.empty(); }
    [[nodiscard]] std::size_t queued() const noexcept { return m_queue.size(); }

  private:
    std::deque<ScrollStep> m_queue;
    std::optional<Clock::time_point> m_lastSent;
  };

  // The left side area's hint icon: light_mode at full gamma (Hyprsunset.gamma 100), wb_twilight below.
  [[nodiscard]] const char* brightnessHintIcon(int gamma) noexcept;

  // The idle background of the sidebar buttons follows the hover of the side area around them
  // (`colBackground: barLeftSideMouseArea.hovered ? colLayer1Hover : transparent`); the other colours are fixed.
  [[nodiscard]] kit::RippleButton::Colors sideButtonColors(const kit::Appearance& appearance, bool areaHovered);

  // FocusedScrollMouseArea.qml's movedAway: after a scroll, moving the pointer more than 20 px from where it scrolled,
  // or out of the area, reports once that the pointer moved away (the OSD that the scroll showed can go).
  class ScrollFocus {
  public:
    static constexpr float kMoveThreshold = 20.0F;

    // A wheel event at (x, y): tracking starts, or restarts from here.
    void scrolled(float x, float y) noexcept;
    // The pointer moved to (x, y). True, once, when that is farther than the threshold from the last scroll.
    [[nodiscard]] bool moved(float x, float y) noexcept;
    // The pointer left the area. True when it was tracking a scroll.
    [[nodiscard]] bool left() noexcept;
    [[nodiscard]] bool tracking() const noexcept { return m_tracking; }

  private:
    float m_x = 0.0F;
    float m_y = 0.0F;
    bool m_tracking = false;
  };

  // ScrollHint.qml: a Revealer at the bar's edge holding a column of three 14 px symbols (up arrow, `icon`, down arrow)
  // in the subtext colour, 5 px overlapping. Revealing grows its width from 0 (elementMoveEnter) with the content
  // pinned to the edge away from the screen's, so it slides in from the screen edge. Hovering the hint for 500 ms
  // shows its tooltip (setOnTooltipChanged); a hint takes no button.
  class ScrollHint final : public InputArea {
  public:
    static constexpr float kIconSize = 14.0F;
    static constexpr float kSpacing = -5.0F;
    static constexpr int kTooltipDelayMs = 500;

    ScrollHint(const kit::Appearance& appearance, BarSide side);
    ScrollHint(kit::Appearance&&, BarSide) = delete;
    ScrollHint(const kit::Appearance&&, BarSide) = delete;
    // A hint going while its tooltip shows tells the callback it hides, so the popup does not outlive its anchor.
    ~ScrollHint() override;

    void setReveal(bool reveal);
    void setIcon(std::string_view icon);
    // The tooltip's text, already translated.
    void setTooltipText(std::string text) { m_tooltipText = std::move(text); }
    // Told when the tooltip should show or hide; the bar's tooltip popup follows it.
    void setOnTooltipChanged(std::function<void(bool shown)> callback) { m_onTooltipChanged = std::move(callback); }

    [[nodiscard]] bool revealed() const noexcept { return m_reveal; }
    [[nodiscard]] const std::string& icon() const noexcept { return m_icon->text(); }
    [[nodiscard]] const std::string& tooltipText() const noexcept { return m_tooltipText; }
    [[nodiscard]] bool tooltipShown() const noexcept { return m_tooltipShown; }
    // The width revealed now, as a fraction of the content's.
    [[nodiscard]] float revealedFraction() const noexcept { return m_fraction.value(); }

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    LayoutSize place(Renderer& renderer);
    void setTooltipShown(bool shown);

    BarSide m_side;
    Node* m_content = nullptr;
    kit::MaterialSymbol* m_up = nullptr;
    kit::MaterialSymbol* m_icon = nullptr;
    kit::MaterialSymbol* m_down = nullptr;
    kit::AnimatedFloat m_fraction;
    bool m_reveal = false;
    std::string m_tooltipText;
    bool m_tooltipShown = false;
    Timer m_tooltipTimer;
    std::function<void(bool)> m_onTooltipChanged;
  };

  // BarContent.qml's side areas (FocusedScrollMouseArea + ScrollHint): the left one runs from the bar's left end to
  // the centre row, the right one from the row to the right end, and every widget of that section lives in it. A
  // wheel step anywhere in it (also over its widgets, which take no wheel) is reported (setOnScroll); a left press
  // that no widget took is reported (setOnPressed); after a scroll the pointer moving away is reported
  // (setOnMovedAway). While the pointer is in the area, its widgets included, the hint shows and
  // setOnContainsPointerChanged is told.
  //
  // The pointer's presence and motion come from SideHoverTracker, which the bar panel feeds from its input dispatcher
  // and the surface's pointer motion, so motion over a widget of the area counts towards movedAway as in Qt.
  class SideArea final : public InputArea {
  public:
    SideArea(const kit::Appearance& appearance, BarSide side);
    SideArea(kit::Appearance&&, BarSide) = delete;
    SideArea(const kit::Appearance&&, BarSide) = delete;
    ~SideArea() override;

    void setOnScroll(std::function<void(ScrollStep)> callback) { m_onScroll = std::move(callback); }
    void setOnPressed(std::function<void()> callback) { m_onPressed = std::move(callback); }
    void setOnMovedAway(std::function<void()> callback) { m_onMovedAway = std::move(callback); }
    void setOnContainsPointerChanged(std::function<void(bool)> callback) { m_onContainsPointer = std::move(callback); }

    // The pointer entered or left the area or one of its widgets (SideHoverTracker).
    void setContainsPointer(bool contains);
    // The pointer moved to (x, y) in the area's coordinates while it was in the area.
    void pointerMoved(float x, float y);

    [[nodiscard]] BarSide side() const noexcept { return m_side; }
    [[nodiscard]] bool containsPointer() const noexcept { return m_containsPointer; }
    [[nodiscard]] ScrollHint& hint() noexcept { return *m_hint; }
    [[nodiscard]] const ScrollHint& hint() const noexcept { return *m_hint; }
    // Expires when the area is destroyed; SideHoverTracker checks it before touching the area.
    [[nodiscard]] std::weak_ptr<void> lifetime() const noexcept { return m_lifetime; }

  protected:
    void doLayout(Renderer& renderer) override;

  private:
    bool onAxis(const PointerData& data);

    BarSide m_side;
    ScrollHint* m_hint = nullptr;
    ScrollFocus m_focus;
    bool m_containsPointer = false;
    std::shared_ptr<int> m_lifetime = std::make_shared<int>(0);
    std::function<void(ScrollStep)> m_onScroll;
    std::function<void()> m_onPressed;
    std::function<void()> m_onMovedAway;
    std::function<void(bool)> m_onContainsPointer;
  };

  // Qt's hover propagation for the side areas: the input dispatcher hovers one area at a time, the innermost, while a
  // QML MouseArea also stays hovered over its children. Feed it every hover change of the bar's dispatcher
  // (InputDispatcher::setHoverChangeCallback) and the pointer's motion, in the scene's coordinates.
  class SideHoverTracker {
  public:
    SideHoverTracker() = default;
    SideHoverTracker(const SideHoverTracker&) = delete;
    SideHoverTracker& operator=(const SideHoverTracker&) = delete;

    // The dispatcher now hovers `next` (null: nothing).
    void hoverChanged(InputArea* next);
    void pointerMoved(float sceneX, float sceneY);

    [[nodiscard]] SideArea* current() const noexcept;

  private:
    SideArea* m_current = nullptr;
    std::weak_ptr<void> m_currentLifetime;
  };

} // namespace ii::bar
