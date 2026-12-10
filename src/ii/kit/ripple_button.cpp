#include "ii/kit/ripple_button.h"

#include "cursor-shape-v1-client-protocol.h"
#include "ii/kit/anim.h"
#include "ii/kit/tokens.h"

#include <linux/input-event-codes.h>
#include <utility>

namespace ii::kit {

  namespace {
    constexpr float kDisabledOpacity = 0.4F;
    constexpr float kBackgroundFadeMs = static_cast<float>(tokens::anim::elementMoveFast::duration_ms);
  } // namespace

  RippleButton::Colors RippleButton::Colors::fromAppearance(const Appearance& appearance) {
    const DerivedColors& c = appearance.colors();
    return Colors{
        .background = color_utils::transparentize(c.colLayer1Hover, 1.0F),
        .backgroundHover = c.colLayer1Hover,
        .backgroundToggled = c.colPrimary,
        .backgroundToggledHover = c.colPrimaryHover,
        .ripple = c.colLayer1Active,
        .rippleToggled = c.colPrimaryActive,
    };
  }

  RippleButton::RippleButton(const Appearance& appearance)
      : m_colors(Colors::fromAppearance(appearance)),
        m_radius(static_cast<float>(tokens::rounding::small)),
        m_radiusPressed(m_radius),
        m_displayedColor(m_colors.background) {
    setCursorShape(WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER);
    setAcceptedButtons(buttonMask({BTN_LEFT, BTN_RIGHT, BTN_MIDDLE}));

    auto layer = std::make_unique<LayerNode>();
    auto background = std::make_unique<RectNode>();
    auto ripple = std::make_unique<RippleNode>();
    m_background = static_cast<RectNode*>(layer->addChild(std::move(background)));
    m_rippleNode = static_cast<RippleNode*>(layer->addChild(std::move(ripple)));
    m_rippleNode->setVisible(false);
    m_mask = static_cast<RectNode*>(layer->setMask(std::make_unique<RectNode>()));
    m_layer = static_cast<LayerNode*>(addChild(std::move(layer)));

    setOnEnter([this](const PointerData&) { retargetColor(); });
    setOnLeave([this] { retargetColor(); });
    setOnPress([this](const PointerData& data) { onPointer(data); });
    setOnCancel([this] {
      m_down = false;
      applyShape();
      if (m_rippleEnabled) {
        fadeRipple();
      }
    });
    applyShape();
  }

  RippleButton::~RippleButton() = default;

  void RippleButton::setSize(float width, float height) {
    InputArea::setSize(width, height);
    m_layer->setSize(width, height);
    m_background->setSize(width, height);
    m_rippleNode->setSize(width, height);
    m_mask->setSize(width, height);
  }

  Node* RippleButton::setContent(std::unique_ptr<Node> content) {
    if (m_content != nullptr) {
      removeChild(m_content);
    }
    m_content = content == nullptr ? nullptr : addChild(std::move(content));
    return m_content;
  }

  void RippleButton::setToggled(bool toggled) {
    if (toggled == m_toggled) {
      return;
    }
    m_toggled = toggled;
    retargetColor();
    applyRipple();
  }

  void RippleButton::setEnabled(bool enabled) {
    InputArea::setEnabled(enabled);
    m_enabledState = enabled;
    setOpacity(enabled ? 1.0F : kDisabledOpacity);
    retargetColor();
  }

  void RippleButton::setButtonRadius(float radius) {
    m_radius = radius;
    applyShape();
  }

  void RippleButton::setButtonRadiusPressed(float radius) {
    m_radiusPressed = radius;
    applyShape();
  }

  void RippleButton::setRippleDuration(float durationMs) { m_rippleDurationMs = durationMs; }

  void RippleButton::setColors(const Colors& colors) {
    m_colors = colors;
    retargetColor();
    applyRipple();
  }

