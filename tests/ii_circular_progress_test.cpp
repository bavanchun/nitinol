// CircularProgress: the pie, its half-alpha track, the knocked-out glyph, and the value's animation.

#include "ii/kit/appearance.h"
#include "ii/kit/circular_progress.h"
#include "render/animation/animation_manager.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <memory>
#include <limits>

namespace {

  using ii::kit::Appearance;
  using ii::kit::CircularProgress;

  constexpr float kSize = 20.0F;

  void valueCase() {
    const Appearance appearance;
    CircularProgress plain(appearance, kSize);
    TEST_NEAR(plain.width(), kSize, 0.0F);
    plain.setValue(1.7F);
    TEST_NEAR(plain.value(), 1.0F, 0.0F);
    TEST_NEAR(plain.shownValue(), 1.0F, 0.0F); // no animation manager: at once
    plain.setValue(-3.0F);
    TEST_NEAR(plain.value(), 0.0F, 0.0F);

    plain.setValue(std::numeric_limits<float>::quiet_NaN());
    TEST_NEAR(plain.value(), 0.0F, 0.0F);
    {
      ii_test::MotionGuard slow(true, 0.01F);
      AnimationManager animations;
      Node root;
      auto* progress = static_cast<CircularProgress*>(root.addChild(std::make_unique<CircularProgress>(appearance, kSize)));
      progress->setValue(1.0F);
      root.setAnimationManager(&animations);
      animations.tick(0.0F);
      TEST_CHECK(progress->shownValue() > 0.0F && progress->shownValue() < 0.5F);
    }

    // With one, the pie follows over 800 ms; a slowed-down animation has begun and is far from its end. With motion
    // off, or with the animation switched off, the pie jumps.
    {
      ii_test::MotionGuard slow(true, 0.01F);
      AnimationManager animations;
      Node root;
      root.setAnimationManager(&animations);
      auto* progress = static_cast<CircularProgress*>(root.addChild(std::make_unique<CircularProgress>(appearance, kSize)));
      progress->setValue(1.0F);
      TEST_NEAR(progress->value(), 1.0F, 0.0F);
      TEST_NEAR(progress->shownValue(), 0.0F, 0.0F);
      animations.tick(0.0F);
      TEST_CHECK(progress->shownValue() > 0.0F && progress->shownValue() < 0.5F);
    }
    {
      ii_test::MotionGuard instant(false);
      AnimationManager animations;
      Node root;
      root.setAnimationManager(&animations);
      auto* progress = static_cast<CircularProgress*>(root.addChild(std::make_unique<CircularProgress>(appearance, kSize)));
      progress->setValue(1.0F);
      TEST_NEAR(progress->shownValue(), 1.0F, 0.0F);
      progress->setAnimationEnabled(false);
      progress->setValue(0.25F);
      TEST_NEAR(progress->shownValue(), 0.25F, 0.0F);
    }
  }

  gl_test::Image drawValue(gl_test::Harness& harness, float value, bool withIcon, float scale) {
    const Appearance appearance;
    Node root;
    root.setSize(kSize, kSize);
    auto* progress = static_cast<CircularProgress*>(root.addChild(std::make_unique<CircularProgress>(appearance, kSize)));
    progress->setColor(rgba(1.0F, 1.0F, 1.0F, 1.0F));
    if (withIcon) {
      progress->setIcon("", 12.0F); // an empty ligature: no glyph, so nothing is cut out
    }
    progress->setValue(value);
    auto renderer = ii_test::makeRenderer(harness);
    root.layout(renderer);
    return harness.render(root, kSize, kSize, scale);
  }

  void pixelCase(gl_test::Harness& harness) {
    for (const float scale : {1.0F, 2.0F}) {
      const auto px = [&](const gl_test::Image& image, float x, float y) {
        return image.at(static_cast<std::uint32_t>(x * scale), static_cast<std::uint32_t>(y * scale));
      };
      // Half full, nothing cut out: right half solid, left half the track at half alpha, outside the disc empty.
      const gl_test::Image half = drawValue(harness, 0.5F, true, scale);
      TEST_NEAR(px(half, 15.5F, 4.5F).a, 1.0F, 0.05F);
      TEST_NEAR(px(half, 15.5F, 15.5F).a, 1.0F, 0.05F);
      TEST_NEAR(px(half, 4.5F, 4.5F).a, 0.5F, 0.05F);
      TEST_NEAR(px(half, 4.5F, 15.5F).a, 0.5F, 0.05F);
      TEST_NEAR(px(half, 0.5F, 0.5F).a, 0.0F, 0.0F); // the disc's corner square is empty

      // Full and empty.
      const gl_test::Image full = drawValue(harness, 1.0F, true, scale);
      TEST_NEAR(px(full, 4.5F, 4.5F).a, 1.0F, 0.05F);
      TEST_NEAR(px(full, 15.5F, 15.5F).a, 1.0F, 0.05F);
      const gl_test::Image empty = drawValue(harness, 0.0F, true, scale);
      TEST_NEAR(px(empty, 15.5F, 4.5F).a, 0.5F, 0.05F);
      TEST_NEAR(px(empty, 4.5F, 4.5F).a, 0.5F, 0.05F);
      // A value of exactly 0 still strokes the radial line Qt draws; the pixel just right of 12 o'clock has more
      // than the track's alpha.
      TEST_CHECK(px(empty, 10.5F, 2.5F).a > 0.55F);

      // The percentage is knocked out of the disc: the default text takes ink away from the same disc.
      const gl_test::Image cutOut = drawValue(harness, 1.0F, false, scale);
      const float inked = ii_test::alphaSum(cutOut);
      const float solid = ii_test::alphaSum(full);
      std::printf("scale %.0f: disc alpha %.1f, with the percentage cut out %.1f\n", scale, solid, inked);
      TEST_CHECK(inked < solid - 5.0F * scale * scale);
      TEST_CHECK(inked > solid * 0.5F);
    }
  }

} // namespace

int main() {
  valueCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return 77;
  }
  pixelCase(harness);
  return 0;
}
