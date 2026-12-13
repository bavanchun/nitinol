#pragma once

#include "ii/bar/bar_layout.h"
#include "ii/bar/side_area.h"
#include "ii/kit/appearance.h"
#include "ii/kit/bar_group.h"
#include "ii/kit/round_corner.h"
#include "render/scene/box_shadow_node.h"
#include "render/scene/input_area.h"
#include "render/scene/node.h"
#include "render/scene/rect_node.h"

class Renderer;

namespace ii::bar {

  // Where the bar's widgets go: BarContent.qml's left section, its three centre groups and its right section.
  // Every slot is empty until a widget is added to it; the nodes live as long as the scene. configure() arranges the
  // groups and sizes the two sections, then lays the sections' children out, which place themselves in that room.
  // The two sections are BarContent.qml's side MouseAreas (scroll, press, hover) and the right centre group sits in
  // its own MouseArea (press), so a widget added to them is inside the area.
  struct BarSlots {
    SideArea* left = nullptr;
    kit::BarGroup* leftCenter = nullptr;
    kit::BarGroup* middleCenter = nullptr;
    kit::BarGroup* rightCenter = nullptr;
    // rightCenter's parent, laid out on the group's rectangle.
    InputArea* rightCenterArea = nullptr;
    SideArea* right = nullptr;
  };

  // The scene of one bar surface (Bar.qml + BarContent.qml's frame): the background with its shadow, the corner
  // decorators of a hugging bar, and the content area. Everything that slides away when the bar auto-hides lives in
  // one node, so hiding is a single position. Widgets hold the Appearance, so the scene must not outlive it.
  class BarScene : public Node {
  public:
    explicit BarScene(const kit::Appearance& appearance);
    explicit BarScene(kit::Appearance&&) = delete;
    explicit BarScene(const kit::Appearance&&) = delete;

    // Applies `options` and lays the scene out for a surface `surfaceWidth` wide on an output `outputWidth` wide
    // (logical pixels), which decides the shortened form of the centre groups.
    void configure(Renderer& renderer, const BarOptions& options, float surfaceWidth, float outputWidth);

    // Offset of the sliding part from its resting place; BarMetrics::hiddenOffset hides the bar.
    void setSlide(float offset);
    [[nodiscard]] float slide() const noexcept;

    [[nodiscard]] BarSlots slots() const noexcept { return m_slots; }
    // The width of the row the three centre groups form, as laid out by the last configure().
    [[nodiscard]] float centerRowWidth() const noexcept { return m_centerRowWidth; }

  private:
    const kit::Appearance& m_appearance;
    Node* m_slide = nullptr;
    BoxShadowNode* m_shadow = nullptr;
    RectNode* m_background = nullptr;
    kit::RoundCorner* m_leftCorner = nullptr;
    kit::RoundCorner* m_rightCorner = nullptr;
    Node* m_content = nullptr;
    BarSlots m_slots;
    float m_centerRowWidth = 0.0F;
  };

} // namespace ii::bar
