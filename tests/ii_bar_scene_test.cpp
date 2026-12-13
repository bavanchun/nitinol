// BarScene: the bar frame drawn for real (background, corner decorators, shadow, border, sliding) and the slots
// laid out around the centre row.

#include "ii/bar/bar_scene.h"
#include "ii/kit/appearance.h"
#include "ii/kit/tokens.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <cstdint>
#include <memory>

namespace {

  using ii::bar::BarOptions;
  using ii::bar::BarScene;
  using ii::kit::Appearance;

  constexpr float kWidth = 600.0F;

  struct Rendered {
    gl_test::Image image;
    float scale;
    gl_test::Pixel at(float x, float y) const {
      return image.at(static_cast<std::uint32_t>((x + 0.5F) * scale), static_cast<std::uint32_t>((y + 0.5F) * scale));
    }
  };

  Rendered draw(
      gl_test::Harness& harness, const Appearance& appearance, const BarOptions& options, float scale,
      float slide = 0.0F
  ) {
    auto renderer = ii_test::makeRenderer(harness);
    BarScene scene(appearance);
    scene.configure(renderer, options, kWidth, 1920.0F);
    scene.setSlide(slide);
    return {harness.render(scene, kWidth, scene.height(), scale), scale};
  }

  // The colour as the premultiplied pixel it renders to over nothing.
  gl_test::Pixel premultiplied(const Color& color) {
    return {color.r * color.a, color.g * color.a, color.b * color.a, color.a};
  }

  void expectPixel(const gl_test::Pixel& actual, const Color& color, float tolerance = 0.03F) {
    const gl_test::Pixel expected = premultiplied(color);
    TEST_NEAR(actual.r, expected.r, tolerance);
    TEST_NEAR(actual.g, expected.g, tolerance);
    TEST_NEAR(actual.b, expected.b, tolerance);
    TEST_NEAR(actual.a, expected.a, tolerance);
  }

  void hugTopCase(gl_test::Harness& harness, float scale) {
    const Appearance appearance;
    const Rendered bar = draw(harness, appearance, BarOptions{}, scale);
    TEST_CHECK(bar.image.height == static_cast<std::uint32_t>(63.0F * scale));

    // The bar is layer 0 across its 40 px, square. Sampled in the rows above and below the groups' plates.
    expectPixel(bar.at(300.0F, 2.0F), appearance.colors().colLayer0);
    expectPixel(bar.at(0.0F, 0.0F), appearance.colors().colLayer0);
    expectPixel(bar.at(599.0F, 38.0F), appearance.colors().colLayer0);
    // Under it, the strip holds only the two ears of the rounded screen corners, not the middle.
    TEST_NEAR(bar.at(300.0F, 50.0F).a, 0.0F, 0.0F);
    TEST_NEAR(bar.at(300.0F, 41.0F).a, 0.0F, 0.0F);
    expectPixel(bar.at(0.0F, 40.0F), appearance.colors().colLayer0);
    expectPixel(bar.at(599.0F, 40.0F), appearance.colors().colLayer0);
    TEST_NEAR(bar.at(12.0F, 52.0F).a, 0.0F, 0.0F);
    TEST_NEAR(bar.at(587.0F, 52.0F).a, 0.0F, 0.0F);
  }

  void hugBottomCase(gl_test::Harness& harness) {
    const Appearance appearance;
    BarOptions options;
    options.bottom = true;
    const Rendered bar = draw(harness, appearance, options, 1.0F);
    expectPixel(bar.at(300.0F, 25.0F), appearance.colors().colLayer0);
    expectPixel(bar.at(300.0F, 61.0F), appearance.colors().colLayer0);
    TEST_NEAR(bar.at(300.0F, 10.0F).a, 0.0F, 0.0F);
    // The ears sit above the bar, in the strip's top corners, and hug the bar's side: the ear's tip is at the
    // strip's bottom corners.
    expectPixel(bar.at(0.0F, 22.0F), appearance.colors().colLayer0);
    expectPixel(bar.at(599.0F, 22.0F), appearance.colors().colLayer0);
    TEST_NEAR(bar.at(12.0F, 10.0F).a, 0.0F, 0.0F);
    TEST_NEAR(bar.at(0.0F, 0.0F).a, 0.0F, 0.1F);
  }

