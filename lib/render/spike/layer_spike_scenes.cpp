#include "render/spike/layer_spike_scenes.h"

#include "render/scene/rect_node.h"
#include "render/scene/text_node.h"

#include <utility>

namespace spike {

  namespace {

    std::unique_ptr<RectNode> makeRect(float width, float height, float radius, const Color& fill) {
      auto rect = std::make_unique<RectNode>();
      RoundedRectStyle style;
      style.fill = fill;
      style.radius = Radii(radius);
      rect->setStyle(style);
      rect->setSize(width, height);
      return rect;
    }

  } // namespace

  std::unique_ptr<LayerNode> makeRoundedClip(float width, float height, float radius, std::unique_ptr<Node> content) {
    auto layer = std::make_unique<LayerNode>();
    layer->setSize(width, height);
    layer->addChild(std::move(content));
    layer->setMask(makeRect(width, height, radius, rgba(0.0F, 0.0F, 0.0F, 1.0F)));
    return layer;
  }

  std::unique_ptr<LayerNode>
  makeKnockoutProgress(float width, float height, float radius, float progress, const Color& fill) {
    auto clipped = makeRoundedClip(width, height, radius, makeRect(width * progress, height, 0.0F, fill));
    auto outer = std::make_unique<LayerNode>();
    outer->setSize(width, height);
    outer->addChild(std::move(clipped));
    auto glyph = std::make_unique<TextNode>();
    glyph->setText("H");
    glyph->setFontFamily("sans-serif");
    glyph->setFontSize(height * 0.8F);
    glyph->setPosition(width * 0.2F, height * 0.8F);
    glyph->setColor(rgba(0.0F, 0.0F, 0.0F, 1.0F));
    outer->setMask(std::move(glyph));
    outer->setMaskInverted(true);
    return outer;
  }

} // namespace spike
