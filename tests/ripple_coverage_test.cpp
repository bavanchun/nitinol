#include "render/programs/ripple_coverage.h"
#include "tests/test_check.h"

namespace {

  using ripple_coverage::alphaAt;

  // end-4 RippleButton: solid out to 0.3 of the radius, transparent from 0.5.
  void defaultStopsCase() {
    constexpr float radius = 100.0F;
    TEST_NEAR(alphaAt(0.0F, radius, 0.3F, 0.5F), 1.0F, 1e-6F);
    TEST_NEAR(alphaAt(30.0F, radius, 0.3F, 0.5F), 1.0F, 1e-6F);
    TEST_NEAR(alphaAt(40.0F, radius, 0.3F, 0.5F), 0.5F, 1e-5F);
    TEST_NEAR(alphaAt(35.0F, radius, 0.3F, 0.5F), 0.75F, 1e-5F);
    TEST_NEAR(alphaAt(50.0F, radius, 0.3F, 0.5F), 0.0F, 1e-6F);
    TEST_NEAR(alphaAt(500.0F, radius, 0.3F, 0.5F), 0.0F, 1e-6F);
  }

  void degenerateCase() {
    // No radius: nothing to paint.
    TEST_NEAR(alphaAt(0.0F, 0.0F, 0.3F, 0.5F), 0.0F, 1e-6F);
    // Fade stop at or below the solid stop is a hard edge.
    TEST_NEAR(alphaAt(29.0F, 100.0F, 0.3F, 0.3F), 1.0F, 1e-6F);
    TEST_NEAR(alphaAt(31.0F, 100.0F, 0.3F, 0.3F), 0.0F, 1e-6F);
    TEST_NEAR(alphaAt(31.0F, 100.0F, 0.3F, 0.1F), 0.0F, 1e-6F);
  }

} // namespace

int main() {
  defaultStopsCase();
  degenerateCase();
  return 0;
}
