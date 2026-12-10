#pragma once

#include "ii/kit/appearance.h"
#include "render/scene/node.h"
#include "render/scene/rect_node.h"
#include "ui/controls/flex.h"

#include <memory>
#include <vector>

namespace ii::kit {

  // end-4 BarGroup.qml: the rounded layer 1 plate behind a run of bar widgets. The items sit in a row (a column when
  // vertical) with 4 px (12 px) between them and `padding` around them, centred across the bar; the plate is
  // inset 4 px from the bar's edges and has radius `small`. A borderless bar draws no plate.
  //
  // Measured size: the items plus padding along the bar, the bar's thickness (40 px, or 46 px when vertical)
  // across it.
  class BarGroup : public Node {
  public:
    static constexpr float kDefaultPadding = 5.0F;
    static constexpr float kPlateInset = 4.0F;
    static constexpr float kItemSpacing = 4.0F;
    static constexpr float kVerticalItemSpacing = 12.0F;

    explicit BarGroup(const Appearance& appearance, bool vertical = false, bool borderless = false);
    BarGroup(Appearance&&, bool = false, bool = false) = delete;
    BarGroup(const Appearance&&, bool = false, bool = false) = delete;

    // Appends an item to the run.
    Node* addItem(std::unique_ptr<Node> item);

    // The items added so far, in order.
    [[nodiscard]] const std::vector<std::unique_ptr<Node>>& items() const { return m_items->children(); }

    void setBorderless(bool borderless);
    void setPadding(float padding);
    [[nodiscard]] bool vertical() const noexcept { return m_vertical; }

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doArrange(Renderer& renderer, const LayoutRect& rect) override;

  private:
    void updatePlate();

    const Appearance& m_appearance;
    bool m_vertical;
    bool m_borderless;
    float m_padding = kDefaultPadding;
    RectNode* m_plate = nullptr;
    Flex* m_items = nullptr;
  };

} // namespace ii::kit
