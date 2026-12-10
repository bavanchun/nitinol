#include "ii/kit/ripple_model.h"
#include "tests/test_check.h"

#include <cmath>

namespace {

  using ii::kit::RippleModel;

  void idleCase() {
    const RippleModel model;
    TEST_CHECK(!model.sample(0.0).visible);
    TEST_CHECK(!model.animating(0.0));
  }

  // A 120 x 50 button pressed at (30, 10) at t = 1000: the disc starts empty at the pointer and grows towards
  // the distance from the button's origin to its far corner, hypot(120, 50) = 130.
  void growthCase() {
    RippleModel model;
    model.press(30.0F, 10.0F, 120.0F, 50.0F, 1000.0);

    const auto start = model.sample(1000.0);
    TEST_CHECK(!start.visible); // radius 0
    TEST_NEAR(start.centerX, 30.0F, 0.0F);
    TEST_NEAR(start.centerY, 10.0F, 0.0F);
    TEST_NEAR(start.opacity, 1.0F, 0.0F);

    const auto early = model.sample(1100.0);
    TEST_CHECK(early.visible);
    // standardDecel is a decelerating curve: well past linear after a twelfth of the time.
    TEST_CHECK(early.radius > 130.0F / 12.0F);
    TEST_CHECK(early.radius < 130.0F);

    const auto mid = model.sample(1600.0);
    TEST_CHECK(mid.radius > early.radius);

    const auto end = model.sample(2200.0);
    TEST_NEAR(end.radius, 130.0F, 1e-3F);
    TEST_NEAR(end.opacity, 1.0F, 0.0F);
    TEST_CHECK(model.sample(9000.0).radius == end.radius);

    TEST_CHECK(model.animating(1500.0));
    TEST_CHECK(!model.animating(2200.0));
  }

  void releaseFadesAfterGrowthCase() {
    RippleModel model;
    model.press(10.0F, 10.0F, 100.0F, 30.0F, 0.0);
    model.release(300.0);

    // Fading takes twice the duration; the disc keeps growing meanwhile.
    const auto fading = model.sample(1500.0);
    TEST_CHECK(fading.visible);
    TEST_CHECK(fading.opacity < 1.0F && fading.opacity > 0.0F);
    TEST_CHECK(model.animating(1500.0));
    const auto grown = model.sample(1200.0);
    TEST_NEAR(grown.radius, std::hypot(100.0F, 30.0F), 1e-3F);

    const auto gone = model.sample(300.0 + 2400.0);
    TEST_NEAR(gone.opacity, 0.0F, 1e-6F);
    TEST_CHECK(!gone.visible);
    TEST_CHECK(!model.animating(300.0 + 2400.0));
  }

  void pressRestartsCase() {
    RippleModel model;
    model.press(10.0F, 10.0F, 100.0F, 30.0F, 0.0);
    model.release(100.0);
    model.press(70.0F, 20.0F, 100.0F, 30.0F, 500.0);
    const auto restarted = model.sample(500.0);
    TEST_NEAR(restarted.centerX, 70.0F, 0.0F);
    TEST_NEAR(restarted.opacity, 1.0F, 0.0F);
    TEST_CHECK(!restarted.visible); // growing from nothing again
    // A stray release without a press, or a second release, changes nothing.
    RippleModel idle;
    idle.release(10.0);
    TEST_CHECK(!idle.sample(20.0).visible);
    model.release(600.0);
    const auto once = model.sample(1000.0);
    model.release(900.0);
    TEST_NEAR(model.sample(1000.0).opacity, once.opacity, 0.0F);
  }

  void customDurationCase() {
    RippleModel model(200.0F);
    model.press(0.0F, 0.0F, 30.0F, 40.0F, 0.0);
    TEST_NEAR(model.sample(200.0).radius, 50.0F, 1e-3F);
    TEST_CHECK(!model.animating(200.0));
  }

} // namespace

int main() {
  idleCase();
  growthCase();
  releaseFadesAfterGrowthCase();
  pressRestartsCase();
  customDurationCase();
  return 0;
}
