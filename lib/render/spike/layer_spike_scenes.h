#pragma once

// SPIKE (plan phase 0, offscreen-layer go/no-go): minimal scenes that exercise LayerNode the way the
// end-4 bar does. They are test fixtures and reference controls, not shipped UI.

#include "render/core/color.h"
#include "render/scene/layer_node.h"

#include <memory>

namespace spike {

  // end-4 ClippedProgressBar.qml (~83, ~95): a square-ended fill of `progress` (0..1) clipped to a
  // pill of full size by a rounded-rect mask (inner layer), then `knockout` (e.g. a glyph, in the bar's
  // local coordinates) cut out of the result with an inverted mask (outer layer). Nests two layers.
  std::unique_ptr<LayerNode> makeKnockoutProgress(
      float width, float height, float radius, float progress, const Color& fill, std::unique_ptr<Node> knockout
  );

  // Qt `layer.enabled` + OpacityMask with a rounded rectangle: `content` is clipped to a rounded
  // rect of width x height (RippleButton.qml ~144).
  std::unique_ptr<LayerNode> makeRoundedClip(float width, float height, float radius, std::unique_ptr<Node> content);

} // namespace spike
