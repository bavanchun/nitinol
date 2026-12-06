#include "render/animation/animation.h"
#include "render/animation/animation_manager.h"
#include "render/animation/motion_service.h"
#include "src/ii/kit/tokens.h"
#include "tests/test_check.h"

#include <array>
#include <cmath>
#include <numbers>

namespace {

  namespace curves = ii::tokens::curves;

  // Reference values from an independent Python evaluation of the same splines: for each progress x,
  // the segment whose end x is >= x is chosen, the cubic x(t) - x is solved with numpy.roots
  // (cross-checked against 200-step bisection to 1e-9), and y(t) is evaluated in power-basis form.
  // The control points there are the decimal values; the tokens are floats, hence the tolerance.
  struct Reference {
    float x;
    float y;
  };

  constexpr float kRefTolerance = 1e-5F;

  void checkReferences(const EasingCurve& curve, std::span<const Reference> refs) {
    for (const auto& ref : refs) {
      TEST_NEAR(curve.value(ref.x), ref.y, kRefTolerance);
    }
  }

  void endpointsCase() {
    for (const auto& points : {std::span<const float>(curves::expressiveFastSpatial),
                               std::span<const float>(curves::emphasized), std::span<const float>(curves::standard)}) {
      const auto curve = EasingCurve::bezierSpline(points);
      TEST_CHECK(curve.isBezierSpline());
      TEST_NEAR(curve.value(0.0F), 0.0F, 0.0F);
      TEST_NEAR(curve.value(1.0F), 1.0F, 0.0F);
      // Out-of-range and NaN progress clamp like Qt's BezierEase::value.
      TEST_NEAR(curve.value(-0.5F), 0.0F, 0.0F);
      TEST_NEAR(curve.value(1.5F), 1.0F, 0.0F);
      TEST_NEAR(curve.value(std::nanf("")), 0.0F, 0.0F);
      // Approaching the ends continuously.
      TEST_NEAR(curve.value(1e-6F), 0.0F, 1e-3F);
      TEST_NEAR(curve.value(1.0F - 1e-6F), 1.0F, 1e-3F);
    }
  }

  void referenceValuesCase() {
    constexpr std::array<Reference, 5> fast{{
        {0.1F, 0.396854817F},
        {0.25F, 0.928433249F},
        {0.5F, 1.061086481F},
        {0.75F, 0.996522506F},
        {0.9F, 0.991513087F},
    }};
    checkReferences(EasingCurve::bezierSpline(curves::expressiveFastSpatial), fast);

    constexpr std::array<Reference, 5> defaultSpatial{{
        {0.1F, 0.324395670F},
        {0.25F, 0.785263580F},
        {0.5F, 1.011863718F},
        {0.75F, 1.006597042F},
        {0.9F, 1.001133381F},
    }};
    checkReferences(EasingCurve::bezierSpline(curves::expressiveDefaultSpatial), defaultSpatial);

    constexpr std::array<Reference, 5> emphasized{{
        {0.1F, 0.093479318F},
        {0.25F, 0.772830637F},
        {0.5F, 0.950612440F},
        {0.75F, 0.991400427F},
        {0.9F, 0.998828847F},
    }};
    checkReferences(EasingCurve::bezierSpline(curves::emphasized), emphasized);

    constexpr std::array<Reference, 5> decel{{
        {0.1F, 0.621384396F},
        {0.25F, 0.831529746F},
        {0.5F, 0.950247475F},
        {0.75F, 0.990510957F},
        {0.9F, 0.998666346F},
    }};
    checkReferences(EasingCurve::bezierSpline(curves::emphasizedDecel), decel);

    constexpr std::array<Reference, 5> standard{{
        {0.1F, 0.156250000F},
        {0.25F, 0.607220362F},
        {0.5F, 0.877833605F},
        {0.75F, 0.975480068F},
        {0.9F, 0.996459041F},
    }};
    checkReferences(EasingCurve::bezierSpline(curves::standard), standard);
  }

  void overshootCase() {
    // expressiveFastSpatial has c1y = 1.67: the eased value must go above 1 and come back.
    const auto curve = EasingCurve::bezierSpline(curves::expressiveFastSpatial);
    float peak = 0.0F;
    for (int i = 0; i <= 1000; ++i) {
      peak = std::max(peak, curve.value(static_cast<float>(i) / 1000.0F));
    }
    TEST_CHECK(peak > 1.05F);
    TEST_CHECK(peak < 1.67F);

    // The overshoot survives AnimationManager's interpolation: 0 -> 100 passes above 100.
    TEST_NEAR(100.0F * applyEasing(curve, 0.5F), 106.1086481F, 1e-3F);
  }

  void multiSegmentContinuityCase() {
    const auto curve = EasingCurve::bezierSpline(curves::emphasized);
    TEST_CHECK(curve.segments().size() == 2);
    const auto& first = curve.segments()[0];
    const auto& second = curve.segments()[1];
    // The second segment starts where the first ends.
    TEST_NEAR(second.p0x, first.p3x, 0.0);
    TEST_NEAR(second.p0y, first.p3y, 0.0);

    // Continuous across the joint at x = 1/6, y = 0.4.
    const float joint = static_cast<float>(first.p3x);
    TEST_NEAR(curve.value(joint), 0.4F, 1e-5F);
    TEST_NEAR(curve.value(joint - 1e-4F), 0.4F, 2e-3F);
    TEST_NEAR(curve.value(joint + 1e-4F), 0.4F, 2e-3F);

    // emphasized never overshoots and is monotonic; sample densely and check no jumps.
    float prev = 0.0F;
    for (int i = 1; i <= 2000; ++i) {
      const float v = curve.value(static_cast<float>(i) / 2000.0F);
      TEST_CHECK(v + 1e-6F >= prev);
      TEST_CHECK(v - prev < 0.01F);
      prev = v;
    }
  }

