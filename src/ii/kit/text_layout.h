#pragma once

#include "render/core/renderer.h"
#include "render/scene/text_node.h"

#include <cmath>

namespace ii::kit {

  // The box Qt gives a one-line Text item: its advance wide and its font's ascender plus descender tall (no clipping
  // extents), rounded up, with the baseline one ascender below the top. Falls back to the renderer's line extent when
  // the font reports no line metrics.
  struct LineBox {
    float width = 0.0F;
    float height = 0.0F;
    float ascent = 0.0F;
  };

  [[nodiscard]] inline LineBox lineBox(Renderer& renderer, const TextNode& text) {
    const TextMetrics metrics = renderer.measureText(text.text(), text.fontSize(), text.font());
    const TextMetrics font = renderer.measureFont(text.fontSize(), text.font());
    const float line = font.lineAscent + font.lineDescent;
    if (!(line > 0.0F)) {
      return LineBox{.width = metrics.width, .height = metrics.bottom - metrics.top, .ascent = -metrics.top};
    }
    return LineBox{.width = metrics.width, .height = std::ceil(line), .ascent = font.lineAscent};
  }

  // Puts `text` where its line box is centred in a width x height box, the way QML's anchors.centerIn does for a
  // Text item. A TextNode paints from its baseline and has no size of its own, so the line box places it.
  inline void centerTextNode(Renderer& renderer, TextNode& text, float width, float height) {
    const LineBox box = lineBox(renderer, text);
    text.setPosition((width - box.width) / 2.0F, (height - box.height) / 2.0F + box.ascent);
  }

} // namespace ii::kit
