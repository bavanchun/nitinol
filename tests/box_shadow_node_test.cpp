// Headless pixel tests for BoxShadowNode. Exits 77 (meson: skipped) without a surfaceless GLES context.

#include "render/scene/box_shadow_node.h"
#include "render/scene/node.h"
#include "tests/gl_test_harness.h"
#include "tests/test_check.h"

#include <memory>

namespace {

  using gl_test::Harness;
  using gl_test::Image;
  using gl_test::near;

  constexpr float kWidth = 120.0F;
  constexpr float kHeight = 80.0F;

  // A 60 x 30 box at (30, 25) in a 120 x 80 scene.
  Image renderShadow(Harness& h, const BoxShadowStyle& style, float scale) {
    Node root;
    root.setSize(kWidth, kHeight);
    auto shadow = std::make_unique<BoxShadowNode>();
    shadow->setStyle(style);
    shadow->setBox(30.0F, 25.0F, 60.0F, 30.0F);
    root.addChild(std::move(shadow));
    return h.render(root, kWidth, kHeight, scale);
  }

  BoxShadowStyle bar() {
    BoxShadowStyle style;
    style.color = rgba(0.0F, 0.0F, 0.0F, 1.0F);
    style.blur = 9.0F;
    style.offsetY = 1.0F;
    style.spread = 1.0F;
    style.radius = Radii(4.0F);
    return style;
  }

  // Alpha falls off monotonically from the box edge outwards and never reaches past the bleed.
  void falloffCase(Harness& h, float scale) {
    const BoxShadowStyle style = bar();
    const Image img = renderShadow(h, style, scale);
    const auto alpha = [&](float x, float y) {
      return img.at(static_cast<std::uint32_t>(x * scale), static_cast<std::uint32_t>(y * scale)).a;
    };
    const float bleed = BoxShadowNode::bleedFor(style);
    TEST_CHECK(bleed >= 9.0F);

    // Under the box the shadow is solid.
    TEST_CHECK(near(alpha(60.0F, 40.0F), 1.0F, 0.02F));
    // Left of the box, along the vertical centre: nonincreasing, solid near the edge, empty far out.
    float previous = 1.0F;
    for (float x = 40.0F; x >= 30.0F - bleed + 1.0F; x -= 1.0F) {
      const float a = alpha(x, 40.0F);
      TEST_CHECK(a <= previous + 0.01F);
      previous = a;
    }
    TEST_CHECK(alpha(30.0F - 3.0F, 40.0F) > 0.15F);
    TEST_CHECK(alpha(30.0F - bleed + 1.0F, 40.0F) < 0.05F);
    // The offset pushes the shadow down: more under the bottom edge than over the top edge.
    TEST_CHECK(alpha(60.0F, 25.0F + 30.0F + 4.0F) > alpha(60.0F, 25.0F - 4.0F) + 0.02F);
    // A rounded corner is lighter than the straight edge at the same distance.
    TEST_CHECK(alpha(30.0F - 1.0F, 25.0F - 1.0F) < alpha(30.0F - 1.0F, 40.0F));
  }

  void geometryCase() {
    BoxShadowNode node;
    BoxShadowStyle style;
    style.blur = 10.0F;
    style.offsetX = -3.0F;
    style.offsetY = 5.0F;
    style.spread = 2.0F;
    node.setStyle(style);
    node.setBox(10.0F, 20.0F, 100.0F, 40.0F);
    const float bleed = BoxShadowNode::bleedFor(style);
    // ceil(10 x 0.88 + 2 + 5) = 16
    TEST_NEAR(bleed, 16.0F, 1e-6F);
    TEST_NEAR(node.blurRadius(), 8.8F, 1e-5F);
    TEST_NEAR(node.x(), 10.0F - bleed, 1e-5F);
    TEST_NEAR(node.y(), 20.0F - bleed, 1e-5F);
    TEST_NEAR(node.width(), 100.0F + bleed * 2.0F, 1e-5F);
    TEST_NEAR(node.height(), 40.0F + bleed * 2.0F, 1e-5F);
    // No blur, no offset, no spread: the layer is exactly the box.
    node.setStyle({});
    TEST_NEAR(node.x(), 10.0F, 1e-6F);
    TEST_NEAR(node.width(), 100.0F, 1e-6F);
    TEST_NEAR(node.blurRadius(), 0.0F, 1e-6F);
  }

  // A hard shadow (no blur) is a crisp rectangle shifted by the offset and grown by the spread.
  void hardShadowCase(Harness& h) {
    BoxShadowStyle style;
    style.color = rgba(0.0F, 0.0F, 0.0F, 1.0F);
    style.offsetX = 4.0F;
    style.spread = 2.0F;
    const Image img = renderShadow(h, style, 1.0F);
    // Box x 30..90, y 25..55 -> shadow x 32..96, y 23..57.
    TEST_CHECK(near(img.at(94, 40).a, 1.0F));
    TEST_CHECK(img.at(98, 40).a == 0.0F);
    TEST_CHECK(near(img.at(34, 40).a, 1.0F));
    TEST_CHECK(img.at(30, 40).a == 0.0F);
    TEST_CHECK(near(img.at(60, 24).a, 1.0F));
    TEST_CHECK(img.at(60, 21).a == 0.0F);
  }

} // namespace

int main() {
  geometryCase();
  Harness h;
  if (!h.init()) {
    return 77;
  }
  falloffCase(h, 1.0F);
  falloffCase(h, 2.0F);
  hardShadowCase(h);
  return 0;
}
