// RippleButton: hover and toggle colours, press / release actions, the ripple's life, and the rounded clip of the
// ripple drawn for real.

#include "ii/kit/appearance.h"
#include "ii/kit/ripple_button.h"
#include "render/animation/animation_manager.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <cmath>
#include <cstdint>
#include <linux/input-event-codes.h>
#include <memory>

namespace {

  using ii::kit::Appearance;
  using ii::kit::RippleButton;
  namespace cu = ii::kit::color_utils;

  bool same(const Color& a, const Color& b, float tolerance = 1e-4F) {
    return std::abs(a.r - b.r) <= tolerance
        && std::abs(a.g - b.g) <= tolerance
        && std::abs(a.b - b.b) <= tolerance
        && std::abs(a.a - b.a) <= tolerance;
  }

  struct Fixture {
    Appearance appearance;
    AnimationManager animations;
    Node root;
    RippleButton* button = nullptr;
    int downs = 0;
    int releases = 0;
    int clicks = 0;
    int alts = 0;
    int middles = 0;

    Fixture() {
      root.setAnimationManager(&animations);
      root.setSize(200.0F, 100.0F);
      button = static_cast<RippleButton*>(root.addChild(std::make_unique<RippleButton>(appearance)));
      button->setSize(100.0F, 30.0F);
      button->setOnDown([this] { ++downs; });
      button->setOnRelease([this] { ++releases; });
      button->setOnClicked([this] { ++clicks; });
      button->setOnAlt([this] { ++alts; });
      button->setOnMiddleClick([this] { ++middles; });
    }

    void press(std::uint32_t code, float x, float y) { button->dispatchPress(x, y, code, true); }
    void release(std::uint32_t code, float x, float y) { button->dispatchPress(x, y, code, false); }
  };

  void inFlightCase() {
    // Slowed right down, a hover has begun and is nowhere near done; a press has a ripple growing and a release one
    // that has started to fade.
    ii_test::MotionGuard slow(true, 0.01F);
    Fixture f;
    const auto colors = RippleButton::Colors::fromAppearance(f.appearance);
    f.button->dispatchEnter(10.0F, 10.0F);
    f.animations.tick(0.0F);
    const Color halfway = f.button->backgroundColor();
    TEST_CHECK(halfway.a > colors.background.a && halfway.a < colors.backgroundHover.a);

    f.press(BTN_LEFT, 30.0F, 10.0F);
    f.animations.tick(0.0F);
    const auto growing = f.button->rippleSample();
    TEST_CHECK(growing.visible && growing.radius < std::hypot(100.0F, 30.0F));
    TEST_NEAR(growing.centerX, 30.0F, 0.0F);
    TEST_NEAR(growing.opacity, 1.0F, 0.0F);
    f.release(BTN_LEFT, 30.0F, 10.0F);
    f.animations.tick(0.0F);
    const auto fading = f.button->rippleSample();
    TEST_CHECK(fading.visible && fading.opacity < 1.0F && fading.opacity > 0.0F);
  }

  void colourCase() {
    ii_test::MotionGuard instant(false);
    Fixture f;
    const auto colors = RippleButton::Colors::fromAppearance(f.appearance);
    // The idle background is the hover colour with its alpha taken away.
    TEST_CHECK(same(colors.background, cu::transparentize(f.appearance.colors().colLayer1Hover)));
    TEST_CHECK(same(colors.ripple, f.appearance.colors().colLayer1Active));
    TEST_CHECK(same(colors.backgroundToggledHover, f.appearance.colors().colPrimaryHover));
    TEST_CHECK(same(f.button->backgroundColor(), colors.background));

    // Hover fades to the hover colour over 200 ms and back.
    f.button->dispatchEnter(10.0F, 10.0F);
    f.animations.tick(0.0F);
    TEST_CHECK(same(f.button->backgroundColor(), colors.backgroundHover));
    f.button->dispatchLeave();
    f.animations.tick(0.0F);
    TEST_CHECK(same(f.button->backgroundColor(), colors.background));

    // Toggled, idle and hovered.
    f.button->setToggled(true);
    f.animations.tick(0.0F);
    TEST_CHECK(same(f.button->backgroundColor(), colors.backgroundToggled));
    f.button->dispatchEnter(10.0F, 10.0F);
    f.animations.tick(0.0F);
    TEST_CHECK(same(f.button->backgroundColor(), colors.backgroundToggledHover));
    f.button->dispatchLeave();
    f.button->setToggled(false);
    f.animations.tick(0.0F);

    // Disabled: dimmed, no background, no input.
    f.button->setEnabled(false);
    f.animations.tick(0.0F);
    TEST_NEAR(f.button->opacity(), 0.4F, 0.0F);
    TEST_NEAR(f.button->backgroundColor().a, 0.0F, 1e-6F);
    TEST_CHECK(!f.button->enabled());
    f.button->setEnabled(true);
    TEST_NEAR(f.button->opacity(), 1.0F, 0.0F);

    // No scene animation manager: the colour jumps.
    RippleButton loose(f.appearance);
    loose.dispatchEnter(1.0F, 1.0F);
    TEST_CHECK(same(loose.backgroundColor(), colors.backgroundHover));
  }

