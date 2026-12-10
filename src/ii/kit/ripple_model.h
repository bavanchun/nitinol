#pragma once

#include "render/animation/animation.h"

namespace ii::kit {

  // What a RippleNode should paint at one instant: a disc of `radius` centred on (centerX, centerY), in the
  // button's coordinates, with the given opacity. Nothing is drawn while `visible` is false.
  struct RippleSample {
    bool visible = false;
    float centerX = 0.0F;
    float centerY = 0.0F;
    float radius = 0.0F;
    float opacity = 0.0F;
  };

  // The timeline of end-4 RippleButton.qml's press ripple, as a pure function of time so it can be tested
  // without a clock or a scene.
  //
  // - press(): the ripple restarts at the pointer; it grows from nothing over `durationMs` with the
  //   standardDecel curve to the distance from the button's origin to its far corner (QML measures from
  //   (0, 0), not from the pointer), at full opacity.
  // - release() (or a cancelled press): the opacity fades to nothing over twice the duration with the same
  //   curve while the disc keeps growing.
  class RippleModel {
  public:
    static constexpr float kDefaultDurationMs = 1200.0F;

    explicit RippleModel(float durationMs = kDefaultDurationMs);

    // Times are milliseconds on any monotonic clock, as long as the same one is used throughout.
    void press(float x, float y, float width, float height, double nowMs);
    void release(double nowMs);

    [[nodiscard]] RippleSample sample(double nowMs) const;
    // True while a frame would still differ from the previous one: the disc is growing or fading.
    [[nodiscard]] bool animating(double nowMs) const;

  private:
    enum class Phase { Idle, Held, Fading };

    float m_durationMs;
    EasingCurve m_curve;
    Phase m_phase = Phase::Idle;
    float m_x = 0.0F;
    float m_y = 0.0F;
    float m_maxRadius = 0.0F;
    double m_pressedAt = 0.0;
    double m_releasedAt = 0.0;
  };

} // namespace ii::kit
