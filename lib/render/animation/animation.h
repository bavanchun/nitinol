#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

enum class Easing : std::uint8_t {
  Linear,
  EaseInQuad,
  EaseOutQuad,
  EaseInOutQuad,
  EaseOutCubic,
  EaseInOutCubic,
  EaseOutBack,
  EaseInSine,
  EaseOutSine,
  EaseInOutSine,
};

float applyEasing(Easing easing, float t);

// An easing that is either one of the named Easing functions or a cubic-bezier spline in Qt's
// Easing.BezierSpline layout. Implicitly constructible from Easing, so every call site that passes
// an Easing value keeps compiling.
class EasingCurve {
public:
  // One cubic segment: start point p0, control points p1 and p2, end point p3.
  struct Segment {
    double p0x = 0.0;
    double p0y = 0.0;
    double p1x = 0.0;
    double p1y = 0.0;
    double p2x = 0.0;
    double p2y = 0.0;
    double p3x = 0.0;
    double p3y = 0.0;

    bool operator==(const Segment&) const = default;
  };

  EasingCurve(Easing easing = Easing::Linear) noexcept : m_easing(easing) {} // NOLINT(google-explicit-constructor)

  // Builds a spline from Qt's flat BezierSpline list: groups of (c1x, c1y, c2x, c2y, endx, endy),
  // the first segment starting at (0, 0). A list whose size is not a non-zero multiple of 6, or
  // whose last end point is not (1, 1), is rejected and yields Linear (Qt's BezierEase likewise
  // treats a spline that does not end at (1, 1) as invalid and returns the progress unchanged).
  //
  // Evaluation follows Qt's BezierEase::value: progress <= 0 gives 0 and >= 1 gives 1; otherwise the
  // first segment whose end x is >= progress is chosen, x(t) = progress is solved for t in [0, 1],
  // and y(t) is returned. Qt solves the cubic in closed form with fast approximations; this solves
  // it numerically to ~1e-12, i.e. it returns the exact root Qt approximates. For a segment whose x
  // is not monotonic (control x outside the segment's x range) the smallest root in [0, 1] is used.
  static EasingCurve bezierSpline(std::span<const float> points);

  [[nodiscard]] bool isBezierSpline() const noexcept { return !m_segments.empty(); }
  [[nodiscard]] Easing easing() const noexcept { return m_easing; }
  [[nodiscard]] const std::vector<Segment>& segments() const noexcept { return m_segments; }

  // Eased value for progress t (clamped to [0, 1]). Spline values may leave [0, 1] (overshoot).
  [[nodiscard]] float value(float t) const;

  bool operator==(const EasingCurve&) const = default;

private:
  Easing m_easing = Easing::Linear;
  std::vector<Segment> m_segments;
};

float applyEasing(const EasingCurve& easing, float t);

struct Animation {
  float startValue = 0.0F;
  float endValue = 0.0F;
  float durationMs = 0.0F;
  float elapsedMs = 0.0F;
  std::chrono::steady_clock::time_point startedAt;
  EasingCurve easing = Easing::EaseOutQuad;
  std::function<void(float)> setter;
  std::function<void()> onComplete;
  bool finished = false;
};
