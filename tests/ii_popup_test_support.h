#pragma once

// Shared by the bar popup tests: lays a popup's content out and renders it, and sums ink over a box of the image.

#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ii_popup_test {

  // Sum of alpha over [x0, x1) x [y0, y1), clipped to the image.
  inline float alphaIn(const gl_test::Image& image, float x0, float y0, float x1, float y1) {
    const auto left = static_cast<std::uint32_t>(std::max(0.0F, std::floor(x0)));
    const auto top = static_cast<std::uint32_t>(std::max(0.0F, std::floor(y0)));
    const auto right = std::min(image.width, static_cast<std::uint32_t>(std::max(0.0F, std::ceil(x1))));
    const auto bottom = std::min(image.height, static_cast<std::uint32_t>(std::max(0.0F, std::ceil(y1))));
    float sum = 0.0F;
    for (std::uint32_t y = top; y < bottom; ++y) {
      for (std::uint32_t x = left; x < right; ++x) {
        sum += image.at(x, y).a;
      }
    }
    return sum;
  }

  // Sum of alpha over a node's box, in the coordinates of the rendered root.
  inline float alphaOver(const gl_test::Image& image, const Node& node) {
    float x = 0.0F;
    float y = 0.0F;
    Node::absolutePosition(&node, x, y);
    return alphaIn(image, x, y, x + node.width(), y + node.height());
  }

  // Lays `content` out with a scale-1 renderer and renders it at its own size.
  inline gl_test::Image layoutAndRender(gl_test::Harness& harness, Node& content) {
    auto renderer = ii_test::makeRenderer(harness);
    content.layout(renderer);
    return harness.render(content, std::max(1.0F, content.width()), std::max(1.0F, content.height()), 1.0F);
  }

} // namespace ii_popup_test
