#pragma once

// Shared by the ii kit pixel tests: a renderer for layout and a few image helpers.

#include "render/animation/motion_service.h"
#include "render/render_target.h"
#include "tests/gl_test_harness.h"

#include <cstdint>

namespace ii_test {

  using gl_test::Harness;
  using gl_test::Image;
  using gl_test::Pixel;

  // AnimationManager steps by wall-clock time, so the tests pick the motion setting instead of waiting: with motion off
  // every animation lands on its end value at once; at a tiny speed an animation that has just started is
  // measurably under way and nowhere near its end. Restores the defaults on destruction.
  class MotionGuard {
  public:
    explicit MotionGuard(bool enabled, float speed = 1.0F) {
      MotionService::instance().setSpeed(speed);
      MotionService::instance().setEnabled(enabled);
    }
    ~MotionGuard() {
      MotionService::instance().setSpeed(1.0F);
      MotionService::instance().setEnabled(true);
    }
    MotionGuard(const MotionGuard&) = delete;
    MotionGuard& operator=(const MotionGuard&) = delete;
  };

  // Measurement renderer at scale 1, on the harness's context.
  inline ScaledRenderer makeRenderer(Harness& harness) { return ScaledRenderer(harness.context, 1.0F); }

  // Sum of the alpha channel over the whole image.
  inline float alphaSum(const Image& image) {
    float sum = 0.0F;
    for (std::uint32_t y = 0; y < image.height; ++y) {
      for (std::uint32_t x = 0; x < image.width; ++x) {
        sum += image.at(x, y).a;
      }
    }
    return sum;
  }

} // namespace ii_test
