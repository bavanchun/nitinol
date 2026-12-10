// Headless pixel test for RippleNode. Exits 77 (meson: skipped) without a surfaceless GLES context.

#include "render/scene/node.h"
#include "render/scene/ripple_node.h"
#include "tests/gl_test_harness.h"
#include "tests/test_check.h"

#include <array>
#include <cstdint>
#include <memory>
#include <utility>

namespace {

  using gl_test::Harness;
  using gl_test::Image;
  using gl_test::near;

  Image renderRipple(Harness& h, const RippleStyle& style, float opacity, float scale) {
    Node root;
    root.setSize(100, 60);
    auto ripple = std::make_unique<RippleNode>();
    ripple->setSize(100, 60);
    ripple->setOpacity(opacity);
    ripple->setStyle(style);
    root.addChild(std::move(ripple));
    return h.render(root, 100, 60, scale);
  }

  // Radius 60 at (40, 30): solid to 18 px, fading to nothing at 30 px, transparent beyond.
  void gradientCase(Harness& h, float scale) {
    RippleStyle style;
    style.color = rgba(1.0F, 0.0F, 0.0F, 1.0F);
    style.centerX = 40.0F;
    style.centerY = 30.0F;
    style.radius = 60.0F;
    const Image img = renderRipple(h, style, 1.0F, scale);
    const auto px = [&](float x, float y) {
      return img.at(static_cast<std::uint32_t>(x * scale), static_cast<std::uint32_t>(y * scale));
    };
    TEST_CHECK(near(px(40.0F, 30.0F).a, 1.0F));
    TEST_CHECK(near(px(40.0F, 30.0F).r, 1.0F));
    TEST_CHECK(near(px(55.0F, 30.0F).a, 1.0F));                 // inside the solid core (15 px)
    TEST_CHECK(near(px(64.0F, 30.0F).a, 0.5F, 0.06F));          // 24 px: halfway through the fade
    TEST_CHECK(near(px(64.0F, 30.0F).r, px(64.0F, 30.0F).a));   // premultiplied, same hue
    TEST_CHECK(px(75.0F, 30.0F).a == 0.0F);                     // 35 px: past the fade
    TEST_CHECK(near(px(40.0F, 10.0F).a, 10.0F / 12.0F, 0.06F)); // 20 px: (30 - 20) / (30 - 18)
    TEST_CHECK(near(px(40.0F, 1.0F).a, 1.0F / 12.0F, 0.06F));   // 29 px: nearly gone
  }

  void opacityCase(Harness& h) {
    RippleStyle style;
    style.color = rgba(1.0F, 0.0F, 0.0F, 1.0F);
    style.centerX = 50.0F;
    style.centerY = 30.0F;
    style.radius = 100.0F;
    const Image img = renderRipple(h, style, 0.5F, 1.0F);
    TEST_CHECK(near(img.at(50, 30).a, 0.5F));
  }

  void emptyCase(Harness& h) {
    RippleStyle style;
    style.color = rgba(1.0F, 0.0F, 0.0F, 1.0F);
    style.radius = 0.0F; // a ripple that has not started growing
    const Image img = renderRipple(h, style, 1.0F, 1.0F);
    for (const auto& [x, y] :
         std::array<std::pair<std::uint32_t, std::uint32_t>, 3>{{{0U, 0U}, {50U, 30U}, {99U, 59U}}}) {
      TEST_CHECK(img.at(x, y).a == 0.0F);
    }
  }

} // namespace

int main() {
  Harness h;
  if (!h.init()) {
    return 77;
  }
  gradientCase(h, 1.0F);
  gradientCase(h, 2.0F);
  opacityCase(h);
  emptyCase(h);
  return 0;
}
