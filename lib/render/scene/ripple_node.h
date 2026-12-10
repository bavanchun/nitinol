#pragma once

#include "render/core/render_styles.h"
#include "render/scene/custom_draw_node.h"

// Paints a RippleStyle over its bounds: the radial gradient disc of end-4's RippleButton press effect.
// Clip it to the button's shape by putting it in a LayerNode with a rounded mask.
class RippleNode : public CustomDrawNode {
public:
  void setStyle(const RippleStyle& style) {
    if (m_style == style) {
      return;
    }
    m_style = style;
    markPaintDirty();
  }

  const RippleStyle& style() const noexcept { return m_style; }

  void draw(RenderBackend& backend, const CustomDrawContext& context) const override;

private:
  RippleStyle m_style;
};
