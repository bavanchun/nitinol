#pragma once

#include "ii/kit/appearance.h"
#include "ii/kit/styled_text.h"
#include "render/animation/animation_manager.h"
#include "render/scene/node.h"
#include "render/scene/rect_node.h"

#include <cstdint>
#include <string>
#include <string_view>

class Renderer;

namespace ii::kit {

  // end-4 StyledToolTipContent.qml: the dark bubble of a tooltip. It grows from its bottom edge to the text's
  // size while it fades in (200 ms, elementMoveFast) and shrinks back when hidden. The bubble's own size, the
  // size of the item in the QML, is always that of the text plus padding, so the popup that carries it keeps one
  // size while the bubble animates inside it.
  //
  // Without an AnimationManager on the scene a change of setShown() takes effect at once. layout() sizes the
  // bubble from the renderer's text metrics.
  class TooltipBubble : public Node {
  public:
    static constexpr float kHorizontalPadding = 10.0F;
    static constexpr float kVerticalPadding = 5.0F;

    explicit TooltipBubble(const Appearance& appearance);
    TooltipBubble(Appearance&&) = delete;
    TooltipBubble(const Appearance&&) = delete;

    // The tooltip text, already translated by the caller.
    void setText(std::string_view text);
    // Wraps the text at `width` (none when not positive) and cuts it after `lines` lines with an ellipsis (none
    // when 0), so a long text keeps the bubble within the screen.
    void setMaxText(float width, int lines);
    void setShown(bool shown);
    [[nodiscard]] bool shown() const noexcept { return m_shown; }

    // How far the bubble has grown and faded in, 0 (hidden) to 1.
    [[nodiscard]] float progress() const noexcept { return m_progress; }
    // Size of the text plus padding; valid after layout().
    [[nodiscard]] float implicitWidth() const noexcept { return m_implicitWidth; }
    [[nodiscard]] float implicitHeight() const noexcept { return m_implicitHeight; }
    // The bubble as drawn now, part way through its growth.
    [[nodiscard]] float bubbleWidth() const noexcept { return m_implicitWidth * m_progress; }
    [[nodiscard]] float bubbleHeight() const noexcept { return m_implicitHeight * m_progress; }

    void setAnimationManager(AnimationManager* manager) override;

  protected:
    void doLayout(Renderer& renderer) override;

  private:
    void applyProgress();

    AnimationManager::Id m_animation = 0;
    StyledText* m_text = nullptr;
    RectNode* m_background = nullptr;
    bool m_shown = false;
    bool m_pendingAnimation = false;
    float m_progress = 0.0F;
    float m_implicitWidth = 0.0F;
    float m_implicitHeight = 0.0F;
  };

  // Where a tooltip popup goes: an xdg_popup anchored to an item of its parent surface and growing away from it.
  enum class PopupEdge { Top, Bottom, Left, Right };

  struct TooltipPlacement {
    // The item the tooltip belongs to, in the parent surface's coordinates (the popup's anchor rectangle).
    float anchorX = 0.0F;
    float anchorY = 0.0F;
    float anchorWidth = 0.0F;
    float anchorHeight = 0.0F;
    // Popup size: the bubble plus the margin PopupToolTip.qml keeps around it.
    float width = 0.0F;
    float height = 0.0F;
    PopupEdge anchor = PopupEdge::Top;
    PopupEdge gravity = PopupEdge::Top;
    // Pass to the xdg positioner so the compositor constrains the popup to the output.
    std::uint32_t constraintAdjustment = 0;
    // Where the bubble sits in the popup.
    float bubbleX = 0.0F;
    float bubbleY = 0.0F;
  };

  // PopupToolTip.qml: the popup is anchored at the item's top edge (`edges`, `gravity` = Top) and is the bubble's
  // size plus `horizontalMargin` / `verticalMargin` (the bubble's padding) on each side, with the bubble centred.
  [[nodiscard]] TooltipPlacement placeTooltip(
      float itemX, float itemY, float itemWidth, float itemHeight, float bubbleWidth, float bubbleHeight,
      PopupEdge edge = PopupEdge::Top, float horizontalMargin = TooltipBubble::kHorizontalPadding,
      float verticalMargin = TooltipBubble::kVerticalPadding
  );

} // namespace ii::kit