  void withoutBackgroundCase(gl_test::Harness& harness) {
    const Appearance appearance;
    BarOptions options;
    options.showBackground = false;
    const Rendered bar = draw(harness, appearance, options, 1.0F);
    TEST_NEAR(bar.at(300.0F, 2.0F).a, 0.0F, 0.0F);
    TEST_NEAR(bar.at(0.0F, 40.0F).a, 0.0F, 0.0F);

    // A floating bar without a background still has its outline, but no shadow.
    options.cornerStyle = 1;
    const Rendered floating = draw(harness, appearance, options, 1.0F);
    TEST_NEAR(floating.at(300.0F, 7.0F).a, 0.0F, 0.0F);
    TEST_NEAR(floating.at(300.0F, 48.0F).a, 0.0F, 0.0F);
    TEST_CHECK(floating.at(300.0F, 5.0F).a > 0.1F);
  }

  void floatingCase(gl_test::Harness& harness) {
    const Appearance appearance;
    BarOptions options;
    options.cornerStyle = 1;
    options.floatStyleShadow = false;
    const Rendered bar = draw(harness, appearance, options, 1.0F);
    TEST_CHECK(bar.image.height == 73U);

    // 5 px gap all round, so the bar is 40 px tall inside its 50 px area, and has no ears.
    expectPixel(bar.at(300.0F, 7.0F), appearance.colors().colLayer0);
    TEST_NEAR(bar.at(300.0F, 2.0F).a, 0.0F, 0.0F);
    TEST_NEAR(bar.at(300.0F, 48.0F).a, 0.0F, 0.0F);
    TEST_NEAR(bar.at(2.0F, 7.0F).a, 0.0F, 0.0F);
    TEST_NEAR(bar.at(0.0F, 50.0F).a, 0.0F, 0.0F);
    // Rounded with the window radius (18), so the very corner of the box is empty ...
    TEST_NEAR(bar.at(6.0F, 6.0F).a, 0.0F, 0.0F);
    // ... and outlined with a 1 px border, which is not the fill.
    const gl_test::Pixel border = bar.at(300.0F, 5.0F);
    const gl_test::Pixel fill = bar.at(300.0F, 7.0F);
    TEST_CHECK(
        std::abs(border.r - fill.r)
            + std::abs(border.g - fill.g)
            + std::abs(border.b - fill.b)
            + std::abs(border.a - fill.a)
        > 0.01F
    );
  }

  void shadowCase(gl_test::Harness& harness) {
    const Appearance appearance;
    BarOptions options;
    options.cornerStyle = 1;
    options.floatStyleShadow = true;
    const Rendered shadowed = draw(harness, appearance, options, 1.0F);
    // The bar's bottom edge is at y 45; the shadow falls below it and fades out.
    const float near = shadowed.at(300.0F, 47.0F).a;
    const float far = shadowed.at(300.0F, 60.0F).a;
    TEST_CHECK(near > 0.05F);
    TEST_CHECK(near > far);

    options.floatStyleShadow = false;
    TEST_NEAR(draw(harness, appearance, options, 1.0F).at(300.0F, 47.0F).a, 0.0F, 0.0F);
    // A hugging bar never has one.
    options = BarOptions{};
    TEST_NEAR(draw(harness, appearance, options, 1.0F).at(300.0F, 42.0F).a, 0.0F, 0.0F);
  }

  void slideCase(gl_test::Harness& harness) {
    const Appearance appearance;
    BarOptions options;
    // Auto-hidden: the bar is a screen height above, the ears (which hang under it) stay at the edge.
    const Rendered hidden = draw(harness, appearance, options, 1.0F, ii::bar::metricsFor(options).hiddenOffset);
    TEST_NEAR(hidden.at(300.0F, 20.0F).a, 0.0F, 0.0F);
    TEST_NEAR(hidden.at(300.0F, 2.0F).a, 0.0F, 0.0F);
    expectPixel(hidden.at(0.0F, 0.0F), appearance.colors().colLayer0);
    TEST_NEAR(hidden.at(0.0F, 40.0F).a, 0.0F, 0.0F);

    // Half way, the bar's lower half shows.
    const Rendered half = draw(harness, appearance, options, 1.0F, -20.0F);
    expectPixel(half.at(300.0F, 18.0F), appearance.colors().colLayer0);
    TEST_NEAR(half.at(300.0F, 30.0F).a, 0.0F, 0.0F);
  }

