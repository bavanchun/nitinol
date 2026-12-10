#pragma once

#include <algorithm>

// CPU mirror of the falloff in ripple_program.cpp's fragment shader, so the gradient can be unit-tested
// without a GL context. Keep the two in sync.
namespace ripple_coverage {

  // Alpha factor in [0, 1] at `distance` px from the centre of a ripple of the given radius: 1 up to
  // solidStop x radius, then linear down to 0 at fadeStop x radius (Qt's RadialGradient between two stops),
  // 0 beyond. A degenerate gradient (fadeStop <= solidStop) is a hard edge at solidStop.
  inline float alphaAt(float distance, float radius, float solidStop, float fadeStop) {
    if (radius <= 0.0F) {
      return 0.0F;
    }
    const float t = distance / radius;
    if (t <= solidStop) {
      return 1.0F;
    }
    if (fadeStop <= solidStop || t >= fadeStop) {
      return 0.0F;
    }
    return std::clamp((fadeStop - t) / (fadeStop - solidStop), 0.0F, 1.0F);
  }

} // namespace ripple_coverage
