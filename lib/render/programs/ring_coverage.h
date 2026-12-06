#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

// CPU mirror of the pie-mode math in ring_program.cpp's fragment shader, kept in one place so the
// geometry can be unit-tested without a GL context. Coordinates are logical px, y down, relative to
// the circle centre. Angles are radians in Qt's PathAngleArc convention: 0 points to 3 o'clock and a
// positive step turns clockwise on screen.
namespace ring_coverage {

  struct Vec2 {
    float x = 0.0F;
    float y = 0.0F;
  };

  inline float distanceToSegment(Vec2 p, Vec2 a, Vec2 b) {
    const float abx = b.x - a.x;
    const float aby = b.y - a.y;
    const float lenSq = abx * abx + aby * aby;
    const float t = lenSq > 0.0F ? std::clamp(((p.x - a.x) * abx + (p.y - a.y) * aby) / lenSq, 0.0F, 1.0F) : 0.0F;
    return std::hypot(p.x - (a.x + abx * t), p.y - (a.y + aby * t));
  }

  // Unsigned distance from p to the filled circular sector with apex at the origin, the given
  // radius, starting at startAngle and spanning sweep radians (>= 0) in the given direction.
  // Zero inside the sector. A sweep of 2*pi or more is the full disc; a sweep of 0 is the single
  // radial segment (QML draws that too: the closing PathLine of an empty arc).
  inline float sectorDistance(Vec2 p, float radius, float startAngle, float sweep, bool clockwise) {
    constexpr float twoPi = 2.0F * std::numbers::pi_v<float>;
    const float rho = std::hypot(p.x, p.y);
    if (sweep >= twoPi) {
      return std::max(0.0F, rho - radius);
    }
    // Angle travelled from the start edge towards p, in [0, 2*pi).
    float theta = std::atan2(p.y, p.x) - startAngle;
    if (!clockwise) {
      theta = -theta;
    }
    theta = std::fmod(theta, twoPi);
    if (theta < 0.0F) {
      theta += twoPi;
    }
    if (theta <= sweep) {
      return std::max(0.0F, rho - radius);
    }
    // Outside the angular span the nearest point is on one of the two straight edges.
    const float endAngle = clockwise ? startAngle + sweep : startAngle - sweep;
    const Vec2 startTip{radius * std::cos(startAngle), radius * std::sin(startAngle)};
    const Vec2 endTip{radius * std::cos(endAngle), radius * std::sin(endAngle)};
    return std::min(distanceToSegment(p, {}, startTip), distanceToSegment(p, {}, endTip));
  }

  // Coverage in [0, 1] of the pie fill at p: the sector dilated by halfStroke (the QML ShapePath
  // strokes its outline with lineWidth and round caps, centred on the path), anti-aliased over
  // +-aa. The sector radius is the stroke path radius, so the painted extent is radius + halfStroke.
  inline float pieFillCoverage(Vec2 p, float radius, float halfStroke, float startAngle, float sweep, bool clockwise, float aa) {
    const float d = sectorDistance(p, radius, startAngle, sweep, clockwise) - halfStroke;
    const float t = std::clamp((d + aa) / (2.0F * aa), 0.0F, 1.0F);
    return 1.0F - t * t * (3.0F - 2.0F * t); // smoothstep, as in the shader
  }

} // namespace ring_coverage
