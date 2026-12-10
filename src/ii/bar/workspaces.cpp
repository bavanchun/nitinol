#include "ii/bar/workspaces.h"

#include "cursor-shape-v1-client-protocol.h"
#include "ii/kit/anim.h"
#include "ii/kit/tokens.h"
#include "render/core/color.h"
#include "render/core/renderer.h"
#include "ui/palette.h"

#include <algorithm>
#include <cmath>
#include <linux/input-event-codes.h>
#include <optional>

namespace ii::bar {

  namespace {

    constexpr float kBarHeight = tokens::sizes::baseBarHeight;
    constexpr float kWhite = 1.0F;
    // Workspaces.qml sizes derived from the cell width.
    constexpr float kIconSize = 18.0F; // roundToEven(26 * 0.69)
    constexpr float kIconRadius = kIconSize / 2.0F;
    // MultiEffect: blurMax 32 at blur 1, brightness -0.1 at blur 1, scale 1 - 0.08 * blur.
    constexpr float kBlurMax = 32.0F;
    constexpr float kBlurDim = -0.1F;
    constexpr float kBlurShrink = 0.08F;
    // The three StateLayer opacities the interaction indicator stacks (hover, press, and drag held on).
    constexpr float kHoverOpacity = 0.08F;
    constexpr float kPressOpacity = 0.10F;
    constexpr float kDragOpacity = 0.16F;

    constexpr float kMoveSmallMs = static_cast<float>(tokens::anim::elementMoveSmall::duration_ms);
    constexpr float kMoveFastMs = static_cast<float>(tokens::anim::elementMoveFast::duration_ms);
    constexpr float kMoveEnterMs = static_cast<float>(tokens::anim::elementMoveEnter::duration_ms);

    Color scaleAlpha(const Color& color, float factor) { return Color{color.r, color.g, color.b, color.a * factor}; }

    RoundedRectStyle solid(const Color& color, float radius) {
      RoundedRectStyle style;
      style.fill = color;
      style.radius = Radii(radius);
      return style;
    }

    float hslLightness(const Color& color) {
      float hue = 0.0F;
      float saturation = 0.0F;
      float lightness = 0.0F;
      rgbToHsl(color, hue, saturation, lightness);
      return lightness;
    }

    void ignoreInput(Node& node) { node.setHitTestVisible(false); }

  } // namespace

  // AnimatedTabIndexPair.qml: the leading edge (idx1, 100 ms) and the trailing one (idx2, 300 ms) of an indicator.
  class Workspaces::Trail {
  public:
    Trail(Node& owner, int index, const std::function<void()>& changed)
        : m_leading(owner, static_cast<float>(index), 100.0F, Easing::EaseOutSine, [changed](float) { changed(); }),
          m_trailing(owner, static_cast<float>(index), 300.0F, Easing::EaseOutSine, [changed](float) { changed(); }) {}

    void setIndex(int index) {
      m_leading.set(static_cast<float>(index));
      m_trailing.set(static_cast<float>(index));
    }
    void jumpTo(int index) {
      m_leading.jump(static_cast<float>(index));
      m_trailing.jump(static_cast<float>(index));
    }
    [[nodiscard]] Workspaces::Rect rect() const {
      const float first = std::min(m_leading.value(), m_trailing.value());
      const float span = std::abs(m_leading.value() - m_trailing.value());
      return Workspaces::Rect{
          .x = first * kCell + kActiveMargin,
          .y = (kBarHeight - kActiveSize) / 2.0F,
          .width = span * kCell + kActiveSize,
          .height = kActiveSize,
      };
    }

  private:
    kit::AnimatedFloat m_leading;
    kit::AnimatedFloat m_trailing;
  };

  // One shown workspace.
  struct Workspaces::Cell {
    // A dot, or a number, and the fade between them.
    struct Mark {
      Node* root = nullptr;
      RectNode* dot = nullptr;
      kit::StyledText* label = nullptr;
    };

