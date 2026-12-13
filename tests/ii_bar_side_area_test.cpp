// SideArea and its helpers: the wheel step and the volume math of Audio.qml, the movedAway tracking of
// FocusedScrollMouseArea.qml, press and wheel routing, Qt-style hover over the area's widgets (SideHoverTracker), and
// the ScrollHint's reveal, measured and drawn for real.

#include "ii/bar/side_area.h"
#include "ii/kit/appearance.h"
#include "ii/kit/material_symbol.h"
#include "render/animation/animation_manager.h"
#include "render/core/renderer.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <chrono>
#include <cstddef>
#include <linux/input-event-codes.h>
#include <memory>
#include <string_view>
#include <vector>
#include <wayland-client-protocol.h>

namespace {

  using ii::bar::BarSide;
  using ii::bar::ScrollFocus;
  using ii::bar::ScrollHint;
  using ii::bar::ScrollStep;
  using ii::bar::SideArea;
  using ii::bar::SideHoverTracker;
  using ii::kit::Appearance;

  bool sameColor(const Color& a, const Color& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }

  // One wheel notch at (x, y): positive is towards the user (scrollDown).
  bool wheel(SideArea& area, float x, float y, int notches) {
    return area.dispatchAxis(
        x, y, WL_POINTER_AXIS_VERTICAL_SCROLL, WL_POINTER_AXIS_SOURCE_WHEEL, 15.0 * notches, notches, 120 * notches,
        static_cast<float>(notches)
    );
  }

  void stepMathCase() {
    TEST_CHECK(ii::bar::scrollStepFor(1.0F) == ScrollStep::Down);
    TEST_CHECK(ii::bar::scrollStepFor(-1.0F) == ScrollStep::Up);
    TEST_CHECK(ii::bar::scrollStepFor(0.0F) == ScrollStep::None);

    // 1 % below 10 %, 2 % from 10 % on.
    TEST_NEAR(ii::bar::volumeStep(0.0F), 0.01F, 0.0F);
    TEST_NEAR(ii::bar::volumeStep(0.099F), 0.01F, 0.0F);
    TEST_NEAR(ii::bar::volumeStep(0.1F), 0.02F, 0.0F);
    TEST_NEAR(ii::bar::volumeStep(0.8F), 0.02F, 0.0F);

    using ii::bar::volumeAfterScroll;
    TEST_NEAR(volumeAfterScroll(0.05F, ScrollStep::Up), 0.06F, 1e-6F);
    TEST_NEAR(volumeAfterScroll(0.5F, ScrollStep::Up), 0.52F, 1e-6F);
    TEST_NEAR(volumeAfterScroll(0.5F, ScrollStep::Down), 0.48F, 1e-6F);
    TEST_NEAR(volumeAfterScroll(0.05F, ScrollStep::Down), 0.04F, 1e-6F);
    // Up stops at 100 %, and an amplified volume comes back to it; down stops at 0.
    TEST_NEAR(volumeAfterScroll(0.99F, ScrollStep::Up), 1.0F, 0.0F);
    TEST_NEAR(volumeAfterScroll(1.3F, ScrollStep::Up), 1.0F, 0.0F);
    TEST_NEAR(volumeAfterScroll(0.005F, ScrollStep::Down), 0.0F, 0.0F);
    TEST_NEAR(volumeAfterScroll(0.3F, ScrollStep::None), 0.3F, 0.0F);

    TEST_CHECK(std::string_view(ii::bar::brightnessHintIcon(100)) == "light_mode");
    TEST_CHECK(std::string_view(ii::bar::brightnessHintIcon(95)) == "wb_twilight");
    TEST_CHECK(std::string_view(ii::bar::brightnessHintIcon(0)) == "wb_twilight");
  }

