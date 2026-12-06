#include "render/programs/ring_coverage.h"
#include "tests/test_check.h"

#include <numbers>

namespace {

  using ring_coverage::Vec2;
  using ring_coverage::pieFillCoverage;
  using ring_coverage::sectorDistance;

  constexpr float kPi = std::numbers::pi_v<float>;
  constexpr float kUp = -kPi * 0.5F; // QML startAngle -90: 12 o'clock

  // Sector of radius 10 from 12 o'clock, a quarter turn clockwise: it covers the upper-right quadrant.
  void quarterClockwiseCase() {
    constexpr float sweep = kPi * 0.5F;
    TEST_NEAR(sectorDistance({3.0F, -3.0F}, 10.0F, kUp, sweep, true), 0.0F, 1e-5F);
    // Upper-left quadrant is outside: nearest point is the start edge (the vertical radius).
    TEST_NEAR(sectorDistance({-3.0F, -3.0F}, 10.0F, kUp, sweep, true), 3.0F, 1e-5F);
    // Lower-right quadrant: nearest point is the end edge (the horizontal radius).
    TEST_NEAR(sectorDistance({3.0F, 4.0F}, 10.0F, kUp, sweep, true), 4.0F, 1e-5F);
    // Opposite quadrant: nearest point is the apex.
    TEST_NEAR(sectorDistance({-3.0F, 4.0F}, 10.0F, kUp, sweep, true), 5.0F, 1e-5F);
    // Beyond the arc inside the span: radial distance to the arc.
    TEST_NEAR(sectorDistance({0.0F, -13.0F}, 10.0F, kUp, sweep, true), 3.0F, 1e-5F);
    // Past an edge tip: distance to the tip, not to the infinite edge line.
    TEST_NEAR(sectorDistance({0.0F, -13.0F + 0.0F}, 10.0F, kUp, 0.0F, true), 3.0F, 1e-5F);
    TEST_NEAR(sectorDistance({-4.0F, -13.0F}, 10.0F, kUp, sweep, true), 5.0F, 1e-5F);
  }

  // The same span counter-clockwise from 12 o'clock covers the upper-left quadrant.
  void directionCase() {
    constexpr float sweep = kPi * 0.5F;
    TEST_NEAR(sectorDistance({-3.0F, -3.0F}, 10.0F, kUp, sweep, false), 0.0F, 1e-5F);
    TEST_NEAR(sectorDistance({3.0F, -3.0F}, 10.0F, kUp, sweep, false), 3.0F, 1e-5F);
    TEST_NEAR(sectorDistance({-3.0F, 4.0F}, 10.0F, kUp, sweep, false), 4.0F, 1e-5F);
  }

  // A different start angle rotates the sector: from 3 o'clock (0 rad) a quarter turn clockwise
  // covers the lower-right quadrant (y is down).
  void startAngleCase() {
    constexpr float sweep = kPi * 0.5F;
    TEST_NEAR(sectorDistance({3.0F, 3.0F}, 10.0F, 0.0F, sweep, true), 0.0F, 1e-5F);
    TEST_NEAR(sectorDistance({3.0F, -3.0F}, 10.0F, 0.0F, sweep, true), 3.0F, 1e-5F);
  }

  // A reflex sector (3/4 turn) is non-convex: the empty quadrant is outside, the rest inside.
  void reflexCase() {
    constexpr float sweep = kPi * 1.5F;
    TEST_NEAR(sectorDistance({-3.0F, -3.0F}, 10.0F, kUp, sweep, true), 3.0F, 1e-5F); // start edge
    TEST_NEAR(sectorDistance({3.0F, 3.0F}, 10.0F, kUp, sweep, true), 0.0F, 1e-5F);
    TEST_NEAR(sectorDistance({-3.0F, 3.0F}, 10.0F, kUp, sweep, true), 0.0F, 1e-5F);
  }

  void fullAndEmptyCase() {
    TEST_NEAR(sectorDistance({0.0F, 0.0F}, 10.0F, kUp, 2.0F * kPi, true), 0.0F, 1e-5F);
    TEST_NEAR(sectorDistance({-9.0F, 2.0F}, 10.0F, kUp, 2.0F * kPi, true), 0.0F, 1e-5F);
    TEST_NEAR(sectorDistance({0.0F, 14.0F}, 10.0F, kUp, 2.0F * kPi, true), 4.0F, 1e-5F);
    // Zero sweep: the single start radius (the QML closing line of an empty arc).
    TEST_NEAR(sectorDistance({2.0F, -5.0F}, 10.0F, kUp, 0.0F, true), 2.0F, 1e-5F);
    TEST_NEAR(sectorDistance({0.0F, -5.0F}, 10.0F, kUp, 0.0F, true), 0.0F, 1e-5F);
  }

  // Coverage: dilated by half the stroke, anti-aliased across +-aa. Stroke 2px, aa 0.5px.
  void coverageCase() {
    constexpr float sweep = kPi * 0.5F;
    constexpr float halfStroke = 1.0F;
    constexpr float aa = 0.5F;
    // Inside the sector.
    TEST_NEAR(pieFillCoverage({3.0F, -3.0F}, 10.0F, halfStroke, kUp, sweep, true, aa), 1.0F, 1e-5F);
    // On the stroke boundary (distance == halfStroke): half coverage.
    TEST_NEAR(pieFillCoverage({-1.0F, -5.0F}, 10.0F, halfStroke, kUp, sweep, true, aa), 0.5F, 1e-4F);
    // Within the stroke band of the start edge (0.5px outside the edge): fully covered.
    TEST_NEAR(pieFillCoverage({-0.5F, -5.0F}, 10.0F, halfStroke, kUp, sweep, true, aa), 1.0F, 1e-5F);
    // Well outside the dilation.
    TEST_NEAR(pieFillCoverage({-4.0F, -5.0F}, 10.0F, halfStroke, kUp, sweep, true, aa), 0.0F, 1e-5F);
    // Arc end: painted extent is radius + halfStroke = 11.
    TEST_NEAR(pieFillCoverage({0.0F, -10.4F}, 10.0F, halfStroke, kUp, sweep, true, aa), 1.0F, 1e-5F);
    TEST_NEAR(pieFillCoverage({0.0F, -12.0F}, 10.0F, halfStroke, kUp, sweep, true, aa), 0.0F, 1e-5F);
  }

} // namespace

int main() {
  quarterClockwiseCase();
  directionCase();
  startAngleCase();
  reflexCase();
  fullAndEmptyCase();
  coverageCase();
  return 0;
}