    Cell(
        Workspaces& owner, std::size_t index, const std::function<void(Cell&, std::size_t)>& pillChanged,
        const std::function<void(Cell&)>& fadeChanged, const std::function<void(Cell&, std::size_t)>& iconChanged
    )
        : thickness(
              owner, 0.0F, kMoveSmallMs, kit::bezier(tokens::anim::elementMoveSmall::curve),
              [this, index, pillChanged](float) { pillChanged(*this, index); }
          ),
          length(
              owner, 0.0F, kMoveSmallMs, kit::bezier(tokens::anim::elementMoveSmall::curve),
              [this, index, pillChanged](float) { pillChanged(*this, index); }
          ),
          offset(
              owner, 0.5F * kCell, kMoveSmallMs, kit::bezier(tokens::anim::elementMoveSmall::curve),
              [this, index, pillChanged](float) { pillChanged(*this, index); }
          ),
          fade(
              owner, 0.0F, kMoveFastMs, kit::bezier(tokens::anim::elementMoveFast::curve),
              [this, fadeChanged](float) { fadeChanged(*this); }
          ),
          iconScale(
              owner, 1.0F, kMoveSmallMs, kit::bezier(tokens::anim::elementMoveSmall::curve),
              [this, index, iconChanged](float) { iconChanged(*this, index); }
          ),
          iconMargin(
              owner, -4.0F, kMoveSmallMs, kit::bezier(tokens::anim::elementMoveSmall::curve),
              [this, index, iconChanged](float) { iconChanged(*this, index); }
          ),
          iconOpacity(
              owner, 0.0F, kMoveFastMs, kit::bezier(tokens::anim::elementMoveFast::curve),
              [this, index, iconChanged](float) { iconChanged(*this, index); }
          ) {}

    RectNode* pill = nullptr;
    Mark normal;
    Mark onPrimary;
    Image* icon = nullptr;
    std::string label;
    // The class the icon was last asked for; `iconLoaded` is what it was last loaded for.
    std::optional<std::string> iconApp;
    std::optional<std::string> iconLoaded;
    bool hasWindow = false;

    kit::AnimatedFloat thickness;
    kit::AnimatedFloat length;
    kit::AnimatedFloat offset;
    kit::AnimatedFloat fade;
    kit::AnimatedFloat iconScale;
    kit::AnimatedFloat iconMargin;
    kit::AnimatedFloat iconOpacity;
  };

