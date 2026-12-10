// TooltipBubble: sized from its text, grows and fades with the shown flag, and the popup placement of a tooltip.

#include "ii/kit/appearance.h"
#include "ii/kit/tooltip.h"
#include "render/animation/animation_manager.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"
#include "xdg-shell-client-protocol.h"

#include <memory>

namespace {

  using ii::kit::Appearance;
  using ii::kit::PopupEdge;
  using ii::kit::TooltipBubble;

  void placementCase() {
    // A 40 x 30 item at (100, 5); a 90 x 24 bubble: the popup is the bubble plus 10 px / 5 px each side, anchored on
    // the item's top edge and growing upwards.
    const auto placement = ii::kit::placeTooltip(100.0F, 5.0F, 40.0F, 30.0F, 90.0F, 24.0F);
    TEST_NEAR(placement.anchorX, 100.0F, 0.0F);
    TEST_NEAR(placement.anchorY, 5.0F, 0.0F);
    TEST_NEAR(placement.anchorWidth, 40.0F, 0.0F);
    TEST_NEAR(placement.anchorHeight, 30.0F, 0.0F);
    TEST_NEAR(placement.width, 110.0F, 0.0F);
    TEST_NEAR(placement.height, 34.0F, 0.0F);
    TEST_CHECK(placement.anchor == PopupEdge::Top && placement.gravity == PopupEdge::Top);
    TEST_CHECK((placement.constraintAdjustment & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X) != 0);
    TEST_CHECK((placement.constraintAdjustment & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y) != 0);
    TEST_NEAR(placement.bubbleX, 10.0F, 0.0F);
    TEST_NEAR(placement.bubbleY, 5.0F, 0.0F);

    // Fractional bubble sizes round the popup up to whole pixels.
    const auto rounded = ii::kit::placeTooltip(0.0F, 0.0F, 10.0F, 10.0F, 50.2F, 20.1F, PopupEdge::Bottom, 4.0F, 2.0F);
    TEST_NEAR(rounded.width, 59.0F, 0.0F);
    TEST_NEAR(rounded.height, 25.0F, 0.0F);
    TEST_CHECK(rounded.anchor == PopupEdge::Bottom);
  }

  void attachmentCase() {
    ii_test::MotionGuard slow(true, 0.01F);
    const Appearance appearance;
    AnimationManager animations;
    Node root;
    auto* bubble = static_cast<TooltipBubble*>(root.addChild(std::make_unique<TooltipBubble>(appearance)));
    bubble->setShown(true);
    root.setAnimationManager(&animations);
    animations.tick(0.0F);
    TEST_CHECK(bubble->progress() > 0.0F && bubble->progress() < 0.5F);
  }

  void bubbleCase(gl_test::Harness& harness) {
    const Appearance appearance;
    AnimationManager animations;
    Node root;
    root.setAnimationManager(&animations);
    auto* bubble = static_cast<TooltipBubble*>(root.addChild(std::make_unique<TooltipBubble>(appearance)));
    auto renderer = ii_test::makeRenderer(harness);

    bubble->setText("Resources");
    root.layout(renderer);
    const float shortWidth = bubble->implicitWidth();
    // Text plus 10 px either side and 5 px above and below.
    TEST_CHECK(shortWidth > 20.0F);
    TEST_CHECK(bubble->implicitHeight() > 10.0F && bubble->implicitHeight() < 40.0F);
    TEST_NEAR(bubble->width(), shortWidth, 0.0F);

    bubble->setText("A much longer tooltip line");
    root.layout(renderer);
    TEST_CHECK(bubble->implicitWidth() > shortWidth + 40.0F);

    // Hidden: nothing drawn. The popup that carries the bubble keeps its size.
    TEST_NEAR(bubble->progress(), 0.0F, 0.0F);
    TEST_NEAR(bubble->bubbleWidth(), 0.0F, 0.0F);
    TEST_NEAR(ii_test::alphaSum(harness.render(root, 200.0F, 40.0F, 1.0F)), 0.0F, 0.0F);

    // Shown: grows over 200 ms. Slowed down, it has begun and is far from done; at full speed with motion off it lands.
    {
      ii_test::MotionGuard slow(true, 0.01F);
      bubble->setShown(true);
      animations.tick(0.0F);
      const float midWidth = bubble->bubbleWidth();
      TEST_CHECK(midWidth > 0.0F && midWidth < bubble->implicitWidth() * 0.5F);
      TEST_NEAR(bubble->bubbleHeight() / bubble->implicitHeight(), midWidth / bubble->implicitWidth(), 1e-4F);
      bubble->setShown(false);
      animations.cancelAll();
    }
    ii_test::MotionGuard instant(false);
    bubble->setShown(true);
    animations.tick(0.0F);
    TEST_NEAR(bubble->progress(), 1.0F, 0.0F);
    TEST_NEAR(bubble->bubbleWidth(), bubble->implicitWidth(), 0.0F);

    // Fully shown, the bubble's corner and middle carry the tooltip colour (the corner just inside the radius 8 curve).
    const gl_test::Image shown = harness.render(root, 200.0F, 40.0F, 1.0F);
    const Color expected = appearance.colors().colTooltip;
    const auto cx = static_cast<std::uint32_t>(bubble->implicitWidth() / 2.0F);
    const auto top = static_cast<std::uint32_t>(2);
    TEST_NEAR(shown.at(cx, top).a, 1.0F, 0.05F);
    TEST_NEAR(shown.at(cx, top).r, expected.r, 0.05F);
    TEST_NEAR(shown.at(0, 0).a, 0.0F, 0.0F); // the rounded corner

    // Hiding takes it back to nothing.
    bubble->setShown(false);
    animations.tick(0.0F);
    TEST_NEAR(bubble->progress(), 0.0F, 0.0F);
    TEST_NEAR(ii_test::alphaSum(harness.render(root, 200.0F, 40.0F, 1.0F)), 0.0F, 0.0F);

    // Without an animation manager the flag takes effect at once.
    TooltipBubble loose(appearance);
    loose.setShown(true);
    TEST_NEAR(loose.progress(), 1.0F, 0.0F);
  }

} // namespace

int main() {
  placementCase();
  attachmentCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return 77;
  }
  bubbleCase(harness);
  return 0;
}