  void slotsCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);
    BarScene scene(appearance);
    auto item = std::make_unique<Node>();
    item->setSize(30.0F, 10.0F);
    scene.slots().middleCenter->addItem(std::move(item));

    // Wide screen: side groups 360 wide; the middle group is its item plus padding, centred on the surface.
    BarOptions options;
    scene.configure(renderer, options, 1920.0F, 1920.0F);
    auto slots = scene.slots();
    TEST_NEAR(slots.middleCenter->width(), 40.0F, 0.01F);
    TEST_NEAR(slots.leftCenter->width(), 360.0F, 0.0F);
    TEST_NEAR(slots.rightCenter->width(), 360.0F, 0.0F);
    TEST_NEAR(scene.centerRowWidth(), 360.0F + 4.0F + 40.0F + 4.0F + 360.0F, 0.01F);
    TEST_NEAR(slots.middleCenter->x() + slots.middleCenter->width() / 2.0F, 960.0F, 0.01F);
    TEST_NEAR(slots.leftCenter->x() + slots.leftCenter->width() + 4.0F, slots.middleCenter->x(), 0.01F);
    // The right group fills the MouseArea that carries it.
    TEST_NEAR(slots.middleCenter->x() + slots.middleCenter->width() + 4.0F, slots.rightCenterArea->x(), 0.01F);
    TEST_CHECK(slots.rightCenter->parent() == slots.rightCenterArea);
    TEST_NEAR(slots.rightCenter->x(), 0.0F, 0.0F);
    TEST_NEAR(slots.rightCenterArea->width(), 360.0F, 0.0F);
    TEST_NEAR(slots.rightCenterArea->height(), 40.0F, 0.0F);
    TEST_NEAR(slots.leftCenter->y(), 0.0F, 0.0F);
    TEST_NEAR(slots.leftCenter->height(), 40.0F, 0.0F);
    // The sides take what is left of the bar.
    TEST_NEAR(slots.left->x(), 0.0F, 0.0F);
    TEST_NEAR(slots.left->width(), slots.leftCenter->x(), 0.01F);
    TEST_NEAR(slots.right->x(), slots.rightCenterArea->x() + 360.0F, 0.01F);
    TEST_CHECK(slots.left->side() == ii::bar::BarSide::Left && slots.right->side() == ii::bar::BarSide::Right);
    TEST_NEAR(slots.right->x() + slots.right->width(), 1920.0F, 0.01F);
    TEST_NEAR(slots.left->height(), 40.0F, 0.0F);

    // Not verbose: narrower side groups.
    options.verbose = false;
    scene.configure(renderer, options, 1920.0F, 1920.0F);
    TEST_NEAR(slots.leftCenter->width(), 140.0F, 0.0F);

    // A narrow output shortens them whatever the setting; the output decides, not the surface.
    options.verbose = true;
    scene.configure(renderer, options, 1920.0F, 1100.0F);
    TEST_NEAR(slots.leftCenter->width(), 280.0F, 0.0F);
    scene.configure(renderer, options, 1920.0F, 900.0F);
    TEST_NEAR(slots.leftCenter->width(), 190.0F, 0.0F);

    // Borderless: the separators take 5 px each way round the middle group, which stays centred.
    options.borderless = true;
    scene.configure(renderer, options, 1920.0F, 1920.0F);
    TEST_NEAR(slots.middleCenter->x() + slots.middleCenter->width() / 2.0F, 960.0F, 0.01F);
    TEST_NEAR(slots.middleCenter->x() - (slots.leftCenter->x() + slots.leftCenter->width()), 9.0F, 0.01F);
    TEST_NEAR(slots.rightCenterArea->x() - (slots.middleCenter->x() + slots.middleCenter->width()), 9.0F, 0.01F);

    // A floating bar is 50 px tall and centres the 40 px groups in it.
    options = BarOptions{};
    options.cornerStyle = 1;
    scene.configure(renderer, options, 1920.0F, 1920.0F);
    TEST_NEAR(slots.leftCenter->y(), 5.0F, 0.0F);
    TEST_NEAR(slots.left->height(), 50.0F, 0.0F);

    // A bottom bar's content sits below the decorator strip.
    options = BarOptions{};
    options.bottom = true;
    scene.configure(renderer, options, 1920.0F, 1920.0F);
    TEST_NEAR(slots.left->parent()->y(), 23.0F, 0.0F);

    options.deadPixelWorkaround = true;
    scene.configure(renderer, options, 1920.0F, 1920.0F);
    TEST_NEAR(slots.left->parent()->y(), 22.0F, 0.0F);

    // Too narrow for the centre row: the sides do not go negative.
    scene.configure(renderer, BarOptions{}, 300.0F, 1920.0F);
    TEST_CHECK(slots.left->width() >= 0.0F && slots.right->width() >= 0.0F);
  }

} // namespace

int main() {
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  hugTopCase(harness, 1.0F);
  hugTopCase(harness, 2.0F);
  hugBottomCase(harness);
  withoutBackgroundCase(harness);
  floatingCase(harness);
  shadowCase(harness);
  slideCase(harness);
  slotsCase(harness);
  return 0;
}
