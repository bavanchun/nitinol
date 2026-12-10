#include "ii/kit/ripple_model.h"

#include "ii/kit/tokens.h"

#include <algorithm>
#include <cmath>

namespace ii::kit {

  namespace {

    float progress(double nowMs, double startMs, float durationMs) noexcept {
      if (durationMs <= 0.0F) {
        return 1.0F;
      }
      return static_cast<float>(std::clamp((nowMs - startMs) / static_cast<double>(durationMs), 0.0, 1.0));
    }

  } // namespace

  RippleModel::RippleModel(float durationMs)
      : m_durationMs(durationMs), m_curve(EasingCurve::bezierSpline(tokens::curves::standardDecel)) {}

  void RippleModel::press(float x, float y, float width, float height, double nowMs) {
    m_phase = Phase::Held;
    m_x = x;
    m_y = y;
    m_maxRadius = std::hypot(std::max(width, 0.0F), std::max(height, 0.0F));
    m_pressedAt = nowMs;
  }

  void RippleModel::release(double nowMs) {
    if (m_phase != Phase::Held) {
      return;
    }
    m_phase = Phase::Fading;
    m_releasedAt = nowMs;
  }

  RippleSample RippleModel::sample(double nowMs) const {
    if (m_phase == Phase::Idle) {
      return {};
    }
    const float radius = m_maxRadius * m_curve.value(progress(nowMs, m_pressedAt, m_durationMs));
    float opacity = 1.0F;
    if (m_phase == Phase::Fading) {
      opacity = 1.0F - m_curve.value(progress(nowMs, m_releasedAt, m_durationMs * 2.0F));
    }
    return {
        .visible = radius > 0.0F && opacity > 0.0F, .centerX = m_x, .centerY = m_y, .radius = radius, .opacity = opacity
    };
  }

  bool RippleModel::animating(double nowMs) const {
    switch (m_phase) {
    case Phase::Idle:
      return false;
    case Phase::Held:
      return nowMs - m_pressedAt < static_cast<double>(m_durationMs);
    case Phase::Fading:
      return nowMs - m_releasedAt < static_cast<double>(m_durationMs) * 2.0;
    }
    return false;
  }

} // namespace ii::kit