  void pressCase() {
    ii_test::MotionGuard instant(false);
    Fixture f;
    TEST_CHECK(!f.button->down());
    f.press(BTN_LEFT, 30.0F, 10.0F);
    TEST_CHECK(f.button->down());
    TEST_CHECK(f.downs == 1 && f.releases == 0 && f.clicks == 0);

    // The ripple starts at the pointer and keeps full opacity while held.
    f.animations.tick(0.0F);
    const auto full = f.button->rippleSample();
    TEST_CHECK(full.visible);
    TEST_NEAR(full.centerX, 30.0F, 0.0F);
    TEST_NEAR(full.centerY, 10.0F, 0.0F);
    TEST_NEAR(full.radius, std::hypot(100.0F, 30.0F), 1e-2F); // to the far corner, from the origin
    TEST_NEAR(full.opacity, 1.0F, 0.0F);

    // Release: the actions run once, then the ripple fades away.
    f.release(BTN_LEFT, 30.0F, 10.0F);
    TEST_CHECK(!f.button->down());
    TEST_CHECK(f.downs == 1 && f.releases == 1 && f.clicks == 1);
    f.animations.tick(0.0F);
    TEST_CHECK(!f.button->rippleSample().visible);

    // Right and middle buttons run their actions and leave no ripple, and never count as `down`.
    f.press(BTN_RIGHT, 5.0F, 5.0F);
    TEST_CHECK(!f.button->down() && f.alts == 1);
    f.release(BTN_RIGHT, 5.0F, 5.0F);
    f.press(BTN_MIDDLE, 5.0F, 5.0F);
    f.release(BTN_MIDDLE, 5.0F, 5.0F);
    TEST_CHECK(f.middles == 1 && f.clicks == 1 && f.downs == 1);
    f.animations.tick(0.0F);
    TEST_CHECK(!f.button->rippleSample().visible);

    // A cancelled press (the grab was lost) fades the ripple without clicking.
    f.press(BTN_LEFT, 50.0F, 15.0F);
    f.button->dispatchCancel();
    TEST_CHECK(!f.button->down() && f.clicks == 1);
    f.animations.tick(0.0F);
    TEST_CHECK(!f.button->rippleSample().visible);

    // A new press restarts the ripple from nothing.
    f.press(BTN_LEFT, 80.0F, 20.0F);
    f.animations.tick(0.0F);
    TEST_NEAR(f.button->rippleSample().centerX, 80.0F, 0.0F);
    f.release(BTN_LEFT, 80.0F, 20.0F);
    f.animations.tick(0.0F);

    // With the ripple off a press still goes down and clicks.
    f.button->setRippleEnabled(false);
    f.press(BTN_LEFT, 10.0F, 10.0F);
    TEST_CHECK(f.button->down());
    f.release(BTN_LEFT, 10.0F, 10.0F);
    TEST_CHECK(f.clicks == 3 && !f.button->rippleSample().visible);
  }

