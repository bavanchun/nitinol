#include "ii/kit/popup.h"

#include "core/log.h"
#include "ii/kit/tokens.h"
#include "render/render_context.h"
#include "shell/wayland/layer_surface.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace ii::kit {

  namespace {
    constexpr Logger kLog("ii-popup");

    std::int32_t round(float value) {
      if (!std::isfinite(value)) return 0;
      const double bounded = std::clamp(static_cast<double>(value),
          static_cast<double>(std::numeric_limits<std::int32_t>::min()),
          static_cast<double>(std::numeric_limits<std::int32_t>::max()));
      return static_cast<std::int32_t>(std::lround(bounded));
    }
    float finiteNonnegative(float value) { return std::isfinite(value) ? std::max(value, 0.0F) : 0.0F; }
    // The longest a card may be along an output dimension of `output` once `reserved` is taken; unbounded when the
    // output size is not known.
    float cardLimit(float output, float reserved) {
      if (!std::isfinite(output) || output <= 0.0F) {
        return std::numeric_limits<float>::max();
      }
      return std::max(2.0F * PopupCard::kPadding, std::floor(output) - reserved);
    }
    float constrain(float margin, float extent, float output) {
      margin = finiteNonnegative(margin);
      if (!std::isfinite(output)) return 0.0F;
      return std::clamp(margin, 0.0F, std::max(0.0F, std::floor(output) - extent));
    }
  } // namespace

  PopupPlacement placePopup(
      const PopupBarLayout& bar, const PopupTarget& target, float contentWidth, float contentHeight,
      float backgroundMargin
  ) {
    const float elevation = tokens::sizes::elevationMargin;
    backgroundMargin = finiteNonnegative(backgroundMargin);
    // Unlike end-4, the window never outgrows the output (the bar's side less): the card clips what does not fit.
    const float barWidth = bar.vertical ? finiteNonnegative(bar.verticalBarWidth) : 0.0F;
    const float barHeight = bar.vertical ? 0.0F : finiteNonnegative(bar.barHeight);
    const float cardWidth = std::min(
        finiteNonnegative(contentWidth) + 2.0F * PopupCard::kPadding,
        cardLimit(bar.outputWidth, barWidth + 2.0F * elevation + backgroundMargin)
    );
    const float cardHeight = std::min(
        finiteNonnegative(contentHeight) + 2.0F * PopupCard::kPadding,
        cardLimit(bar.outputHeight, barHeight + 2.0F * elevation + backgroundMargin)
    );

    // `anchors.left`, `.right`, `.top`, `.bottom` of the QML window.
    const bool left = !bar.vertical || !bar.bottom;
    const bool right = bar.vertical && bar.bottom;
    const bool top = bar.vertical || !bar.bottom;
    const bool bottom = !bar.vertical && bar.bottom;

    PopupPlacement placement;
    placement.anchor = (top ? LayerShellAnchor::Top : 0U)
        | (bottom ? LayerShellAnchor::Bottom : 0U)
        | (left ? LayerShellAnchor::Left : 0U)
        | (right ? LayerShellAnchor::Right : 0U);

    const float windowWidth = cardWidth + 2.0F * elevation + backgroundMargin;
    const float windowHeight = cardHeight + 2.0F * elevation + backgroundMargin;
    placement.width = static_cast<std::uint32_t>(std::ceil(windowWidth));
    placement.height = static_cast<std::uint32_t>(std::ceil(windowHeight));

    if (bar.vertical) {
      placement.marginLeft = round(bar.verticalBarWidth);
      placement.marginTop = round(target.y);
    } else {
      placement.marginLeft = round(target.x + (target.width - cardWidth) / 2.0F);
      placement.marginTop = round(bar.barHeight);
    }
    placement.marginRight = round(bar.verticalBarWidth);
    placement.marginBottom = round(bar.barHeight);

    // Unlike end-4, keep the popup within the output whenever it fits. Oversized windows start at the edge.
    placement.marginLeft = round(constrain(static_cast<float>(placement.marginLeft), static_cast<float>(placement.width), bar.outputWidth));
    placement.marginRight = round(constrain(static_cast<float>(placement.marginRight), static_cast<float>(placement.width), bar.outputWidth));
    placement.marginTop = round(constrain(static_cast<float>(placement.marginTop), static_cast<float>(placement.height), bar.outputHeight));
    placement.marginBottom = round(constrain(static_cast<float>(placement.marginBottom), static_cast<float>(placement.height), bar.outputHeight));

    // The card fills the window less these margins.
    placement.cardX = elevation + (left ? 0.0F : backgroundMargin);
    placement.cardY = elevation + (top ? 0.0F : backgroundMargin);
    placement.cardWidth = cardWidth;
    placement.cardHeight = cardHeight;
    return placement;
  }

  PopupCard::PopupCard(const Appearance& appearance) : m_appearance(appearance) {
    m_shadow = static_cast<BoxShadowNode*>(addChild(std::make_unique<BoxShadowNode>()));
    m_card = static_cast<RectNode*>(addChild(std::make_unique<RectNode>()));
    // Content larger than the output-bounded card is cut at its edge.
    m_card->setClipChildren(true);
  }

  void PopupCard::setContent(std::unique_ptr<Node> content, const PopupPlacement& placement) {
    if (m_content != nullptr) {
      m_card->removeChild(m_content);
    }
    setSize(static_cast<float>(placement.width), static_cast<float>(placement.height));

    const float radius = static_cast<float>(tokens::rounding::small);
    RoundedRectStyle style;
    style.fill = m_appearance.m3colors().surfaceContainer;
    style.border = m_appearance.colors().colLayer0Border;
    style.borderWidth = 1.0F;
    style.radius = Radii(radius);
    m_card->setStyle(style);
    m_card->setPosition(placement.cardX, placement.cardY);
    m_card->setSize(placement.cardWidth, placement.cardHeight);

    // StyledRectangularShadow.qml: blur 0.9 elevation units, 1 px down, 1 px of spread, the card's radius.
    m_shadow->setStyle(BoxShadowStyle{
        .color = m_appearance.colors().colShadow,
        .blur = 0.9F * tokens::sizes::elevationMargin,
        .offsetX = 0.0F,
        .offsetY = 1.0F,
        .spread = 1.0F,
        .radius = Radii(radius),
    });
    m_shadow->setBox(placement.cardX, placement.cardY, placement.cardWidth, placement.cardHeight);

    m_content = content == nullptr ? nullptr : m_card->addChild(std::move(content));
    if (m_content != nullptr) {
      m_content->setPosition(kPadding, kPadding);
    }
  }

  Popup::Popup(WaylandConnection& wayland, RenderContext* renderContext, const Appearance& appearance)
      : m_wayland(wayland), m_renderContext(renderContext), m_appearance(appearance) {}

  Popup::~Popup() = default;

  void Popup::show(wl_output* output, std::unique_ptr<Node> content, const PopupPlacement& placement) {
    if (m_surface != nullptr) {
      update(std::move(content), placement);
      return;
    }
    if (m_renderContext == nullptr) {
      kLog.warn("cannot show popup without a render context");
      return;
    }
    m_root = std::make_unique<PopupCard>(m_appearance);
    m_root->setContent(std::move(content), placement);

    m_surface = std::make_unique<LayerSurface>(
        m_wayland,
        LayerSurfaceConfig{
            .nameSpace = kNamespace,
            .layer = LayerShellLayer::Overlay,
            .anchor = placement.anchor,
            .width = placement.width,
            .height = placement.height,
            .exclusiveZone = -1,
            .marginTop = placement.marginTop,
            .marginRight = placement.marginRight,
            .marginBottom = placement.marginBottom,
            .marginLeft = placement.marginLeft,
            .keyboard = LayerShellKeyboard::None,
            .defaultWidth = placement.width,
            .defaultHeight = placement.height,
        }
    );
    m_surface->setRenderContext(m_renderContext);
    m_surface->setSceneRoot(m_root.get());
    if (!m_surface->initialize(output)) {
      kLog.warn("failed to initialize the popup surface");
      m_surface.reset();
      m_root.reset();
      return;
    }
    m_surface->setInputRegion({InputRect{
        .x = round(placement.cardX),
        .y = round(placement.cardY),
        .width = round(placement.cardWidth),
        .height = round(placement.cardHeight),
    }});
  }

  void Popup::update(std::unique_ptr<Node> content, const PopupPlacement& placement) {
    if (m_surface == nullptr) {
      return;
    }
    auto next = std::make_unique<PopupCard>(m_appearance);
    next->setContent(std::move(content), placement);
    auto previous = std::move(m_root);
    m_root = std::move(next);
    m_surface->setSceneRoot(m_root.get());
    previous.reset();
    m_surface->setMargins(placement.marginTop, placement.marginRight, placement.marginBottom, placement.marginLeft);
    m_surface->setAnchorAndSize(placement.anchor, placement.width, placement.height);
    m_surface->setInputRegion({InputRect{
        .x = round(placement.cardX),
        .y = round(placement.cardY),
        .width = round(placement.cardWidth),
        .height = round(placement.cardHeight),
    }});
    m_surface->requestRedraw();
  }

  void Popup::hide() {
    m_surface.reset();
    m_root.reset();
  }

} // namespace ii::kit
