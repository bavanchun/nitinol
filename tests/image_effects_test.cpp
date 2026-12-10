#include "render/core/image_effects.h"
#include "tests/test_check.h"

#include <array>
#include <cstdint>
#include <limits>
#include <vector>

namespace {

  using Pixels = std::vector<std::uint8_t>;

  // Four opaque-ish pixels spanning dark to light, with distinct alpha so changes to it would show.
  Pixels sample() {
    return {
        20,  40,  200, 255, //
        200, 30,  30,  128, //
        90,  180, 90,  255, //
        250, 250, 250, 64,
    };
  }

  const Color kTint = rgba(0.8F, 0.4F, 0.2F, 1.0F);

  void fullMixIsDefaultCase() {
    Pixels expected = sample();
    Pixels explicitFull = sample();
    image_effects::colorizeAppIcon(expected.data(), 2, 2, kTint, false);
    image_effects::colorizeAppIcon(explicitFull.data(), 2, 2, kTint, false, 1.0F);
    TEST_CHECK(expected == explicitFull);
    TEST_CHECK(expected != sample());
  }

  void zeroMixLeavesPixelsCase() {
    Pixels pixels = sample();
    image_effects::colorizeAppIcon(pixels.data(), 2, 2, kTint, false, 0.0F);
    TEST_CHECK(pixels == sample());
  }

  void halfMixIsMidpointCase() {
    Pixels full = sample();
    image_effects::colorizeAppIcon(full.data(), 2, 2, kTint, false, 1.0F);
    Pixels half = sample();
    image_effects::colorizeAppIcon(half.data(), 2, 2, kTint, false, 0.5F);
    const Pixels original = sample();
    for (std::size_t i = 0; i < original.size(); ++i) {
      const bool alphaChannel = i % 4U == 3U;
      if (alphaChannel) {
        TEST_CHECK(half[i] == original[i]); // alpha is never touched
        continue;
      }
      const float expected = (static_cast<float>(original[i]) + static_cast<float>(full[i])) * 0.5F;
      TEST_NEAR(static_cast<float>(half[i]), expected, 1.0F);
    }
  }

  void mixIsClampedCase() {
    Pixels over = sample();
    Pixels full = sample();
    image_effects::colorizeAppIcon(over.data(), 2, 2, kTint, false, 7.0F);
    image_effects::colorizeAppIcon(full.data(), 2, 2, kTint, false, 1.0F);
    TEST_CHECK(over == full);
    Pixels nan = sample();
    image_effects::colorizeAppIcon(nan.data(), 2, 2, kTint, false, std::numeric_limits<float>::quiet_NaN());
    TEST_CHECK(nan == full);
    Pixels under = sample();
    image_effects::colorizeAppIcon(under.data(), 2, 2, kTint, false, -3.0F);
    TEST_CHECK(under == sample());
  }

} // namespace

int main() {
  fullMixIsDefaultCase();
  zeroMixLeavesPixelsCase();
  halfMixIsMidpointCase();
  mixIsClampedCase();
  return 0;
}