  void looseCase() {
    // Without an animation manager there is no ripple to leave behind, and nothing breaks.
    const Appearance appearance;
    RippleButton button(appearance);
    button.setSize(100.0F, 30.0F);
    int clicks = 0;
    button.setOnClicked([&] { ++clicks; });
    button.dispatchPress(10.0F, 10.0F, BTN_LEFT, true);
    button.dispatchPress(10.0F, 10.0F, BTN_LEFT, false);
    TEST_CHECK(clicks == 1);
    TEST_CHECK(!button.rippleSample().visible);
  }

  void deletionCase() {
    const Appearance appearance;
    auto button = std::make_unique<RippleButton>(appearance);
    button->setSize(100.0F, 30.0F);
    button->setOnClicked([&button] { button.reset(); });
    button->dispatchPress(10.0F, 10.0F, BTN_LEFT, true);
    button->dispatchPress(10.0F, 10.0F, BTN_LEFT, false);
    TEST_CHECK(button == nullptr);
    button = std::make_unique<RippleButton>(appearance);
    button->setSize(100.0F, 30.0F);
    button->setOnDown([&button] { button.reset(); });
    button->dispatchPress(10.0F, 10.0F, BTN_LEFT, true);
    TEST_CHECK(button == nullptr);
    button = std::make_unique<RippleButton>(appearance);
    button->setSize(100.0F, 30.0F);
    button->setOnRelease([&button] { button.reset(); });
    button->dispatchPress(10.0F, 10.0F, BTN_LEFT, true);
    button->dispatchPress(10.0F, 10.0F, BTN_LEFT, false);
    TEST_CHECK(button == nullptr);
  }

  void radiusCase() {
    ii_test::MotionGuard instant(false);
    Fixture f;
    f.button->setButtonRadius(12.0F);
    f.button->setButtonRadiusPressed(4.0F);
    TEST_NEAR(f.button->effectiveRadius(), 12.0F, 0.0F);
    f.press(BTN_LEFT, 10.0F, 10.0F);
    TEST_NEAR(f.button->effectiveRadius(), 4.0F, 0.0F);
    f.release(BTN_LEFT, 10.0F, 10.0F);
    TEST_NEAR(f.button->effectiveRadius(), 12.0F, 0.0F);
  }

  // The ripple is clipped to the rounded button: solid at the pointer, nothing in the corner outside the radius.
  void pixelCase(gl_test::Harness& harness) {
    ii_test::MotionGuard instant(false);
    const Appearance appearance;
    AnimationManager animations;
    Node root;
    root.setAnimationManager(&animations);
    root.setSize(60.0F, 30.0F);
    auto* button = static_cast<RippleButton*>(root.addChild(std::make_unique<RippleButton>(appearance)));
    button->setSize(60.0F, 30.0F);
    button->setButtonRadius(12.0F);
    RippleButton::Colors colors;
    colors.background = rgba(0.0F, 0.0F, 0.0F, 0.0F);
    colors.backgroundHover = colors.background;
    colors.ripple = rgba(1.0F, 0.0F, 0.0F, 1.0F);
    button->setColors(colors);

    // At rest: nothing drawn.
    TEST_NEAR(ii_test::alphaSum(harness.render(root, 60.0F, 30.0F, 1.0F)), 0.0F, 0.0F);

    button->dispatchPress(30.0F, 15.0F, BTN_LEFT, true);
    animations.tick(0.0F);
    const gl_test::Image image = harness.render(root, 60.0F, 30.0F, 1.0F);
    TEST_NEAR(image.at(30, 15).a, 1.0F, 0.03F);
    TEST_NEAR(image.at(30, 15).r, 1.0F, 0.03F);
    TEST_NEAR(image.at(30, 2).a, 1.0F, 0.05F); // 13 px from the pointer, inside the solid core
    // The corner is 32 px from the pointer, still inside the gradient's fade, but outside the rounded shape.
    TEST_NEAR(image.at(0, 0).a, 0.0F, 0.0F);
    TEST_NEAR(image.at(59, 29).a, 0.0F, 0.0F);
    TEST_NEAR(image.at(1, 1).a, 0.0F, 0.0F);
  }

} // namespace

int main() {
  inFlightCase();
  colourCase();
  pressCase();
  looseCase();
  radiusCase();
  deletionCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return 77;
  }
  pixelCase(harness);
  return 0;
}