  Workspaces::Workspaces(
      const kit::Appearance& appearance, CompositorFeed& feed, OutputKey output, const WorkspaceOptions& options,
      IconPathResolver iconPath
  )
      : m_appearance(appearance), m_feed(feed), m_output(output), m_options(options), m_iconPath(std::move(iconPath)) {
    const auto& colors = appearance.colors();

    setCursorShape(WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER);
    setAcceptedButtons(buttonMask({BTN_LEFT, BTN_RIGHT, BTN_SIDE, BTN_BACK}));

    auto regular = std::make_unique<LayerNode>();
    ignoreInput(*regular);

    // Occupied indicators: a tinted background shown through the union of the pills.
    auto occupied = std::make_unique<LayerNode>();
    m_occupiedFill = static_cast<RectNode*>(occupied->addChild(std::make_unique<RectNode>()));
    m_occupiedFill->setStyle(
        solid(kit::color_utils::transparentize(appearance.m3colors().secondaryContainer, 0.4F), 0.0F)
    );
    m_pillMask = occupied->setMask(std::make_unique<Node>());
    m_occupiedLayer = static_cast<LayerNode*>(regular->addChild(std::move(occupied)));

    // Active indicator, then the pointer's, with the three state layers over it.
    m_active = static_cast<RectNode*>(regular->addChild(std::make_unique<RectNode>()));
    m_active->setStyle(solid(colors.colPrimary, kActiveSize / 2.0F));
    m_dragOverlay = static_cast<RectNode*>(regular->addChild(std::make_unique<RectNode>()));
    m_hoverOverlay = static_cast<RectNode*>(regular->addChild(std::make_unique<RectNode>()));
    m_pressOverlay = static_cast<RectNode*>(regular->addChild(std::make_unique<RectNode>()));

    m_numbers = regular->addChild(std::make_unique<Node>());

    // The numbers again in the colour for text on the active pill, shown only where the pill covers them.
    auto onPrimary = std::make_unique<LayerNode>();
    m_numbersOnPrimary = onPrimary->addChild(std::make_unique<Node>());
    m_onPrimaryMask = static_cast<RectNode*>(onPrimary->setMask(std::make_unique<RectNode>()));
    m_onPrimaryMask->setStyle(solid(rgba(kWhite, kWhite, kWhite, kWhite), kActiveSize / 2.0F));
    onPrimary->setBrightness(1.0F - hslLightness(colors.colOnSecondaryContainer));
    m_onPrimaryLayer = static_cast<LayerNode*>(regular->addChild(std::move(onPrimary)));

    m_icons = regular->addChild(std::make_unique<Node>());
    m_regular = static_cast<LayerNode*>(addChild(std::move(regular)));

    // The special workspace's pill.
    auto special = std::make_unique<Node>();
    ignoreInput(*special);
    m_specialPill = static_cast<RectNode*>(special->addChild(std::make_unique<RectNode>()));
    m_specialPill->setStyle(solid(colors.colPrimary, kActiveSize / 2.0F));
    auto specialLabel = std::make_unique<kit::StyledText>(appearance);
    specialLabel->setPixelSize(kSpecialTextSize);
    specialLabel->setColor(colors.colOnPrimary);
    ignoreInput(*specialLabel);
    m_specialLabel = static_cast<kit::StyledText*>(special->addChild(std::move(specialLabel)));
    m_special = addChild(std::move(special));
    m_special->setVisible(false);

    const auto easeSmall = kit::bezier(tokens::anim::elementMoveSmall::curve);
    const auto easeFast = kit::bezier(tokens::anim::elementMoveFast::curve);
    m_activeTrail = std::make_unique<Trail>(*this, 0, [this] { applyTrail(*m_activeTrail); });
    m_interactionTrail = std::make_unique<Trail>(*this, 0, [this] { applyOverlays(); });
    m_hoverFade =
        std::make_unique<kit::AnimatedFloat>(*this, 0.0F, kMoveFastMs, easeFast, [this](float) { applyOverlays(); });
    m_pressFade =
        std::make_unique<kit::AnimatedFloat>(*this, 0.0F, kMoveFastMs, easeFast, [this](float) { applyOverlays(); });
    m_specialBlur = std::make_unique<kit::AnimatedFloat>(*this, 0.0F, kMoveSmallMs, easeSmall, [this](float) {
      applyBlur();
      applySpecial();
    });
    m_specialLength = std::make_unique<kit::AnimatedFloat>(
        *this, kActiveSize, kMoveEnterMs, kit::bezier(tokens::anim::elementMoveEnter::curve),
        [this](float) { applySpecial(); }
    );

    setOnEnter([this](const PointerData& data) {
      m_hovered = true;
      m_hoverIndex = hoverIndexAt(data.localX);
      m_hoverFade->set(1.0F);
      retargetInteraction();
      m_specialBlur->set(0.0F);
    });
    setOnMotion([this](const PointerData& data) {
      m_hoverIndex = hoverIndexAt(data.localX);
      retargetInteraction();
    });
    setOnLeave([this] {
      m_hovered = false;
      m_pressed = false;
      m_hoverFade->set(0.0F);
      m_pressFade->set(0.0F);
      retargetInteraction();
      m_specialBlur->set(m_model.specialActive() ? 1.0F : 0.0F);
    });
    setOnPress([this](const PointerData& data) { onPointer(data); });
    setOnCancel([this] {
      m_pressed = false;
      m_pressFade->set(0.0F);
    });
    setAcceptedScrollDirections(scrollDirectionMask(ScrollDirection::Up) | scrollDirectionMask(ScrollDirection::Down));
    setOnAxisHandler([this](const PointerData& data) { return onAxis(data); });

    // The first model is applied without animating anything.
    m_model = buildWorkspaceModel(m_feed.snapshot(), m_output, m_options.shown);
    rebuildCells();
    m_activeTrail->jumpTo(m_model.activeIndex);
    m_interactionTrail->jumpTo(m_model.activeIndex);
    applyAllCellVisuals();
    m_specialBlur->jump(m_model.specialActive() ? 1.0F : 0.0F);
    if (m_model.specialActive()) {
      m_specialLabel->setText(m_model.special);
    }
    applyTrail(*m_activeTrail);
    applyOverlays();

    m_subscription = m_feed.subscribe([this](const CompositorSnapshot& snapshot) { onSnapshot(snapshot); });
    onSnapshot(m_feed.snapshot());
  }

  Workspaces::~Workspaces() = default;

