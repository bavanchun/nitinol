#pragma once

#include "render/core/render_styles.h"
#include "render/scene/layer_node.h"

class RectNode;

// Parameters of a rectangular drop shadow, in Qt's RectangularShadow terms. Lengths are logical px.
struct BoxShadowStyle {
  Color color{};
  // RectangularShadow.blur: the width over which the shadow edge fades out.
  float blur = 0.0F;
  float offsetX = 0.0F;
  float offsetY = 0.0F;
  // Grows (positive) or shrinks (negative) the shadow rectangle on every side before blurring.
  float spread = 0.0F;
  // Corner radii of the box that casts the shadow; the spread is added to each.
  Radii radius{};

  bool operator==(const BoxShadowStyle&) const = default;
};

// A parameterised shadow for a rectangular box: a rounded rect in the shadow colour, grown by `spread`,
// moved by the offset and gaussian-blurred inside its own LayerNode. Unlike ShadowStyle's nine fixed
// directions, blur, offset, spread and radii are free, as the end-4 bar needs (blur 9, offset (0, 1),
// spread 1).
//
// The layer must be larger than the box so the blur has room to fall off, so the node does not sit on
// the box: setBox() places it at the box's origin minus bleed() and sizes it to the box plus bleed() on
// every side. Put the node under the box's parent, before the box, in the parent's coordinates.
//
// The blur is limited by LayerNode to 40 buffer pixels (radius x scale); larger values are clamped there.
class BoxShadowNode : public LayerNode {
public:
  // Gaussian radius per unit of RectangularShadow.blur. Qt's shadow fades with a standard deviation of
  // about 0.44 x blur (measured 10-90 % widths of 10 px for blur 9 and 23 px for blur 20), and LayerNode's
  // blur uses a standard deviation of radius / 2.
  static constexpr float kBlurToRadius = 0.88F;

  BoxShadowNode();

  void setStyle(const BoxShadowStyle& style);
  const BoxShadowStyle& style() const noexcept { return m_style; }

  // The box casting the shadow, in the coordinates of this node's parent.
  void setBox(float x, float y, float width, float height);

  // Distance the layer extends past the box on every side for `style`.
  [[nodiscard]] static float bleedFor(const BoxShadowStyle& style) noexcept;
  [[nodiscard]] float bleed() const noexcept { return bleedFor(m_style); }

private:
  void relayout();

  BoxShadowStyle m_style;
  RectNode* m_shadow = nullptr;
  float m_boxX = 0.0F;
  float m_boxY = 0.0F;
  float m_boxWidth = 0.0F;
  float m_boxHeight = 0.0F;
};