  Color RippleButton::targetColor() const {
    const bool hovered = this->hovered();
    const Color& base = m_toggled ? (hovered ? m_colors.backgroundToggledHover : m_colors.backgroundToggled)
                                  : (hovered ? m_colors.backgroundHover : m_colors.background);
    return color_utils::transparentize(base, m_enabledState ? 0.0F : 1.0F);
  }

  void RippleButton::retargetColor() {
    const Color target = targetColor();
    AnimationManager* manager = animationManager();
    if (m_colorAnimation != 0 && manager != nullptr) {
      manager->cancel(m_colorAnimation);
    }
    m_colorAnimation = 0;
    const auto apply = [this](const Color& color) {
      m_displayedColor = color;
      applyShape();
    };
    if (manager == nullptr || m_displayedColor == target) {
      apply(target);
      return;
    }
    m_colorAnimation = animateColor(
        *manager, this, m_displayedColor, target, kBackgroundFadeMs, bezier(tokens::anim::elementMoveFast::curve), apply
    );
  }

  void RippleButton::applyShape() {
    RoundedRectStyle style;
    style.fill = m_displayedColor;
    style.radius = Radii(effectiveRadius());
    m_background->setStyle(style);

    RoundedRectStyle maskStyle;
    maskStyle.fill = rgba(1.0F, 1.0F, 1.0F, 1.0F);
    maskStyle.radius = Radii(effectiveRadius());
    m_mask->setStyle(maskStyle);
  }

  void RippleButton::onPointer(const PointerData& data) {
    if (data.pressed) {
      if (data.button == BTN_RIGHT) {
        auto callback = m_onAlt;
        if (callback) callback();
        return;
      }
      if (data.button == BTN_MIDDLE) {
        auto callback = m_onMiddle;
        if (callback) callback();
        return;
      }
      m_down = true;
      applyShape();
      if (m_rippleEnabled) {
        startRipple(data.localX, data.localY);
      }
      auto onDown = m_onDown;
      if (onDown) onDown();
      return;
    }
    m_down = false;
    applyShape();
    if (data.button != BTN_LEFT) {
      return;
    }
    if (m_rippleEnabled) {
      fadeRipple();
    }
    auto onRelease = m_onRelease;
    auto onClicked = m_onClicked;
    if (onRelease) onRelease();
    if (onClicked) onClicked();
  }

  void RippleButton::applyRipple() {
    const RippleSample sample = m_model.sample(m_clockMs);
    m_rippleNode->setVisible(sample.visible);
    m_rippleNode->setOpacity(sample.opacity);
    m_rippleNode->setStyle(RippleStyle{
        .color = m_toggled ? m_colors.rippleToggled : m_colors.ripple,
        .centerX = sample.centerX,
        .centerY = sample.centerY,
        .radius = sample.radius,
    });
  }

  void RippleButton::cancelDriver() {
    if (m_driver != 0 && animationManager() != nullptr) {
      animationManager()->cancel(m_driver);
    }
    m_driver = 0;
  }

  // The model is a function of time since the press; the animation manager only has to move `m_clockMs` along.
  void RippleButton::driveRipple(double from, double to) {
    AnimationManager* manager = animationManager();
    if (manager == nullptr) {
      m_clockMs = to;
      applyRipple();
      return;
    }
    m_driver = manager->animate(
        static_cast<float>(from), static_cast<float>(to), static_cast<float>(to - from), Easing::Linear,
        [this](float t) {
          m_clockMs = t;
          applyRipple();
        },
        [this] { m_driver = 0; }, this
    );
  }

  void RippleButton::startRipple(float x, float y) {
    cancelDriver();
    m_model = RippleModel(m_rippleDurationMs);
    m_clockMs = 0.0;
    m_model.press(x, y, width(), height(), m_clockMs);
    applyRipple();
    driveRipple(0.0, m_rippleDurationMs);
  }

  void RippleButton::fadeRipple() {
    cancelDriver();
    m_model.release(m_clockMs);
    driveRipple(m_clockMs, m_clockMs + 2.0 * m_rippleDurationMs);
  }

} // namespace ii::kit
