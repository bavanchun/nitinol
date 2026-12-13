#include "ii/kit/tooltip.h"

#include "ii/kit/anim.h"
#include "ii/kit/tokens.h"
#include "render/core/renderer.h"
#include "xdg-shell-client-protocol.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace ii::kit {

  TooltipBubble::TooltipBubble(const Appearance& appearance) {
    auto background = std::make_unique<RectNode>();
    RoundedRectStyle style;
    style.fill = appearance.colors().colTooltip;
    style.radius = Radii(static_cast<float>(tokens::rounding::verysmall));
    background->setStyle(style);
    background->setClipChildren(true);

    auto text = std::make_unique<StyledText>(appearance);
    text->setPixelSize(static_cast<float>(tokens::font_px::smaller));
    text->setColor(appearance.colors().colOnTooltip);
    m_text = static_cast<StyledText*>(background->addChild(std::move(text)));
    m_background = static_cast<RectNode*>(addChild(std::move(background)));
    applyProgress();
  }

  void TooltipBubble::setAnimationManager(AnimationManager* manager) {
    const bool attach = animationManager() == nullptr && manager != nullptr;
    Node::setAnimationManager(manager);
    if (attach && m_pendingAnimation && m_shown) {
      m_pendingAnimation = false;
      m_progress = 0.0F;
      m_shown = false;
      setShown(true);
    }
  }

  void TooltipBubble::setText(std::string_view text) {
    if (m_text->setText(text)) {
      markLayoutDirty();
    }
  }

  void TooltipBubble::setMaxText(float width, int lines) {
    m_text->setMaxWidth(std::isfinite(width) && width > 0.0F ? width : 0.0F);
    m_text->setMaxLines(std::max(lines, 0));
    markLayoutDirty();
  }

  void TooltipBubble::setShown(bool shown) {
    if (shown == m_shown) {
      return;
    }
    m_shown = shown;
    AnimationManager* manager = animationManager();
    if (m_animation != 0 && manager != nullptr) {
      manager->cancel(m_animation);
    }
    m_animation = 0;
    const float target = shown ? 1.0F : 0.0F;
    if (manager == nullptr) {
      m_pendingAnimation = shown;
      m_progress = target;
      applyProgress();
      return;
    }
    m_animation = manager->animate(
        m_progress, target, static_cast<float>(tokens::anim::elementMoveFast::duration_ms),
        bezier(tokens::anim::elementMoveFast::curve),
        [this](float progress) {
          m_progress = progress;
          applyProgress();
        },
        [this] { m_animation = 0; }, this
    );
  }

  void TooltipBubble::applyProgress() {
    const float width = m_implicitWidth * m_progress;
    const float height = m_implicitHeight * m_progress;
    m_background->setSize(width, height);
    m_background->setPosition((m_implicitWidth - width) / 2.0F, m_implicitHeight - height);
    m_background->setOpacity(m_progress);
    // The text keeps its size and stays centred in the bubble; the bubble's clip reveals it as it grows.
    const LayoutSize textSize{.width = m_text->width(), .height = m_text->height()};
    m_text->setPosition((width - textSize.width) / 2.0F, (height - textSize.height) / 2.0F);
  }

  void TooltipBubble::doLayout(Renderer& renderer) {
    const LayoutSize text = m_text->measure(renderer, LayoutConstraints::unconstrained());
    m_text->arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = text.width, .height = text.height});
    m_implicitWidth = text.width + 2.0F * kHorizontalPadding;
    m_implicitHeight = text.height + 2.0F * kVerticalPadding;
    setSize(m_implicitWidth, m_implicitHeight);
    applyProgress();
  }

  TooltipPlacement placeTooltip(
      float itemX, float itemY, float itemWidth, float itemHeight, float bubbleWidth, float bubbleHeight,
      PopupEdge edge, float horizontalMargin, float verticalMargin
  ) {
    return TooltipPlacement{
        .anchorX = itemX,
        .anchorY = itemY,
        .anchorWidth = itemWidth,
        .anchorHeight = itemHeight,
        .width = std::ceil(bubbleWidth + 2.0F * horizontalMargin),
        .height = std::ceil(bubbleHeight + 2.0F * verticalMargin),
        .anchor = edge,
        .gravity = edge,
        // Unlike end-4, ask the compositor to keep the tooltip on the output.
        .constraintAdjustment = XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X
            | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y
            | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X
            | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y
            | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_RESIZE_X
            | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_RESIZE_Y,
        .bubbleX = horizontalMargin,
        .bubbleY = verticalMargin,
    };
  }

} // namespace ii::kit
