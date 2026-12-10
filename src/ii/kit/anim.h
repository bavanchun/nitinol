#pragma once

#include "render/animation/animation.h"
#include "render/animation/animation_manager.h"
#include "render/core/color.h"
#include "ii/kit/appearance.h"

#include <array>
#include <cstddef>
#include <functional>
#include <span>
#include <utility>

namespace ii::kit {

  // An end-4 bezier curve (ii/kit/tokens.h) as an easing for the AnimationManager.
  template <std::size_t N> [[nodiscard]] EasingCurve bezier(const std::array<float, N>& points) {
    return EasingCurve::bezierSpline(std::span<const float>(points));
  }

  // Qt's ColorAnimation on the AnimationManager, which only interpolates floats: runs `setter` with colours from
  // `from` to `to` (every channel on its own, see color_utils::lerp). The returned id is for cancel(); the
  // animation is tied to `owner` so it dies with it.
  inline AnimationManager::Id animateColor(
      AnimationManager& manager, const void* owner, const Color& from, const Color& to, float durationMs,
      const EasingCurve& easing, std::function<void(const Color&)> setter
  ) {
    return manager.animate(
        0.0F, 1.0F, durationMs, easing,
        [from, to, setter = std::move(setter)](float t) { setter(color_utils::lerp(from, to, t)); }, {}, owner
    );
  }

} // namespace ii::kit