  float Workspaces::widthForShown() const { return static_cast<float>(m_model.shown) * kCell; }

  int Workspaces::hoverIndexAt(float localX) const {
    const int index = static_cast<int>(std::floor(localX / kCell));
    return std::clamp(index, 0, std::max(m_model.shown - 1, 0));
  }

  void Workspaces::setOptions(const WorkspaceOptions& options) {
    if (options == m_options) {
      return;
    }
    const bool fontChanged = options.useNerdFont != m_options.useNerdFont;
    m_options = options;
    if (fontChanged) {
      // The labels' font family is fixed when they are made.
      rebuildCells();
    }
    applyModel(buildWorkspaceModel(m_feed.snapshot(), m_output, m_options.shown));
    applyAllCellVisuals();
    markLayoutDirty();
  }

  void Workspaces::setSuperHeld(bool held) {
    if (held == m_superHeld) {
      return;
    }
    m_superHeld = held;
    applyAllCellVisuals();
    markLayoutDirty();
  }

  void Workspaces::onSnapshot(const CompositorSnapshot& snapshot) {
    applyModel(buildWorkspaceModel(snapshot, m_output, m_options.shown));
  }

  void Workspaces::applyModel(WorkspaceModel model) {
    if (model == m_model && m_cells.size() == model.cells.size()) {
      return;
    }
    const bool restructure = model.shown != m_model.shown || m_cells.size() != model.cells.size();
    m_model = std::move(model);
    if (restructure) {
      rebuildCells();
      m_activeTrail->jumpTo(m_model.activeIndex);
      m_interactionTrail->jumpTo(m_hovered ? m_hoverIndex : m_model.activeIndex);
      applyTrail(*m_activeTrail);
      applyOverlays();
      markLayoutDirty();
    } else {
      m_activeTrail->setIndex(m_model.activeIndex);
      retargetInteraction();
    }
    applyAllCellVisuals();
    m_specialBlur->set(m_model.specialActive() && !m_hovered ? 1.0F : 0.0F);
    if (m_model.specialActive()) {
      m_specialLabel->setText(m_model.special);
      markLayoutDirty();
    }
  }

  void Workspaces::rebuildCells() {
    for (Node* container : {m_pillMask, m_numbers, m_numbersOnPrimary, m_icons}) {
      while (!container->children().empty()) {
        (void)container->removeChild(container->children().back().get());
      }
    }
    m_cells.clear();
    m_iconsDirty = true;

    const auto& colors = m_appearance.colors();
    const auto pillChanged = [this](Cell& cell, std::size_t index) { applyPill(cell, index); };
    const auto fadeChanged = [this](Cell& cell) { applyNumberFade(cell); };
    const auto iconChanged = [this](Cell& cell, std::size_t index) { applyIcon(cell, index); };

    for (std::size_t index = 0; index < m_model.cells.size(); ++index) {
      auto cell = std::make_unique<Cell>(*this, index, pillChanged, fadeChanged, iconChanged);

      auto pill = std::make_unique<RectNode>();
      cell->pill = static_cast<RectNode*>(m_pillMask->addChild(std::move(pill)));
      cell->pill->setVisible(false);

      const auto makeMark = [&](Node& parent, const Color& color) {
        Cell::Mark mark;
        mark.root = parent.addChild(std::make_unique<Node>());
        auto dot = std::make_unique<RectNode>();
        const float diameter = kCell * kDotRatio;
        dot->setSize(diameter, diameter);
        dot->setStyle(solid(color, diameter / 2.0F));
        mark.dot = static_cast<RectNode*>(mark.root->addChild(std::move(dot)));
        auto label = std::make_unique<kit::StyledText>(m_appearance);
        label->setColor(color);
        if (m_options.useNerdFont) {
          label->setFontFamily(m_appearance.fonts().iconNerd);
          label->setFontVariations({});
        }
        ignoreInput(*label);
        mark.label = static_cast<kit::StyledText*>(mark.root->addChild(std::move(label)));
        return mark;
      };
      cell->normal = makeMark(*m_numbers, colors.colOnLayer1Inactive);
      cell->onPrimary = makeMark(*m_numbersOnPrimary, colors.colOnPrimary);

      auto icon = std::make_unique<Image>();
      icon->setFit(ImageFit::Contain);
      icon->setRadius(kIconRadius);
      icon->setSize(kIconSize, kIconSize);
      ignoreInput(*icon);
      icon->setVisible(false);
      cell->icon = static_cast<Image*>(m_icons->addChild(std::move(icon)));

      m_cells.push_back(std::move(cell));
    }
    applyAllCellVisuals();
  }

