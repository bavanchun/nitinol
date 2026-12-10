#pragma once

#include "render/scene/text_node.h"

#include <string>

namespace ii::kit {

  // end-4 MaterialSymbol.qml: a Material Symbols glyph picked by its ligature name, with the FILL and opsz
  // axes set from the fill and the icon size.
  //
  // The weight is not a parameter. The QML passes `variableAxes` without a `wght` entry, and Qt then paints
  // the font at its own wght of 500 whatever `font.weight` says (measured on Qt 6.12 with Material Symbols
  // Rounded: the ink area of the same glyph is identical for Font.Normal and Font.DemiBold, equals an
  // explicit wght of 500, and has 10 % more ink than an explicit 400 and 12 % less than 600 at 40 px). Asking Pango for
  // the 600 that the QML's `font.weight` formula suggests paints icons visibly heavier than end-4's.
  class MaterialSymbol : public TextNode {
  public:
    static constexpr float kWeight = 500.0F;
    static constexpr const char* kDefaultFamily = "Material Symbols Rounded";

    explicit MaterialSymbol(std::string iconName, float iconSize = 16.0F, float fill = 0.0F);

    // The fill is rounded to one decimal before it reaches the font, as MaterialSymbol.qml's `truncatedFill`
    // does; the renderer snaps axis values further, so animating the fill costs few rasters.
    void setFill(float fill);
    [[nodiscard]] float fill() const noexcept { return m_fill; }

    // Changing the size also changes the `opsz` axis.
    void setIconSize(float iconSize);

  private:
    void applyAxes();

    float m_fill;
  };

} // namespace ii::kit
