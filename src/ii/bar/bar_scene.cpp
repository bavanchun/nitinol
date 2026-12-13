#include "ii/bar/bar_scene.h"

#include "ii/kit/tokens.h"
#include "render/core/renderer.h"

#include <algorithm>
#include <memory>

namespace ii::bar {

  namespace {

    // BarContent.qml's Row spacing between the centre groups.
    constexpr float kCenterSpacing = 4.0F;
    // VerticalBarSeparator.qml's implicitWidth.
    constexpr float kSeparatorWidth = 1.0F;

    constexpr Color kTransparent{0.0F, 0.0F, 0.0F, 0.0F};

  } // namespace

  BarScene::BarScene(const kit::Appearance& appearance) : m_appearance(appearance) {
    m_slide = addChild(std::make_unique<Node>());
    m_shadow = static_cast<BoxShadowNode*>(m_slide->addChild(std::make_unique<BoxShadowNode>()));
    m_background = static_cast<RectNode*>(m_slide->addChild(std::make_unique<RectNode>()));
    m_leftCorner = static_cast<kit::RoundCorner*>(m_slide->addChild(std::make_unique<kit::RoundCorner>()));
    m_rightCorner = static_cast<kit::RoundCorner*>(m_slide->addChild(std::make_unique<kit::RoundCorner>()));
    m_content = m_slide->addChild(std::make_unique<Node>());

    m_slots.left = static_cast<SideArea*>(m_content->addChild(std::make_unique<SideArea>(appearance, BarSide::Left)));
    m_slots.leftCenter = static_cast<kit::BarGroup*>(m_content->addChild(std::make_unique<kit::BarGroup>(appearance)));
    m_slots.middleCenter =
        static_cast<kit::BarGroup*>(m_content->addChild(std::make_unique<kit::BarGroup>(appearance)));
    m_slots.rightCenterArea = static_cast<InputArea*>(m_content->addChild(std::make_unique<InputArea>()));
    m_slots.rightCenter =
        static_cast<kit::BarGroup*>(m_slots.rightCenterArea->addChild(std::make_unique<kit::BarGroup>(appearance)));
    m_slots.right = static_cast<SideArea*>(m_content->addChild(std::make_unique<SideArea>(appearance, BarSide::Right)));
  }

  void BarScene::setSlide(float offset) { m_slide->setPosition(0.0F, offset); }

  float BarScene::slide() const noexcept { return m_slide->y(); }

