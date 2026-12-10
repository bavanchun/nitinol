#pragma once

#include "ii/bar/compositor_feed.h"
#include "ii/bar/compositor_model.h"
#include "ii/kit/animated_float.h"
#include "ii/kit/appearance.h"
#include "ii/kit/styled_text.h"
#include "render/scene/input_area.h"
#include "render/scene/layer_node.h"
#include "render/scene/rect_node.h"
#include "ui/controls/image.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ii::bar {

  // end-4 Workspaces.qml, horizontal: a row of `shown` cells for the output's workspace group (1 to 10, 11 to 20, ...).
  //
  //   - Occupied cells are drawn as pills that merge into a run (a masked layer over a tinted background).
  //   - The active workspace is a primary-coloured pill that stretches towards its new cell and then catches up
  //     (a leading and a trailing edge that glide at 100 and 300 ms); a second indicator follows the pointer.
  //   - Each cell shows a dot, or its number (always, or while super is held, or when it has no app icon to show),
  //     recoloured where the active pill covers it, and the icon of its biggest window.
  //   - While a special workspace covers the output the cells blur and shrink behind a pill with its name.
  //
  // Click a cell to switch to it, scroll to step through the workspaces, the back button toggles the special
  // workspace, right-click asks for the overview.
  class Workspaces : public InputArea {
  public:
    static constexpr float kCell = 26.0F;
    static constexpr float kActiveMargin = 2.0F;
    static constexpr float kActiveSize = kCell - 2.0F * kActiveMargin;
    static constexpr float kDotRatio = 0.18F;
    static constexpr float kSpecialTextSize = kCell * 0.5F;

    // The path of the icon image for a window class at a size in buffer pixels; empty for none.
    using IconPathResolver = std::function<std::string(const std::string& appId, int size)>;

    Workspaces(
        const kit::Appearance& appearance, CompositorFeed& feed, OutputKey output, const WorkspaceOptions& options,
        IconPathResolver iconPath
    );
    Workspaces(kit::Appearance&&, CompositorFeed&, OutputKey, const WorkspaceOptions&, IconPathResolver) = delete;
    Workspaces(const kit::Appearance&&, CompositorFeed&, OutputKey, const WorkspaceOptions&, IconPathResolver) = delete;
    ~Workspaces() override;

    void setOptions(const WorkspaceOptions& options);
    // The super key has been held long enough to show the numbers (Workspaces.qml's superPressAndHeld).
    void setSuperHeld(bool held);
    // Right-click: GlobalStates.overviewOpen = !overviewOpen. Nothing happens until it is set.
    void setOnToggleOverview(std::function<void()> action) { m_toggleOverview = std::move(action); }

    [[nodiscard]] const WorkspaceModel& model() const noexcept { return m_model; }
    [[nodiscard]] int hoverIndex() const noexcept { return m_hoverIndex; }
    [[nodiscard]] bool superHeld() const noexcept { return m_superHeld; }

    // What is on screen now (tests and diagnostics): geometry in this node's coordinates.
    struct Rect {
      float x = 0.0F;
      float y = 0.0F;
      float width = 0.0F;
      float height = 0.0F;
    };
    [[nodiscard]] Rect activeIndicatorRect() const;
    [[nodiscard]] Rect interactionIndicatorRect() const;
    [[nodiscard]] Rect occupiedPillRect(int index) const;
    // The workspace each cell's icon was last requested for ("" for none) and whether the cell shows a number.
    [[nodiscard]] std::string iconAppId(int index) const;
    [[nodiscard]] bool showsNumber(int index) const;
    [[nodiscard]] bool iconVisible(int index) const;
    [[nodiscard]] float specialBlur() const noexcept {
      return m_specialBlur != nullptr ? m_specialBlur->value() : 0.0F;
    }
    [[nodiscard]] const std::string& specialText() const;

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    struct Cell;
    class Trail;

    void onSnapshot(const CompositorSnapshot& snapshot);
    void applyModel(WorkspaceModel model);
    void rebuildCells();
    void refreshCellVisuals(Cell& cell, std::size_t index);
    void applyAllCellVisuals();
    void applyContentColor(Cell& cell, const Color& color);
    void applyPill(Cell& cell, std::size_t index);
    void applyNumberFade(Cell& cell);
    void applyIcon(Cell& cell, std::size_t index);
    void applySpecial();
    void applyBlur();
    void retargetInteraction();
    void applyTrail(const Trail& trail);
    void applyOverlays();
    void layoutLabels(Renderer& renderer);
    void syncIcons(Renderer& renderer);
    void onPointer(const PointerData& data);
    bool onAxis(const PointerData& data);
    [[nodiscard]] int hoverIndexAt(float localX) const;
    [[nodiscard]] float widthForShown() const;

    const kit::Appearance& m_appearance;
    CompositorFeed& m_feed;
    OutputKey m_output;
    WorkspaceOptions m_options;
    IconPathResolver m_iconPath;
    std::function<void()> m_toggleOverview;

    WorkspaceModel m_model;
    bool m_superHeld = false;
    bool m_hovered = false;
    bool m_pressed = false;
    int m_hoverIndex = 0;

    // Scene.
    LayerNode* m_regular = nullptr;
    LayerNode* m_occupiedLayer = nullptr;
    RectNode* m_occupiedFill = nullptr;
    Node* m_pillMask = nullptr;
    RectNode* m_active = nullptr;
    RectNode* m_dragOverlay = nullptr;
    RectNode* m_hoverOverlay = nullptr;
    RectNode* m_pressOverlay = nullptr;
    Node* m_numbers = nullptr;
    LayerNode* m_onPrimaryLayer = nullptr;
    RectNode* m_onPrimaryMask = nullptr;
    Node* m_numbersOnPrimary = nullptr;
    Node* m_icons = nullptr;
    Node* m_special = nullptr;
    RectNode* m_specialPill = nullptr;
    kit::StyledText* m_specialLabel = nullptr;

    std::vector<std::unique_ptr<Cell>> m_cells;
    std::unique_ptr<Trail> m_activeTrail;
    std::unique_ptr<Trail> m_interactionTrail;
    std::unique_ptr<kit::AnimatedFloat> m_hoverFade;
    std::unique_ptr<kit::AnimatedFloat> m_pressFade;
    std::unique_ptr<kit::AnimatedFloat> m_specialBlur;
    std::unique_ptr<kit::AnimatedFloat> m_specialLength;
    bool m_iconsDirty = true;

    Feed<CompositorSnapshot>::Subscription m_subscription;
  };

} // namespace ii::bar
