// RoundCorner: the concave ear of each of the four corners, drawn for real.

#include "ii/kit/round_corner.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <memory>

namespace {

  using ii::kit::RoundCorner;

  constexpr float kSize = 25.0F;

  gl_test::Image draw(gl_test::Harness& harness, RoundCorner::Corner corner, float scale) {
    Node root;
    root.setSize(kSize, kSize);
    root.addChild(std::make_unique<RoundCorner>(corner, kSize, rgba(1.0F, 0.0F, 0.0F, 1.0F)));
    return harness.render(root, kSize, kSize, scale);
  }

  // (x, y) in logical px, from the top-left, mirrored so that every corner is read as if it were the top-left one.
  float alphaAt(const gl_test::Image& image, RoundCorner::Corner corner, float x, float y, float scale) {
    const bool right = corner == RoundCorner::Corner::TopRight || corner == RoundCorner::Corner::BottomRight;
    const bool bottom = corner == RoundCorner::Corner::BottomLeft || corner == RoundCorner::Corner::BottomRight;
    const float px = right ? kSize - 1.0F - x : x;
    const float py = bottom ? kSize - 1.0F - y : y;
    return image.at(static_cast<std::uint32_t>((px + 0.5F) * scale), static_cast<std::uint32_t>((py + 0.5F) * scale)).a;
  }

  void cornerCase(gl_test::Harness& harness, RoundCorner::Corner corner, float scale) {
    const gl_test::Image image = draw(harness, corner, scale);
    // The ear hugs its own corner and the straight sides next to it ...
    TEST_NEAR(alphaAt(image, corner, 0.0F, 0.0F, scale), 1.0F, 0.03F);
    TEST_NEAR(alphaAt(image, corner, 1.0F, 12.0F, scale), 1.0F, 0.1F);  // 26.6 px from the disc's centre: outside it
    TEST_NEAR(alphaAt(image, corner, 12.0F, 1.0F, scale), 1.0F, 0.1F);
    // ... and is empty over the disc, which is centred on the opposite corner with the square's side as radius.
    TEST_NEAR(alphaAt(image, corner, 12.0F, 12.0F, scale), 0.0F, 0.0F);
    TEST_NEAR(alphaAt(image, corner, 24.0F, 24.0F, scale), 0.0F, 0.0F);
    TEST_NEAR(alphaAt(image, corner, 1.0F, 20.0F, scale), 0.0F, 0.1F);  // 24.5 px from the centre: inside
    TEST_NEAR(alphaAt(image, corner, 20.0F, 1.0F, scale), 0.0F, 0.1F);
    // Colour is the node's colour.
    const bool right = corner == RoundCorner::Corner::TopRight || corner == RoundCorner::Corner::BottomRight;
    const bool bottom = corner == RoundCorner::Corner::BottomLeft || corner == RoundCorner::Corner::BottomRight;
    const auto earX = static_cast<std::uint32_t>(right ? (kSize - 1.0F) * scale : 0.0F);
    const auto earY = static_cast<std::uint32_t>(bottom ? (kSize - 1.0F) * scale : 0.0F);
    TEST_NEAR(image.at(earX, earY).r, 1.0F, 0.03F);
    TEST_NEAR(image.at(earX, earY).g, 0.0F, 0.03F);
  }

} // namespace

int main() {
  gl_test::Harness harness;
  if (!harness.init()) {
    return 77;
  }
  for (const float scale : {1.0F, 2.0F}) {
    for (const auto corner :
         {RoundCorner::Corner::TopLeft, RoundCorner::Corner::TopRight, RoundCorner::Corner::BottomLeft,
          RoundCorner::Corner::BottomRight}) {
      cornerCase(harness, corner, scale);
    }
  }

  // Changing the corner moves the ear.
  RoundCorner corner(RoundCorner::Corner::TopLeft, 20.0F, rgba(0.0F, 1.0F, 0.0F, 1.0F));
  TEST_NEAR(corner.width(), 20.0F, 0.0F);
  corner.setCorner(RoundCorner::Corner::BottomRight);
  corner.setCornerSize(30.0F);
  TEST_NEAR(corner.height(), 30.0F, 0.0F);
  TEST_CHECK(corner.corner() == RoundCorner::Corner::BottomRight);
  return 0;
}
