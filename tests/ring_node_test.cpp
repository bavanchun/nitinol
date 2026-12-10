// Headless pixel tests for RingNode's pie mode. Exits 77 (meson: skipped) without a surfaceless GLES context.

#include "render/scene/node.h"
#include "render/scene/ring_node.h"
#include "tests/gl_test_harness.h"
#include "tests/test_check.h"

#include <memory>

namespace {

  using gl_test::Harness;
  using gl_test::Image;
  using gl_test::near;

  const Color kFill = rgba(1.0F, 0.0F, 0.0F, 1.0F);
  const Color kTrack = rgba(0.0F, 0.0F, 1.0F, 1.0F);

  Image renderPie(Harness& h, float progress, float scale) {
    Node root;
    root.setSize(40, 40);
    auto ring = std::make_unique<RingNode>();
    ring->setSize(40, 40);
    RingStyle style;
    style.fill = kFill;
    style.track = kTrack;
    style.thickness = 2.0F;
    style.progress = progress;
    style.pie = true;
    ring->setStyle(style);
    root.addChild(std::move(ring));
    return h.render(root, 40, 40, scale);
  }

  // Qt strokes an empty PathAngleArc as the single radial line of its closing PathLine, so a zero
  // value still paints a thin fill stroke from the centre to 12 o'clock over the track disc.
  void zeroProgressCase(Harness& h, float scale) {
    const Image img = renderPie(h, 0.0F, scale);
    const auto px = [&](float x, float y) {
      return img.at(static_cast<std::uint32_t>(x * scale), static_cast<std::uint32_t>(y * scale));
    };
    // On the stroke: halfway between the centre and the rim, straight up.
    TEST_CHECK(near(px(20.0F, 10.0F).r, 1.0F));
    TEST_CHECK(near(px(20.0F, 10.0F).b, 0.0F));
    // Off the stroke, inside the disc: the track.
    TEST_CHECK(near(px(30.0F, 20.0F).b, 1.0F));
    TEST_CHECK(near(px(30.0F, 20.0F).r, 0.0F));
    TEST_CHECK(near(px(10.0F, 30.0F).b, 1.0F));
    // Outside the disc: nothing.
    TEST_CHECK(px(1.0F, 1.0F).a == 0.0F);
  }

  void halfProgressCase(Harness& h) {
    const Image img = renderPie(h, 0.5F, 1.0F);
    TEST_CHECK(near(img.at(30, 20).r, 1.0F)); // right half filled
    TEST_CHECK(near(img.at(10, 20).b, 1.0F)); // left half is track
  }

  void fullProgressCase(Harness& h) {
    const Image img = renderPie(h, 1.0F, 1.0F);
    TEST_CHECK(near(img.at(30, 20).r, 1.0F));
    TEST_CHECK(near(img.at(10, 20).r, 1.0F));
  }

} // namespace

int main() {
  Harness h;
  if (!h.init()) {
    return 77;
  }
  zeroProgressCase(h, 1.0F);
  zeroProgressCase(h, 2.0F);
  halfProgressCase(h);
  fullProgressCase(h);
  return 0;
}