  void volumeTargetCase() {
    // A burst on one sink steps from the last target, whatever the live volume echoes back meanwhile.
    using Clock = ii::bar::VolumeScrollTarget::Clock;
    ii::bar::VolumeScrollTarget target;
    const Clock::time_point t0{};
    TEST_NEAR(target.step(7, 0.50F, ScrollStep::Up, t0), 0.52F, 1e-6F);
    TEST_NEAR(target.step(7, 0.50F, ScrollStep::Up, t0 + std::chrono::milliseconds(10)), 0.54F, 1e-6F);
    // The echo of the first write (0.52) lands before the third notch: it still goes to 0.56.
    TEST_NEAR(target.step(7, 0.52F, ScrollStep::Up, t0 + std::chrono::milliseconds(20)), 0.56F, 1e-6F);
    // Audio.qml's step size follows the target: 1 % below 10 %.
    ii::bar::VolumeScrollTarget low;
    TEST_NEAR(low.step(7, 0.11F, ScrollStep::Down, t0), 0.09F, 1e-6F);
    TEST_NEAR(low.step(7, 0.11F, ScrollStep::Down, t0 + std::chrono::milliseconds(5)), 0.08F, 1e-6F);
    // Each step renews the hold; past it, or on another sink, the live volume counts again.
    const auto later = t0 + std::chrono::milliseconds(20) + ii::bar::VolumeScrollTarget::kHold;
    TEST_NEAR(target.step(7, 0.30F, ScrollStep::Up, later), 0.58F, 1e-6F);
    TEST_NEAR(
        target.step(
            7, 0.30F, ScrollStep::Up, later + ii::bar::VolumeScrollTarget::kHold + std::chrono::milliseconds(1)
        ),
        0.32F, 1e-6F
    );
    TEST_NEAR(target.step(9, 0.70F, ScrollStep::Down, later + std::chrono::seconds(2)), 0.68F, 1e-6F);
    // The target stays within Audio.qml's bounds.
    ii::bar::VolumeScrollTarget top;
    TEST_NEAR(top.step(1, 0.99F, ScrollStep::Up, t0), 1.0F, 0.0F);
    TEST_NEAR(top.step(1, 0.99F, ScrollStep::Up, t0), 1.0F, 0.0F);
  }

  void pacerCase() {
    using Clock = ii::bar::ScrollStepPacer::Clock;
    using ii::bar::ScrollStepPacer;
    ScrollStepPacer pacer;
    const Clock::time_point t0{std::chrono::seconds(1)};
    // The first notch goes at once; None never does.
    TEST_CHECK(!pacer.push(ScrollStep::None, t0));
    TEST_CHECK(pacer.push(ScrollStep::Up, t0));
    // Within the interval the next ones wait, in order.
    TEST_CHECK(!pacer.push(ScrollStep::Up, t0 + std::chrono::milliseconds(1)));
    TEST_CHECK(!pacer.push(ScrollStep::Down, t0 + std::chrono::milliseconds(2)));
    TEST_CHECK(pacer.queued() == 2);
    // Past the interval a new notch still waits behind them: the order holds.
    TEST_CHECK(!pacer.push(ScrollStep::Up, t0 + std::chrono::milliseconds(60)));
    TEST_CHECK(pacer.pop(t0 + std::chrono::milliseconds(60)) == ScrollStep::Up);
    TEST_CHECK(pacer.pop(t0 + std::chrono::milliseconds(110)) == ScrollStep::Down);
    TEST_CHECK(pacer.pop(t0 + std::chrono::milliseconds(160)) == ScrollStep::Up);
    TEST_CHECK(!pacer.pending() && pacer.pop(t0) == ScrollStep::None);
    // Idle again: a notch an interval after the last send goes at once, one sooner waits.
    TEST_CHECK(!pacer.push(ScrollStep::Down, t0 + std::chrono::milliseconds(200)));
    TEST_CHECK(pacer.pop(t0 + std::chrono::milliseconds(210)) == ScrollStep::Down);
    TEST_CHECK(pacer.push(ScrollStep::Down, t0 + std::chrono::milliseconds(260)));

    // A burst keeps at most kMaxQueued, the oldest ones, in their order.
    ScrollStepPacer burst;
    std::vector<ScrollStep> sent;
    for (int i = 0; i < 200; ++i) {
      const ScrollStep step = (i % 3 == 2) ? ScrollStep::Down : ScrollStep::Up;
      if (burst.push(step, t0)) {
        sent.push_back(step);
      }
    }
    TEST_CHECK(sent.size() == 1);
    TEST_CHECK(burst.queued() == ScrollStepPacer::kMaxQueued);
    for (int i = 1; burst.pending(); ++i) {
      sent.push_back(burst.pop(t0 + i * ScrollStepPacer::kInterval));
    }
    TEST_CHECK(sent.size() == ScrollStepPacer::kMaxQueued + 1);
    for (std::size_t i = 0; i < sent.size(); ++i) {
      TEST_CHECK(sent[i] == ((i % 3 == 2) ? ScrollStep::Down : ScrollStep::Up));
    }
  }

