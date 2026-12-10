#pragma once

#include "render/core/color.h"
#include "render/scene/node.h"
#include "render/scene/rect_node.h"

namespace ii::kit {

  // end-4 RoundCorner.qml: the concave "ear" that sits in the corner of a square, bounded by an arc of the same radius
  // as the square's side (the inside of a rounded screen corner). A TopLeft corner fills the top-left of the square
  // everywhere outside the disc centred on the opposite corner.
  //
  // Drawn as the inverted fill of a full disc-rounded rectangle twice the side long, clipped to the square.
  class RoundCorner : public Node {
  public:
    enum class Corner { TopLeft, TopRight, BottomLeft, BottomRight };

    static constexpr float kDefaultSize = 25.0F;

    explicit RoundCorner(Corner corner = Corner::TopLeft, float size = kDefaultSize, const Color& color = {});

    void setColor(const Color& color);
    void setCorner(Corner corner);
    void setCornerSize(float size);

    [[nodiscard]] Corner corner() const noexcept { return m_corner; }
    [[nodiscard]] float cornerSize() const noexcept { return m_size; }

  private:
    void update();

    Corner m_corner;
    float m_size;
    Color m_color;
    RectNode* m_disc = nullptr;
  };

} // namespace ii::kit
