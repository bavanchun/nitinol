#pragma once

#include "render/core/color.h"

#include <cstdint>
#include <vector>

// CPU pixel effects applied to decoded RGBA8 (non-premultiplied) images. Pure functions of their inputs, so the
// async texture cache can run them on its decode workers.
namespace image_effects {

  // Three-pass box blur approximating a Gaussian of the given radius in pixels.
  void blur(std::vector<std::uint8_t>& rgba, int width, int height, int radius);

  // App-icon colorization: desaturate, stretch contrast, and tint. `lightTheme` selects the display-level floor.
  // `mix` in [0, 1] blends the result with the original colours (Qt Colorizer's `colorization`): 1 is the full
  // effect, 0 leaves the pixels unchanged. Alpha is never touched.
  void colorizeAppIcon(
      std::uint8_t* rgba, int width, int height, const Color& tint, bool lightTheme, float mix = 1.0F
  ) noexcept;

  // Symbolic icon recolor: alpha-mask icons keep their alpha; opaque monochrome rasters turn luminance into alpha.
  void symbolicMask(std::vector<std::uint8_t>& rgba, const Color& color) noexcept;

} // namespace image_effects