  void Workspaces::applyAllCellVisuals() {
    for (std::size_t index = 0; index < m_cells.size() && index < m_model.cells.size(); ++index) {
      refreshCellVisuals(*m_cells[index], index);
    }
    applyBlur();
    applySpecial();
  }

  void Workspaces::applyContentColor(Cell& cell, const Color& color) {
    const float diameter = kCell * kDotRatio;
    cell.normal.dot->setStyle(solid(color, diameter / 2.0F));
    cell.normal.label->setColor(color);
  }

  void Workspaces::refreshCellVisuals(Cell& cell, std::size_t index) {
    const WorkspaceCell& state = m_model.cells[index];
    const auto& colors = m_appearance.colors();

    const PillTarget pill = occupiedPill(m_model, static_cast<int>(index), kCell);
    cell.thickness.set(pill.thickness);
    cell.length.set(pill.length);
    cell.offset.set(pill.offset);

    applyContentColor(cell, state.occupied ? colors.colOnSecondaryContainer : colors.colOnLayer1Inactive);

    const std::string label = workspaceLabel(state.id, m_options.numberMap);
    cell.label = label;
    for (kit::StyledText* text : {cell.normal.label, cell.onPrimary.label}) {
      text->setPixelSize(workspaceNumberSize(label));
      if (text->setText(label)) {
        markLayoutDirty();
      }
    }

    cell.hasWindow = state.hasWindow;
    cell.fade.set(showingNumbers(m_options, m_superHeld, state.hasWindow) ? 1.0F : 0.0F);

    // The icon is only asked for while it can show; what was loaded stays put while it fades out.
    if (m_options.showAppIcons && state.hasWindow && cell.iconApp != state.appId) {
      cell.iconApp = state.appId;
      m_iconsDirty = true;
      markLayoutDirty();
    }
    const IconState icon = iconState(m_options, m_superHeld, state.hasWindow, kCell);
    cell.iconOpacity.set(icon.shown ? 1.0F : 0.0F);
    cell.iconScale.set(icon.scale);
    cell.iconMargin.set(icon.cornerMargin);

    const Color tint = m_appearance.m3colors().darkmode ? colors.colOnSecondaryContainer : colors.colOnPrimary;
    cell.icon->setAppIconColorization(fixedColorSpec(tint), m_options.monochromeIcons ? 0.8F : 0.5F);

    applyNumberFade(cell);
    applyIcon(cell, index);
  }

  void Workspaces::applyPill(Cell& cell, std::size_t index) {
    const float thickness = cell.thickness.value();
    const float length = cell.length.value();
    const bool visible = thickness > 0.01F && length > 0.01F;
    cell.pill->setVisible(visible);
    if (!visible) {
      return;
    }
    cell.pill->setStyle(solid(rgba(kWhite, kWhite, kWhite, kWhite), std::min(thickness, length) / 2.0F));
    cell.pill->setPosition(static_cast<float>(index) * kCell + cell.offset.value(), (kBarHeight - thickness) / 2.0F);
    cell.pill->setSize(length, thickness);
  }

  void Workspaces::applyNumberFade(Cell& cell) {
    const float fade = cell.fade.value();
    for (Cell::Mark* mark : {&cell.normal, &cell.onPrimary}) {
      mark->label->setOpacity(fade);
      mark->label->setVisible(fade > 0.001F);
      mark->dot->setOpacity(1.0F - fade);
      mark->dot->setVisible(fade < 0.999F);
    }
  }

  void Workspaces::applyIcon(Cell& cell, std::size_t index) {
    const float opacity = cell.iconOpacity.value();
    cell.icon->setVisible(opacity > 0.001F);
    cell.icon->setOpacity(opacity);
    const float margin = cell.iconMargin.value();
    // The icon's box ends `margin` short of the cell's bottom-right corner, taking the bar's height into account.
    cell.icon->setPosition(
        static_cast<float>(index) * kCell + kCell - margin - kIconSize,
        kBarHeight - (kBarHeight - kCell) / 2.0F - margin - kIconSize
    );
    cell.icon->setScale(cell.iconScale.value());
  }

