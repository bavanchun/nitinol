// BarGroup: measured size, item placement and the plate, horizontal and vertical.

#include "ii/kit/appearance.h"
#include "ii/kit/bar_group.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <memory>

namespace {

  using ii::kit::Appearance;
  using ii::kit::BarGroup;

  Node* fixed(BarGroup& group, float width, float height) {
    auto node = std::make_unique<Node>();
    node->setSize(width, height);
    return group.addItem(std::move(node));
  }

  void horizontalCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);
    BarGroup group(appearance);
    Node* a = fixed(group, 20.0F, 10.0F);
    Node* b = fixed(group, 30.0F, 14.0F);
    Node* c = fixed(group, 16.0F, 16.0F);

    // Items 66 + two gaps of 4 + padding 5 on both sides; the bar's thickness across.
    const LayoutSize size = group.measure(renderer, LayoutConstraints::unconstrained());
    TEST_NEAR(size.width, 84.0F, 0.01F);
    TEST_NEAR(size.height, 40.0F, 0.0F);

    group.arrange(renderer, LayoutRect{.x = 7.0F, .y = 3.0F, .width = size.width, .height = size.height});
    TEST_NEAR(group.x(), 7.0F, 0.0F);
    TEST_NEAR(group.y(), 3.0F, 0.0F);
    TEST_NEAR(a->x(), 5.0F, 0.01F);
    TEST_NEAR(b->x(), 29.0F, 0.01F);
    TEST_NEAR(c->x(), 63.0F, 0.01F);
    // Centred across the bar.
    TEST_NEAR(a->y(), 15.0F, 0.01F);
    TEST_NEAR(b->y(), 13.0F, 0.01F);
    TEST_NEAR(c->y(), 12.0F, 0.01F);
  }

  void plateCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);
    for (const bool borderless : {false, true}) {
      Node root;
      root.setSize(84.0F, 40.0F);
      auto* group = static_cast<BarGroup*>(root.addChild(std::make_unique<BarGroup>(appearance, false, borderless)));
      fixed(*group, 66.0F, 10.0F);
      const LayoutSize size = group->measure(renderer, LayoutConstraints::unconstrained());
      group->arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = 84.0F, .height = 40.0F});
      TEST_NEAR(size.height, 40.0F, 0.0F);

      const gl_test::Image image = harness.render(root, 84.0F, 40.0F, 1.0F);
      // The plate is inset 4 px from the top and bottom, and has the layer 1 colour (alpha 0.1 with stock settings).
      const float expected = borderless ? 0.0F : appearance.colors().colLayer1.a;
      TEST_NEAR(image.at(40, 20 - 8).a, expected, 0.02F);
      TEST_NEAR(image.at(40, 2).a, 0.0F, 0.0F);
      TEST_NEAR(image.at(40, 37).a, 0.0F, 0.0F);
      // Its corners are rounded (radius 12 on a 32 px tall plate).
      TEST_NEAR(image.at(0, 4).a, 0.0F, 0.0F);
    }
  }

  void verticalCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);
    BarGroup group(appearance, true);
    Node* a = fixed(group, 20.0F, 10.0F);
    Node* b = fixed(group, 30.0F, 14.0F);
    const LayoutSize size = group.measure(renderer, LayoutConstraints::unconstrained());
    // Items 24 + one gap of 12 + padding 10; the bar's thickness across.
    TEST_NEAR(size.width, 46.0F, 0.0F);
    TEST_NEAR(size.height, 46.0F, 0.01F);
    group.arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = size.width, .height = size.height});
    TEST_NEAR(a->y(), 5.0F, 0.01F);
    TEST_NEAR(b->y(), 27.0F, 0.01F);
    TEST_NEAR(a->x(), 13.0F, 0.01F);
    TEST_NEAR(b->x(), 8.0F, 0.01F);
    TEST_CHECK(group.vertical());
  }

} // namespace

int main() {
  gl_test::Harness harness;
  if (!harness.init()) {
    return 77;
  }
  horizontalCase(harness);
  plateCase(harness);
  verticalCase(harness);
  return 0;
}