  void buttonColorsCase() {
    const Appearance appearance;
    const auto& c = appearance.colors();
    const auto idle = ii::bar::sideButtonColors(appearance, false);
    const auto hovered = ii::bar::sideButtonColors(appearance, true);
    TEST_NEAR(idle.background.a, 0.0F, 0.0F);
    TEST_CHECK(sameColor(hovered.background, c.colLayer1Hover));
    TEST_CHECK(sameColor(idle.backgroundHover, c.colLayer1Hover));
    TEST_CHECK(sameColor(hovered.backgroundToggled, c.colSecondaryContainer));
    TEST_CHECK(sameColor(hovered.rippleToggled, c.colSecondaryContainerActive));
  }

  void scrollFocusCase() {
    ScrollFocus focus;
    TEST_CHECK(!focus.moved(100.0F, 100.0F));
    TEST_CHECK(!focus.left());

    focus.scrolled(0.0F, 0.0F);
    TEST_CHECK(focus.tracking());
    TEST_CHECK(!focus.moved(14.0F, 14.0F)); // 19.8 px
    TEST_CHECK(!focus.moved(20.0F, 0.0F));  // exactly the threshold
    TEST_CHECK(focus.moved(15.0F, 15.0F));  // 21.2 px
    TEST_CHECK(!focus.tracking());
    TEST_CHECK(!focus.moved(40.0F, 40.0F));
    TEST_CHECK(!focus.left());

    // A new scroll restarts from where it happened; leaving while tracking reports once.
    focus.scrolled(50.0F, 5.0F);
    TEST_CHECK(!focus.moved(65.0F, 5.0F));
    focus.scrolled(65.0F, 5.0F);
    TEST_CHECK(!focus.moved(80.0F, 5.0F));
    TEST_CHECK(focus.left());
    TEST_CHECK(!focus.left());
  }

  void routingCase() {
    const Appearance appearance;
    SideArea area(appearance, BarSide::Right);
    area.setSize(300.0F, 40.0F);
    int presses = 0;
    int movedAway = 0;
    std::vector<ScrollStep> steps;
    std::vector<bool> containsChanges;
    area.setOnPressed([&] { ++presses; });
    area.setOnScroll([&](ScrollStep step) { steps.push_back(step); });
    area.setOnMovedAway([&] { ++movedAway; });
    area.setOnContainsPointerChanged([&](bool contains) { containsChanges.push_back(contains); });

    // A left press is reported once; the release and other buttons are not taken.
    TEST_CHECK(area.acceptsButton(BTN_LEFT));
    TEST_CHECK(!area.acceptsButton(BTN_RIGHT));
    area.dispatchPress(10.0F, 10.0F, BTN_LEFT, true);
    area.dispatchPress(10.0F, 10.0F, BTN_LEFT, false);
    TEST_CHECK(presses == 1);

    // The rest of a scroll gesture can reach the area after the pointer left it: it steps, but leaves no scroll to
    // move away from.
    TEST_CHECK(wheel(area, 10.0F, 10.0F, 1));
    TEST_CHECK(steps.size() == 1);
    area.pointerMoved(80.0F, 10.0F);
    TEST_CHECK(movedAway == 0);
    steps.clear();

    // Each vertical notch is one step; a horizontal wheel is left to the ancestors.
    area.setContainsPointer(true);
    TEST_CHECK(wheel(area, 10.0F, 10.0F, 1));
    TEST_CHECK(wheel(area, 10.0F, 10.0F, 1));
    TEST_CHECK(wheel(area, 10.0F, 10.0F, -1));
    TEST_CHECK(steps.size() == 3);
    TEST_CHECK(steps[0] == ScrollStep::Down && steps[1] == ScrollStep::Down && steps[2] == ScrollStep::Up);
    TEST_CHECK(!area.dispatchAxis(10.0F, 10.0F, WL_POINTER_AXIS_HORIZONTAL_SCROLL, 0, 15.0, 1, 120, 1.0F));

    // After a scroll, moving more than 20 px reports movedAway once.
    area.pointerMoved(25.0F, 10.0F);
    TEST_CHECK(movedAway == 0);
    area.pointerMoved(31.0F, 10.0F);
    TEST_CHECK(movedAway == 1);
    area.pointerMoved(80.0F, 10.0F);
    TEST_CHECK(movedAway == 1);

    // Presence reveals the hint; leaving after a scroll reports movedAway before the presence change.
    area.setContainsPointer(true);
    TEST_CHECK(area.hint().revealed() && area.hint().visible());
    TEST_CHECK(wheel(area, 40.0F, 10.0F, 1));
    area.setContainsPointer(false);
    TEST_CHECK(movedAway == 2);
    TEST_CHECK(!area.hint().revealed() && !area.hint().visible());
    area.setContainsPointer(false);
    TEST_CHECK(containsChanges.size() == 2 && containsChanges[0] && !containsChanges[1]);
  }

