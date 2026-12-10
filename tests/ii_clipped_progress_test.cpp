// ClippedProgress: the pill, the fill's direction and the text knocked out of it.

#include "ii/kit/appearance.h"
#include "ii/kit/clipped_progress.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <cstdio>
#include <memory>
#include <string>

namespace {

  using ii::kit::Appearance;
  using ii::kit::ClippedProgress;

  gl_test::Image draw(
      gl_test::Harness& harness, float width, float height, bool vertical, float value, const char* text, float scale
  ) {
    const Appearance appearance;
    Node root;
    root.setSize(width, height);
    auto* progress =
        static_cast<ClippedProgress*>(root.addChild(std::make_unique<ClippedProgress>(appearance, vertical)));
    progress->setBarSize(width, height);
    progress->setHighlightColor(rgba(1.0F, 1.0F, 1.0F, 1.0F));
    progress->setValue(value);
    if (text != nullptr) {
      progress->setText(text);
    }
    auto renderer = ii_test::makeRenderer(harness);
    root.layout(renderer);
    return harness.render(root, width, height, scale);
  }

  void pixelCase(gl_test::Harness& harness) {
    for (const float scale : {1.0F, 2.0F}) {
      const auto px = [&](const gl_test::Image& image, float x, float y) {
        return image.at(static_cast<std::uint32_t>(x * scale), static_cast<std::uint32_t>(y * scale));
      };
      // Horizontal, half full, no text: the left half is the fill, the right half the half-alpha track, and the
      // pill's corners (radius 9) are empty.
      const gl_test::Image half = draw(harness, 30.0F, 18.0F, false, 0.5F, "", scale);
      TEST_NEAR(px(half, 5.5F, 9.5F).a, 1.0F, 0.05F);
      TEST_NEAR(px(half, 24.5F, 9.5F).a, 0.5F, 0.05F);
      TEST_NEAR(px(half, 0.5F, 0.5F).a, 0.0F, 0.0F);
      TEST_NEAR(px(half, 29.5F, 17.5F).a, 0.0F, 0.0F);
      TEST_NEAR(px(half, 10.5F, 0.5F).a, 1.0F, 0.1F); // the straight top edge of the fill

      // Vertical: the fill grows from the bottom.
      const gl_test::Image tall = draw(harness, 18.0F, 30.0F, true, 0.5F, "", scale);
      TEST_NEAR(px(tall, 9.0F, 27.5F).a, 1.0F, 0.05F);
      TEST_NEAR(px(tall, 9.0F, 2.5F).a, 0.5F, 0.05F);

      // The text is cut out: the same pill with a percentage has less ink, and the cut stays inside the pill.
      const gl_test::Image plain = draw(harness, 30.0F, 18.0F, false, 0.5F, "", scale);
      const gl_test::Image labelled = draw(harness, 30.0F, 18.0F, false, 0.5F, nullptr, scale);
      const float plainInk = ii_test::alphaSum(plain);
      const float labelledInk = ii_test::alphaSum(labelled);
      std::printf("scale %.0f: pill alpha %.1f, with 50 cut out %.1f\n", scale, plainInk, labelledInk);
      TEST_CHECK(labelledInk < plainInk - 8.0F * scale * scale);
      TEST_CHECK(labelledInk > plainInk * 0.5F);
      TEST_NEAR(px(labelled, 0.5F, 0.5F).a, 0.0F, 0.0F);

      // A leading glyph is knocked out with the text, and takes the text's room: more ink gone, still inside the pill.
      {
        const Appearance appearance;
        Node root;
        root.setSize(30.0F, 18.0F);
        auto* withIcon = static_cast<ClippedProgress*>(root.addChild(std::make_unique<ClippedProgress>(appearance)));
        withIcon->setHighlightColor(rgba(1.0F, 1.0F, 1.0F, 1.0F));
        withIcon->setValue(0.5F);
        withIcon->setLeadingIcon("bolt", 12.0F, 1.0F, -2.0F, -2.0F);
        TEST_CHECK(withIcon->hasLeadingIcon());
        auto renderer = ii_test::makeRenderer(harness);
        root.layout(renderer);
        const gl_test::Image bolted = harness.render(root, 30.0F, 18.0F, scale);
        const float boltedInk = ii_test::alphaSum(bolted);
        TEST_CHECK(boltedInk < labelledInk - 3.0F * scale * scale);
        TEST_CHECK(boltedInk > plainInk * 0.4F);
        TEST_NEAR(px(bolted, 0.5F, 0.5F).a, 0.0F, 0.0F);
        withIcon->clearLeadingIcon();
        TEST_CHECK(!withIcon->hasLeadingIcon());
      }

      // Full value fills the whole pill.
      const gl_test::Image full = draw(harness, 30.0F, 18.0F, false, 1.0F, "", scale);
      TEST_NEAR(px(full, 25.5F, 9.5F).a, 1.0F, 0.05F);
    }
  }

  void stateCase() {
    const Appearance appearance;
    ClippedProgress progress(appearance);
    TEST_NEAR(progress.width(), ClippedProgress::kDefaultWidth, 0.0F);
    TEST_NEAR(progress.height(), ClippedProgress::kDefaultHeight, 0.0F);
    auto* label = static_cast<TextNode*>(progress.mask()->children().at(0).get());
    progress.setText("éé");
    TEST_CHECK(label->fontWeight() == FontWeight::SemiBold);
    progress.setText("ééé");
    TEST_CHECK(label->fontWeight() == FontWeight::Medium);
    progress.setValue(7.0F);
    TEST_NEAR(progress.value(), 1.0F, 0.0F);
    progress.setBarSize(40.0F, 20.0F);
    TEST_NEAR(progress.width(), 40.0F, 0.0F);
    TEST_NEAR(progress.height(), 20.0F, 0.0F);
  }

} // namespace

int main() {
  stateCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return 77;
  }
  pixelCase(harness);
  return 0;
}