  void Workspaces::applyBlur() {
    const float blur = m_specialBlur != nullptr ? m_specialBlur->value() : 0.0F;
    m_regular->setBlurRadius(kBlurMax * blur);
    m_regular->setBrightness(kBlurDim * blur);
    m_regular->setScale(1.0F - kBlurShrink * blur);
  }

  void Workspaces::applySpecial() {
    if (m_special == nullptr || m_specialBlur == nullptr) {
      return;
    }
    const float blur = m_specialBlur->value();
    const bool visible = blur > 0.001F;
    m_special->setVisible(visible);
    if (!visible) {
      return;
    }
    m_special->setOpacity(blur);
    m_special->setScale(0.8F + 0.2F * blur);
    const float length = m_specialLength->value();
    m_specialPill->setSize(length, kActiveSize);
    m_specialPill->setPosition((width() - length) / 2.0F, (kBarHeight - kActiveSize) / 2.0F);
  }

  void Workspaces::applyTrail(const Trail& trail) {
    const Rect rect = trail.rect();
    m_active->setPosition(rect.x, rect.y);
    m_active->setSize(rect.width, rect.height);
    m_onPrimaryMask->setPosition(rect.x, rect.y);
    m_onPrimaryMask->setSize(rect.width, rect.height);
    applyOverlays();
  }

  void Workspaces::applyOverlays() {
    if (m_interactionTrail == nullptr || m_hoverFade == nullptr) {
      return;
    }
    const Rect rect = m_interactionTrail->rect();
    const Color primary = m_appearance.colors().colPrimary;
    const struct {
      RectNode* node;
      float opacity;
    } layers[] = {
        {m_dragOverlay, kDragOpacity},
        {m_hoverOverlay, kHoverOpacity * m_hoverFade->value()},
        {m_pressOverlay, kPressOpacity * m_pressFade->value()},
    };
    for (const auto& layer : layers) {
      layer.node->setVisible(layer.opacity > 0.0F);
      layer.node->setStyle(solid(scaleAlpha(primary, layer.opacity), kActiveSize / 2.0F));
      layer.node->setPosition(rect.x, rect.y);
      layer.node->setSize(rect.width, rect.height);
    }
  }

  void Workspaces::retargetInteraction() {
    m_interactionTrail->setIndex(m_hovered ? m_hoverIndex : m_model.activeIndex);
  }

  void Workspaces::onPointer(const PointerData& data) {
    m_pressed = data.pressed;
    m_pressFade->set(data.pressed ? 1.0F : 0.0F);
    if (!data.pressed) {
      return;
    }
    switch (data.button) {
    case BTN_LEFT: {
      const int index = hoverIndexAt(data.localX);
      m_hoverIndex = index;
      if (CompositorView* view = m_feed.view(); view != nullptr && index < static_cast<int>(m_model.cells.size())) {
        view->focusWorkspace(m_output, m_model.cells[static_cast<std::size_t>(index)].id);
      }
      break;
    }
    case BTN_RIGHT:
      if (m_toggleOverview) {
        m_toggleOverview();
      }
      break;
    case BTN_SIDE:
    case BTN_BACK:
      if (CompositorView* view = m_feed.view(); view != nullptr) {
        view->toggleSpecialWorkspace();
      }
      break;
    default:
      break;
    }
  }

  bool Workspaces::onAxis(const PointerData& data) {
    const float steps = data.scrollSteps();
    const int count = static_cast<int>(std::lround(std::abs(steps)));
    if (count == 0) {
      return false;
    }
    CompositorView* view = m_feed.view();
    if (view == nullptr) {
      return true;
    }
    // Scrolling down moves to the next workspace.
    for (int i = 0; i < count; ++i) {
      view->focusRelativeWorkspace(steps > 0.0F ? 1 : -1);
    }
    return true;
  }

  LayoutSize Workspaces::doMeasure(Renderer& /*renderer*/, const LayoutConstraints& constraints) {
    return constraints.constrain(LayoutSize{.width = widthForShown(), .height = kBarHeight});
  }

