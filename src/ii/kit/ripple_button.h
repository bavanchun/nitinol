#pragma once

#include "ii/kit/appearance.h"
#include "ii/kit/ripple_model.h"
#include "render/animation/animation_manager.h"
#include "render/scene/input_area.h"
#include "render/scene/layer_node.h"
#include "render/scene/rect_node.h"
#include "render/scene/ripple_node.h"

#include <functional>
#include <memory>

namespace ii::kit {

  // end-4 RippleButton.qml: a button whose background follows hover and toggle state and whose press paints a
  // radial ripple, clipped to the button's rounded shape.
  //
  // Scene: a LayerNode (rounded mask) holding the background and the RippleNode, then the content on top. The
  // button's size is set by its owner (setSize); the content is positioned by its owner too.
  //
  // The colour change follows Behavior on color (200 ms, elementMoveFast); the ripple runs on RippleModel's
  // timeline. Both need an AnimationManager on the scene (Node::setAnimationManager); without one the colour jumps
  // and a press leaves no ripple behind.
  //
  // Left press: `down`, the down action, the ripple. Left release: the release action, then the click handler,
  // and the ripple fades. Right press runs the alt action and middle press the middle-click action; neither
  // starts a ripple. A disabled button is drawn at 0.4 opacity with no background and takes no input.
  class RippleButton : public InputArea {
  public:
    struct Colors {
      Color background;
      Color backgroundHover;
      Color backgroundToggled;
      Color backgroundToggledHover;
      Color ripple;
      Color rippleToggled;

      // The defaults of RippleButton.qml: the layer 1 hover colour (at no alpha, for the idle background) and
      // primary roles.
      [[nodiscard]] static Colors fromAppearance(const Appearance& appearance);
    };

    explicit RippleButton(const Appearance& appearance);
    ~RippleButton() override;

    void setSize(float width, float height) override;

    // Replaces the content shown above the ripple.
    Node* setContent(std::unique_ptr<Node> content);

    void setToggled(bool toggled);
    [[nodiscard]] bool toggled() const noexcept { return m_toggled; }

    void setEnabled(bool enabled);

    void setButtonRadius(float radius);
    void setButtonRadiusPressed(float radius);
    void setRippleDuration(float durationMs);
    void setRippleEnabled(bool enabled) { m_rippleEnabled = enabled; }
    void setColors(const Colors& colors);

    void setOnDown(std::function<void()> action) { m_onDown = std::move(action); }
    void setOnRelease(std::function<void()> action) { m_onRelease = std::move(action); }
    void setOnClicked(std::function<void()> action) { m_onClicked = std::move(action); }
    void setOnAlt(std::function<void()> action) { m_onAlt = std::move(action); }
    void setOnMiddleClick(std::function<void()> action) { m_onMiddle = std::move(action); }

    [[nodiscard]] bool down() const noexcept { return m_down; }
    // The background colour as drawn now, part way through its transition.
    [[nodiscard]] const Color& backgroundColor() const noexcept { return m_displayedColor; }
    [[nodiscard]] float effectiveRadius() const noexcept { return m_down ? m_radiusPressed : m_radius; }
    [[nodiscard]] RippleSample rippleSample() const { return m_model.sample(m_clockMs); }

  private:
    void onPointer(const PointerData& data);
    [[nodiscard]] Color targetColor() const;
    void retargetColor();
    void applyShape();
    void applyRipple();
    void startRipple(float x, float y);
    void fadeRipple();
    void driveRipple(double from, double to);
    void cancelDriver();

    Colors m_colors;
    LayerNode* m_layer = nullptr;
    RectNode* m_background = nullptr;
    RectNode* m_mask = nullptr;
    RippleNode* m_rippleNode = nullptr;
    Node* m_content = nullptr;

    bool m_toggled = false;
    bool m_enabledState = true;
    bool m_down = false;
    bool m_rippleEnabled = true;
    float m_radius;
    float m_radiusPressed;
    float m_rippleDurationMs = RippleModel::kDefaultDurationMs;
    Color m_displayedColor;
    AnimationManager::Id m_colorAnimation = 0;

    RippleModel m_model;
    double m_clockMs = 0.0;
    AnimationManager::Id m_driver = 0;

    std::function<void()> m_onDown;
    std::function<void()> m_onRelease;
    std::function<void()> m_onClicked;
    std::function<void()> m_onAlt;
    std::function<void()> m_onMiddle;
  };

} // namespace ii::kit
