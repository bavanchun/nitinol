#pragma once

#include "render/core/renderer.h"
#include "render/scene/text_node.h"

namespace ii::kit {

  // Puts `text` where its line box is centred in a width x height box, the way QML's anchors.centerIn does for a
  // Text item. A TextNode paints from its line box top and has no size of its own, so the renderer's metrics place it.
  inline void centerTextNode(Renderer& renderer, TextNode& text, float width, float height) {
    const TextMetrics metrics = renderer.measureText(text.text(), text.fontSize(), text.font());
    text.setPosition((width - metrics.width) / 2.0F, (height - (metrics.bottom - metrics.top)) / 2.0F - metrics.top);
  }

} // namespace ii::kit