  void Workspaces::doLayout(Renderer& renderer) {
    const float w = width();
    const float h = height();
    for (Node* node :
         {static_cast<Node*>(m_regular), static_cast<Node*>(m_occupiedLayer), static_cast<Node*>(m_onPrimaryLayer)}) {
      node->setSize(w, h);
    }
    m_pillMask->setSize(w, h);
    m_occupiedFill->setSize(w, h);
    m_special->setSize(w, h);
    for (Node* node : {m_numbers, m_numbersOnPrimary, m_icons}) {
      node->setSize(w, h);
    }
    layoutLabels(renderer);
    syncIcons(renderer);
    Node::doLayout(renderer);
    applySpecial();
  }

  void Workspaces::layoutLabels(Renderer& renderer) {
    const auto unconstrained = LayoutConstraints::unconstrained();
    const auto center = [&](Node& node, float cx, float cy) {
      const LayoutSize size = node.measure(renderer, unconstrained);
      node.arrange(
          renderer,
          LayoutRect{
              .x = cx - size.width / 2.0F, .y = cy - size.height / 2.0F, .width = size.width, .height = size.height
          }
      );
    };
    for (std::size_t index = 0; index < m_cells.size(); ++index) {
      Cell& cell = *m_cells[index];
      const float cx = static_cast<float>(index) * kCell + kCell / 2.0F;
      const float cy = kBarHeight / 2.0F;
      for (Cell::Mark* mark : {&cell.normal, &cell.onPrimary}) {
        const float diameter = mark->dot->width();
        mark->dot->setPosition(cx - diameter / 2.0F, cy - diameter / 2.0F);
        center(*mark->label, cx, cy);
      }
    }

    // The special workspace's name.
    const LayoutSize text = m_specialLabel->measure(renderer, unconstrained);
    m_specialLength->set(text.width + kActiveSize);
    m_specialLabel->arrange(
        renderer,
        LayoutRect{
            .x = (width() - text.width) / 2.0F,
            .y = (kBarHeight - text.height) / 2.0F,
            .width = text.width,
            .height = text.height,
        }
    );
  }

  void Workspaces::syncIcons(Renderer& renderer) {
    if (!m_iconsDirty) {
      return;
    }
    m_iconsDirty = false;
    for (auto& cell : m_cells) {
      if (cell->iconApp == cell->iconLoaded) {
        continue;
      }
      cell->iconLoaded = cell->iconApp;
      if (!cell->iconApp.has_value()) {
        continue;
      }
      const std::string path = m_iconPath
          ? m_iconPath(*cell->iconApp, static_cast<int>(std::ceil(kIconSize * renderer.renderScale())))
          : std::string{};
      if (path.empty()) {
        cell->icon->clear(renderer);
      } else {
        cell->icon->setSourceFile(renderer, path, ImageSourceOptions{.targetSize = static_cast<int>(kIconSize)});
      }
    }
  }

  Workspaces::Rect Workspaces::activeIndicatorRect() const { return m_activeTrail->rect(); }

  Workspaces::Rect Workspaces::interactionIndicatorRect() const { return m_interactionTrail->rect(); }

  Workspaces::Rect Workspaces::occupiedPillRect(int index) const {
    if (index < 0 || index >= static_cast<int>(m_cells.size())) {
      return {};
    }
    const Cell& cell = *m_cells[static_cast<std::size_t>(index)];
    if (!cell.pill->visible()) {
      return {};
    }
    return Rect{.x = cell.pill->x(), .y = cell.pill->y(), .width = cell.pill->width(), .height = cell.pill->height()};
  }

  std::string Workspaces::iconAppId(int index) const {
    if (index < 0 || index >= static_cast<int>(m_cells.size())) {
      return {};
    }
    return m_cells[static_cast<std::size_t>(index)]->iconApp.value_or(std::string{});
  }

  bool Workspaces::showsNumber(int index) const {
    if (index < 0 || index >= static_cast<int>(m_cells.size())) {
      return false;
    }
    return m_cells[static_cast<std::size_t>(index)]->fade.target() > 0.5F;
  }

  bool Workspaces::iconVisible(int index) const {
    if (index < 0 || index >= static_cast<int>(m_cells.size())) {
      return false;
    }
    return m_cells[static_cast<std::size_t>(index)]->iconOpacity.target() > 0.5F;
  }

  const std::string& Workspaces::specialText() const { return m_specialLabel->text(); }

} // namespace ii::bar
