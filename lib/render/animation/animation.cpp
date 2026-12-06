#include "render/animation/animation.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {

  constexpr double kBezierEndTolerance = 1e-6;
  constexpr double kSolveTolerance = 1e-12;
  constexpr int kRootScanSteps = 16;
  constexpr int kMaxRefineIterations = 64;

  double cubic(double p0, double p1, double p2, double p3, double t) {
    const double u = 1.0 - t;
    return u * u * u * p0 + 3.0 * u * u * t * p1 + 3.0 * u * t * t * p2 + t * t * t * p3;
  }

  double cubicDerivative(double p0, double p1, double p2, double p3, double t) {
    const double u = 1.0 - t;
    return 3.0 * u * u * (p1 - p0) + 6.0 * u * t * (p2 - p1) + 3.0 * t * t * (p3 - p2);
  }

  // Smallest t in [0, 1] with x(t) == x. The caller guarantees x lies between the segment's end x
  // values, so f(0) <= 0 <= f(1) for f(t) = x(t) - x. A coarse scan finds the first sign change
  // (several exist only when x(t) is not monotonic), then safeguarded Newton refines it.
  double solveTForX(const EasingCurve::Segment& s, double x) {
    const auto f = [&](double t) { return cubic(s.p0x, s.p1x, s.p2x, s.p3x, t) - x; };

    double lo = 0.0;
    double hi = 1.0;
    double fLo = f(lo);
    if (std::abs(fLo) <= kSolveTolerance) {
      return lo;
    }
    for (int i = 1; i <= kRootScanSteps; ++i) {
      const double t = static_cast<double>(i) / kRootScanSteps;
      const double ft = f(t);
      if (std::abs(ft) <= kSolveTolerance) {
        return t;
      }
      if ((fLo < 0.0) != (ft < 0.0)) {
        hi = t;
        break;
      }
      lo = t;
      fLo = ft;
    }
    if (lo >= hi) {
      // No sign change: x is outside this segment's x range. Clamp to the nearer end.
      return std::abs(f(0.0)) <= std::abs(f(1.0)) ? 0.0 : 1.0;
    }

    double t = 0.5 * (lo + hi);
    for (int i = 0; i < kMaxRefineIterations; ++i) {
      const double ft = f(t);
      if (std::abs(ft) <= kSolveTolerance || hi - lo <= kSolveTolerance) {
        break;
      }
      if ((ft < 0.0) == (fLo < 0.0)) {
        lo = t;
        fLo = ft;
      } else {
        hi = t;
      }
      const double d = cubicDerivative(s.p0x, s.p1x, s.p2x, s.p3x, t);
      double next = d != 0.0 ? t - ft / d : 0.5 * (lo + hi);
      if (!(next > lo && next < hi)) {
        next = 0.5 * (lo + hi);
      }
      t = next;
    }
    return t;
  }

} // namespace

float applyEasing(Easing easing, float t) {
  t = std::clamp(t, 0.0F, 1.0F);

  switch (easing) {
  case Easing::Linear:
    return t;

  case Easing::EaseInQuad:
    return t * t;

  case Easing::EaseOutQuad:
    return t * (2.0F - t);

  case Easing::EaseInOutQuad:
    if (t < 0.5F) {
      return 2.0F * t * t;
    }
    return -1.0F + (4.0F - 2.0F * t) * t;

  case Easing::EaseOutCubic: {
    const float f = t - 1.0F;
    return f * f * f + 1.0F;
  }

  case Easing::EaseInOutCubic: {
    if (t < 0.5F) {
      return 4.0F * t * t * t;
    }

    const float f = 2.0F * t - 2.0F;
    return 0.5F * f * f * f + 1.0F;
  }

  case Easing::EaseOutBack: {
    constexpr float c1 = 1.70158F;
    constexpr float c3 = c1 + 1.0F;
    const float f = t - 1.0F;
    return 1.0F + c3 * f * f * f + c1 * f * f;
  }

  // Penner's sine easings, as used by Qt's Easing.InSine / OutSine / InOutSine.
  case Easing::EaseInSine:
    return 1.0F - std::cos(t * std::numbers::pi_v<float> * 0.5F);

  case Easing::EaseOutSine:
    return std::sin(t * std::numbers::pi_v<float> * 0.5F);

  case Easing::EaseInOutSine:
    return -0.5F * (std::cos(std::numbers::pi_v<float> * t) - 1.0F);
  }

  return t;
}

EasingCurve EasingCurve::bezierSpline(std::span<const float> points) {
  EasingCurve curve;
  if (points.empty() || points.size() % 6 != 0) {
    return curve;
  }
  const auto last = points.size() - 1;
  if (std::abs(points[last - 1] - 1.0F) > kBezierEndTolerance || std::abs(points[last] - 1.0F) > kBezierEndTolerance) {
    return curve;
  }

  double startX = 0.0;
  double startY = 0.0;
  curve.m_segments.reserve(points.size() / 6);
  for (std::size_t i = 0; i < points.size(); i += 6) {
    const Segment segment{
        .p0x = startX,
        .p0y = startY,
        .p1x = points[i],
        .p1y = points[i + 1],
        .p2x = points[i + 2],
        .p2y = points[i + 3],
        .p3x = points[i + 4],
        .p3y = points[i + 5],
    };
    curve.m_segments.push_back(segment);
    startX = segment.p3x;
    startY = segment.p3y;
  }
  return curve;
}

float EasingCurve::value(float t) const {
  if (m_segments.empty()) {
    return applyEasing(m_easing, t);
  }
  // Same order of checks as Qt's BezierEase::value (NaN maps to 0).
  if (!(t > 0.0F)) {
    return 0.0F;
  }
  if (!(t < 1.0F)) {
    return 1.0F;
  }

  const double x = t;
  const Segment* segment = m_segments.data();
  for (const auto& candidate : m_segments) {
    if (x <= candidate.p3x) {
      segment = &candidate;
      break;
    }
  }
  const double u = solveTForX(*segment, x);
  return static_cast<float>(cubic(segment->p0y, segment->p1y, segment->p2y, segment->p3y, u));
}

float applyEasing(const EasingCurve& easing, float t) { return easing.value(t); }