  void hoverTrackerCase() {
    const Appearance appearance;
    Node root;
    root.setSize(1000.0F, 40.0F);
    auto* left = static_cast<SideArea*>(root.addChild(std::make_unique<SideArea>(appearance, BarSide::Left)));
    left->setSize(300.0F, 40.0F);
    auto* right = static_cast<SideArea*>(root.addChild(std::make_unique<SideArea>(appearance, BarSide::Right)));
    right->setPosition(700.0F, 0.0F);
    right->setSize(300.0F, 40.0F);
    auto* button = static_cast<InputArea*>(right->addChild(std::make_unique<InputArea>()));
    button->setPosition(200.0F, 5.0F);
    button->setSize(50.0F, 30.0F);
    auto* outside = static_cast<InputArea*>(root.addChild(std::make_unique<InputArea>()));

    int rightChanges = 0;
    int rightMovedAway = 0;
    right->setOnContainsPointerChanged([&](bool) { ++rightChanges; });
    right->setOnMovedAway([&] { ++rightMovedAway; });

    SideHoverTracker tracker;
    tracker.hoverChanged(right);
    TEST_CHECK(right->containsPointer() && tracker.current() == right);
    // Over the area's own widget the area stays hovered, with no new notification.
    tracker.hoverChanged(button);
    TEST_CHECK(right->containsPointer() && rightChanges == 1);
    tracker.hoverChanged(right);
    TEST_CHECK(rightChanges == 1);

    // Scene motion reaches the area in its own coordinates, even over its widget.
    TEST_CHECK(wheel(*right, 220.0F, 20.0F, 1));
    tracker.pointerMoved(700.0F + 230.0F, 20.0F);
    TEST_CHECK(rightMovedAway == 0);
    tracker.pointerMoved(700.0F + 245.0F, 20.0F);
    TEST_CHECK(rightMovedAway == 1);

    // Into the other area, then onto something in neither.
    tracker.hoverChanged(left);
    TEST_CHECK(!right->containsPointer() && left->containsPointer() && rightChanges == 2);
    tracker.hoverChanged(outside);
    TEST_CHECK(!left->containsPointer() && tracker.current() == nullptr);
    tracker.hoverChanged(button);
    TEST_CHECK(right->containsPointer());

    // An area that goes away is forgotten, not touched.
    std::unique_ptr<Node> removed = root.removeChild(right);
    removed.reset();
    TEST_CHECK(tracker.current() == nullptr);
    tracker.pointerMoved(10.0F, 10.0F);
    tracker.hoverChanged(nullptr);
    tracker.hoverChanged(left);
    TEST_CHECK(left->containsPointer());
    tracker.hoverChanged(nullptr);
    TEST_CHECK(!left->containsPointer());
  }

  void hintStateCase() {
    const Appearance appearance;
    ScrollHint hint(appearance, BarSide::Left);
    TEST_CHECK(!hint.visible() && !hint.revealed());
    TEST_CHECK(hint.acceptedButtons() == 0);
    hint.setIcon("volume_up");
    TEST_CHECK(hint.icon() == "volume_up");
    hint.setTooltipText("Scroll to change volume");
    TEST_CHECK(hint.tooltipText() == "Scroll to change volume");

    // Without an AnimationManager the reveal lands at once.
    hint.setReveal(true);
    TEST_CHECK(hint.visible());
    TEST_NEAR(hint.revealedFraction(), 1.0F, 0.0F);
    hint.setReveal(false);
    TEST_CHECK(!hint.visible());
    TEST_NEAR(hint.revealedFraction(), 0.0F, 0.0F);

    // The tooltip waits for 500 ms of hover; leaving before that keeps it hidden.
    int tooltipChanges = 0;
    hint.setOnTooltipChanged([&](bool) { ++tooltipChanges; });
    hint.dispatchEnter(1.0F, 1.0F);
    TEST_CHECK(!hint.tooltipShown());
    hint.dispatchLeave();
    TEST_CHECK(!hint.tooltipShown() && tooltipChanges == 0);
  }