  void BarScene::configure(Renderer& renderer, const BarOptions& options, float surfaceWidth, float outputWidth) {
    const BarMetrics metrics = metricsFor(options);
    const auto& colors = m_appearance.colors();
    const auto rounding = static_cast<float>(tokens::rounding::screenRounding);

    setSize(surfaceWidth, metrics.surfaceHeight);
    m_slide->setSize(surfaceWidth, metrics.surfaceHeight);

    // The background: the content area, inset by the gap on a floating bar, which also rounds it, outlines it and
    // casts a shadow.
    const float inset = metrics.backgroundInset;
    const float bgX = inset;
    const float bgY = metrics.contentY + inset;
    const float bgWidth = surfaceWidth - 2.0F * inset;
    const float bgHeight = metrics.barHeight - 2.0F * inset;
    const float bgRadius = options.floating() ? static_cast<float>(tokens::rounding::windowRounding) : 0.0F;

    RoundedRectStyle background;
    background.fill = options.showBackground ? colors.colLayer0 : kTransparent;
    background.radius = Radii(bgRadius);
    if (options.floating()) {
      background.border = colors.colLayer0Border;
      background.borderWidth = 1.0F;
    }
    m_background->setStyle(background);
    m_background->setPosition(bgX, bgY);
    m_background->setSize(bgWidth, bgHeight);

    // StyledRectangularShadow.qml.
    const bool shadow = options.showBackground && options.floating() && options.floatStyleShadow;
    m_shadow->setVisible(shadow);
    m_shadow->setStyle(
        BoxShadowStyle{
            .color = colors.colShadow,
            .blur = 0.9F * tokens::sizes::elevationMargin,
            .offsetX = 0.0F,
            .offsetY = 1.0F,
            .spread = 1.0F,
            .radius = Radii(bgRadius),
        }
    );
    m_shadow->setBox(bgX, bgY, bgWidth, bgHeight);

    // The ears a hugging bar leaves in the screen's corners, on the side facing the screen.
    const bool decorators = options.showBackground && options.hugging();
    m_leftCorner->setVisible(decorators);
    m_rightCorner->setVisible(decorators);
    m_leftCorner->setCornerSize(rounding);
    m_rightCorner->setCornerSize(rounding);
    m_leftCorner->setColor(colors.colLayer0);
    m_rightCorner->setColor(colors.colLayer0);
    m_leftCorner->setCorner(options.bottom ? kit::RoundCorner::Corner::BottomLeft : kit::RoundCorner::Corner::TopLeft);
    m_rightCorner->setCorner(
        options.bottom ? kit::RoundCorner::Corner::BottomRight : kit::RoundCorner::Corner::TopRight
    );
    m_leftCorner->setPosition(0.0F, metrics.decoratorY);
    m_rightCorner->setPosition(surfaceWidth - rounding - (options.deadPixelWorkaround ? 1.0F : 0.0F), metrics.decoratorY);

    // The content area, and the centre row in it: the two side groups at a fixed width around the middle group,
    // centred. The separators of a borderless bar take room in the row but, as in end-4 (a Rectangle with no height
    // in a Row), draw nothing.
    m_content->setPosition(0.0F, metrics.contentY);
    m_content->setSize(surfaceWidth, metrics.barHeight);

    const float sideWidth = centerSideModuleWidth(shortenedFormFor(outputWidth), options.verbose);
    m_slots.leftCenter->setBorderless(options.borderless);
    m_slots.middleCenter->setBorderless(options.borderless);
    m_slots.rightCenter->setBorderless(options.borderless);
    const float middleWidth = m_slots.middleCenter->measure(renderer, LayoutConstraints::unconstrained()).width;

    const float separators = options.borderless ? 2.0F * (kSeparatorWidth + kCenterSpacing) : 0.0F;
    m_centerRowWidth = 2.0F * sideWidth + middleWidth + 2.0F * kCenterSpacing + separators;
    const float rowX = (surfaceWidth - m_centerRowWidth) / 2.0F;
    const float groupY = (metrics.barHeight - tokens::sizes::baseBarHeight) / 2.0F;
    const float step = options.borderless ? kSeparatorWidth + kCenterSpacing : 0.0F;

    float x = rowX;
    m_slots.leftCenter->arrange(
        renderer, LayoutRect{.x = x, .y = groupY, .width = sideWidth, .height = tokens::sizes::baseBarHeight}
    );
    x += sideWidth + kCenterSpacing + step;
    m_slots.middleCenter->arrange(
        renderer, LayoutRect{.x = x, .y = groupY, .width = middleWidth, .height = tokens::sizes::baseBarHeight}
    );
    x += middleWidth + kCenterSpacing + step;
    m_slots.rightCenterArea->setPosition(x, groupY);
    m_slots.rightCenterArea->setSize(sideWidth, tokens::sizes::baseBarHeight);
    m_slots.rightCenter->arrange(
        renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = sideWidth, .height = tokens::sizes::baseBarHeight}
    );

    // What lies beside the row: BarContent.qml's left section runs to the row, the right one from it.
    m_slots.left->setPosition(0.0F, 0.0F);
    m_slots.left->setSize(std::max(0.0F, rowX), metrics.barHeight);
    m_slots.right->setPosition(rowX + m_centerRowWidth, 0.0F);
    m_slots.right->setSize(std::max(0.0F, surfaceWidth - rowX - m_centerRowWidth), metrics.barHeight);
    // Their widgets place themselves in the room they were given.
    m_slots.left->layout(renderer);
    m_slots.right->layout(renderer);
  }

} // namespace ii::bar