  void nonMonotonicXCase() {
    // c1x = 1.4 and c2x = -0.4 make x(t) fold back: x(t) = x has three roots for some x. The
    // smallest root in [0, 1] is used, so the result is finite, deterministic and within the hull.
    constexpr std::array<float, 6> folded{1.4F, 0.2F, -0.4F, 0.8F, 1.0F, 1.0F};
    const auto curve = EasingCurve::bezierSpline(folded);
    TEST_CHECK(curve.isBezierSpline());
    for (int i = 0; i <= 200; ++i) {
      const float v = curve.value(static_cast<float>(i) / 200.0F);
      TEST_CHECK(std::isfinite(v));
      TEST_CHECK(v >= -1e-6F && v <= 1.0F + 1e-6F);
    }
    // Here x(t) = 6.4t^3 - 9.6t^2 + 4.2t, so x = 0.5 has roots t = 0.193814, 0.5, 0.806186 (numpy.roots).
    // The smallest gives y = 3*0.2*t*(1-t)^2 + 3*0.8*t^2*(1-t) + t^3 = 0.155540505.
    TEST_NEAR(curve.value(0.5F), 0.155540505F, 1e-5F);

    // A monotonic x with control x outside [0, 1] on one side still resolves to a single root.
    constexpr std::array<float, 6> steep{0.0F, 1.0F, 0.0F, 1.0F, 1.0F, 1.0F};
    const auto steepCurve = EasingCurve::bezierSpline(steep);
    float prev = 0.0F;
    for (int i = 1; i <= 100; ++i) {
      const float v = steepCurve.value(static_cast<float>(i) / 100.0F);
      TEST_CHECK(v + 1e-6F >= prev);
      prev = v;
    }
  }

  void invalidSplineCase() {
    // Not a multiple of 6 (emphasizedFirstHalf has 8 values) or not ending at (1, 1): Linear.
    const auto partial = EasingCurve::bezierSpline(curves::emphasizedFirstHalf);
    TEST_CHECK(!partial.isBezierSpline());
    TEST_NEAR(partial.value(0.3F), 0.3F, 0.0F);
    constexpr std::array<float, 6> openEnd{0.2F, 0.0F, 0.0F, 1.0F, 0.9F, 1.0F};
    TEST_CHECK(!EasingCurve::bezierSpline(openEnd).isBezierSpline());
    TEST_CHECK(!EasingCurve::bezierSpline({}).isBezierSpline());
  }

  void namedEasingCase() {
    // Implicit conversion keeps the enum behaviour.
    const EasingCurve cubic = Easing::EaseOutCubic;
    TEST_CHECK(!cubic.isBezierSpline());
    TEST_NEAR(cubic.value(0.5F), applyEasing(Easing::EaseOutCubic, 0.5F), 0.0F);

    constexpr float halfPi = std::numbers::pi_v<float> * 0.5F;
    for (const float t : {0.0F, 0.25F, 0.5F, 0.75F, 1.0F}) {
      TEST_NEAR(applyEasing(Easing::EaseInSine, t), 1.0F - std::cos(t * halfPi), 1e-6F);
      TEST_NEAR(applyEasing(Easing::EaseOutSine, t), std::sin(t * halfPi), 1e-6F);
      TEST_NEAR(applyEasing(Easing::EaseInOutSine, t), 0.5F * (1.0F - std::cos(t * 2.0F * halfPi)), 1e-6F);
    }
    TEST_NEAR(applyEasing(Easing::EaseInSine, 1.0F), 1.0F, 1e-6F);
    TEST_NEAR(applyEasing(Easing::EaseOutSine, 1.0F), 1.0F, 1e-6F);
    TEST_NEAR(applyEasing(Easing::EaseInOutSine, 0.5F), 0.5F, 1e-6F);
  }

  void animationManagerCase() {
    auto& motion = MotionService::instance();
    motion.setSpeed(1.0F);
    motion.setEnabled(true);

    AnimationManager manager;
    float value = -1.0F;
    bool completed = false;
    // A spline passed where an Easing was expected; the animation must land exactly on `to`.
    manager.animate(
        0.0F, 10.0F, 0.0F, EasingCurve::bezierSpline(curves::expressiveFastSpatial), [&value](float v) { value = v; },
        [&completed] { completed = true; }
    );
    TEST_NEAR(value, 10.0F, 0.0F);
    TEST_CHECK(completed);

    // Existing enum call sites still compile and run.
    value = -1.0F;
    manager.animate(0.0F, 4.0F, 0.0F, Easing::EaseOutSine, [&value](float v) { value = v; });
    TEST_NEAR(value, 4.0F, 0.0F);
  }

} // namespace

int main() {
  endpointsCase();
  referenceValuesCase();
  overshootCase();
  multiSegmentContinuityCase();
  nonMonotonicXCase();
  invalidSplineCase();
  namedEasingCase();
  animationManagerCase();
  return 0;
}
