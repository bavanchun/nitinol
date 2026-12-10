#pragma once

#include "render/animation/animation.h"
#include "render/animation/animation_manager.h"
#include "render/scene/node.h"

#include <functional>
#include <utility>

namespace ii::kit {

  // Qt's `Behavior on x { NumberAnimation }`: a number that glides to each new target. The animation runs on the
  // owner node's AnimationManager and dies with the node; a node without one (or with motion off) jumps. A new
  // target starts from where the value is now.
  class AnimatedFloat {
  public:
    using Apply = std::function<void(float)>;

    AnimatedFloat(Node& owner, float initial, float durationMs, EasingCurve curve, Apply apply)
        : m_owner(owner), m_duration(durationMs), m_curve(std::move(curve)), m_apply(std::move(apply)),
          m_value(initial), m_target(initial) {}
    ~AnimatedFloat() { stop(); }

    AnimatedFloat(const AnimatedFloat&) = delete;
    AnimatedFloat& operator=(const AnimatedFloat&) = delete;

    // Glides to `target`.
    void set(float target) {
      if (target == m_target) {
        return;
      }
      m_target = target;
      stop();
      AnimationManager* manager = m_owner.animationManager();
      if (manager == nullptr || m_value == target) {
        assign(target);
        return;
      }
      m_animation = manager->animate(
          m_value, target, m_duration, m_curve, [this](float value) { assign(value); }, [this] { m_animation = 0; },
          &m_owner
      );
    }

    // Goes to `value` at once, and calls the apply function with it.
    void jump(float value) {
      stop();
      m_target = value;
      assign(value);
    }

    [[nodiscard]] float value() const noexcept { return m_value; }
    [[nodiscard]] float target() const noexcept { return m_target; }
    [[nodiscard]] bool running() const noexcept { return m_animation != 0; }

  private:
    void assign(float value) {
      m_value = value;
      if (m_apply) {
        m_apply(value);
      }
    }

    void stop() {
      if (m_animation != 0) {
        if (AnimationManager* manager = m_owner.animationManager(); manager != nullptr) {
          manager->cancel(m_animation);
        }
        m_animation = 0;
      }
    }

    Node& m_owner;
    float m_duration;
    EasingCurve m_curve;
    Apply m_apply;
    float m_value;
    float m_target;
    AnimationManager::Id m_animation = 0;
  };

} // namespace ii::kit