  void hintGeometryCase(gl_test::Harness& harness) {
    auto renderer = ii_test::makeRenderer(harness);
    const Appearance appearance;

    for (const BarSide side : {BarSide::Left, BarSide::Right}) {
      Node root;
      root.setSize(400.0F, 40.0F);
      auto* area = static_cast<SideArea*>(root.addChild(std::make_unique<SideArea>(appearance, side)));
      area->setSize(400.0F, 40.0F);
      area->hint().setIcon("volume_up");
      area->setContainsPointer(true);
      area->layout(renderer);

      // Three 14 px symbols overlapping by 5 px, centred on the bar at the screen's edge.
      const ScrollHint& hint = area->hint();
      const ii::kit::MaterialSymbol probe("keyboard_arrow_up", ScrollHint::kIconSize);
      const TextMetrics glyph = renderer.measureText(probe.text(), probe.fontSize(), probe.font());
      TEST_CHECK(hint.width() > 5.0F);
      TEST_NEAR(hint.height(), 3.0F * (glyph.bottom - glyph.top) - 10.0F, 0.5F);
      TEST_NEAR(hint.y(), (40.0F - hint.height()) / 2.0F, 0.01F);
      TEST_NEAR(hint.x(), side == BarSide::Left ? 0.0F : 400.0F - hint.width(), 0.01F);

      // The symbols draw in the subtext colour inside the hint and nowhere else.
      const gl_test::Image image = harness.render(root, 400.0F, 40.0F, 1.0F);
      float inside = 0.0F;
      float elsewhere = 0.0F;
      for (std::uint32_t y = 0; y < image.height; ++y) {
        for (std::uint32_t x = 0; x < image.width; ++x) {
          const bool inHint =
              static_cast<float>(x) >= hint.x() - 1.0F && static_cast<float>(x) <= hint.x() + hint.width();
          (inHint ? inside : elsewhere) += image.at(x, y).a;
        }
      }
      TEST_CHECK(inside > 20.0F);
      TEST_NEAR(elsewhere, 0.0F, 0.0F);

      // Hidden, nothing is drawn.
      area->setContainsPointer(false);
      area->layout(renderer);
      TEST_NEAR(ii_test::alphaSum(harness.render(root, 400.0F, 40.0F, 1.0F)), 0.0F, 0.0F);
    }
  }

  void hintAnimationCase(gl_test::Harness& harness) {
    // Slowed right down, a reveal has started and is nowhere near done.
    ii_test::MotionGuard slow(true, 0.01F);
    auto renderer = ii_test::makeRenderer(harness);
    const Appearance appearance;
    AnimationManager animations;
    Node root;
    root.setAnimationManager(&animations);
    auto* area = static_cast<SideArea*>(root.addChild(std::make_unique<SideArea>(appearance, BarSide::Left)));
    area->setSize(400.0F, 40.0F);
    area->setContainsPointer(true);
    animations.tick(0.0F);
    TEST_CHECK(area->hint().visible());
    TEST_CHECK(area->hint().revealedFraction() > 0.0F && area->hint().revealedFraction() < 0.5F);
    area->layout(renderer);
    const float partial = area->hint().width();
    TEST_CHECK(partial > 0.0F);
    // On the way back it stays visible until its width reaches 0.
    area->setContainsPointer(false);
    animations.tick(0.0F);
    TEST_CHECK(area->hint().visible() && !area->hint().revealed());
  }

} // namespace

int main() {
  stepMathCase();
  volumeTargetCase();
  pacerCase();
  buttonColorsCase();
  scrollFocusCase();
  routingCase();
  hoverTrackerCase();
  hintStateCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  hintGeometryCase(harness);
  hintAnimationCase(harness);
  return 0;
}
