#pragma once

#include "ii/kit/appearance.h"
#include "ii/kit/material_symbol.h"
#include "render/core/color.h"
#include "render/scene/layer_node.h"
#include "render/scene/rect_node.h"
#include "render/scene/text_node.h"

#include <string>

class Renderer;

namespace ii::kit {

  // end-4 ClippedProgressBar.qml: a bar with both ends rounded whose fill is cut away by its own text, like OneUI 7's
  // battery indicator. The track is the highlight colour at half alpha and the fill is a rectangle of the full
  // colour (corner radius 2, "unsharpen") over it; an inner layer clips both to the pill, and an outer layer
  // knocks the text out of the result (mask, inverted).
  //
  // The text is the rounded percentage, 13 px, Medium above two digits and DemiBold below, unless setText() gives
  // another. layout() must run after the text or the size changes, because the renderer's metrics place the text.
  class ClippedProgress : public LayerNode {
  public:
    static constexpr float kDefaultWidth = 30.0F;
    static constexpr float kDefaultHeight = 18.0F;

    explicit ClippedProgress(const Appearance& appearance, bool vertical = false);

    // valueBarWidth / valueBarHeight.
    void setBarSize(float width, float height);

    // Progress as a fraction, clamped to 0..1.
    void setValue(float value);
    [[nodiscard]] float value() const noexcept { return m_value; }

    // Defaults to colOnSecondaryContainer; the track follows at half alpha.
    void setHighlightColor(const Color& color);
    // The pill's corner radius; the QML default of 9999 makes it a full pill.
    void setRadius(float radius);
    // Replaces the percentage.
    void setText(std::string text);

    // A glyph in front of the text, knocked out of the bar with it (BatteryIndicator's bolt). The glyph and the text
    // are centred as one row; the margins are the QML layout margins around the glyph, and a negative one pulls the
    // text closer.
    void setLeadingIcon(std::string name, float iconSize, float fill, float marginLeft, float marginRight);
    void clearLeadingIcon();
    [[nodiscard]] bool hasLeadingIcon() const noexcept { return m_icon != nullptr; }

  protected:
    void doLayout(Renderer& renderer) override;

  private:
    void update();

    bool m_vertical;
    float m_barWidth = kDefaultWidth;
    float m_barHeight = kDefaultHeight;
    float m_value = 0.0F;
    float m_radius = 9999.0F;
    Color m_highlight;
    bool m_customText = false;
    LayerNode* m_pill = nullptr;
    RectNode* m_track = nullptr;
    RectNode* m_fill = nullptr;
    RectNode* m_pillMask = nullptr;
    Node* m_textRoot = nullptr;
    TextNode* m_text = nullptr;
    MaterialSymbol* m_icon = nullptr;
    float m_iconMarginLeft = 0.0F;
    float m_iconMarginRight = 0.0F;
  };

} // namespace ii::kit
