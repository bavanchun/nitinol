#pragma once

#include "core/timer_manager.h"
#include "ii/bar/bar_layout.h"
#include "ii/bar/popup_trigger.h"
#include "ii/kit/appearance.h"
#include "ii/kit/circular_progress.h"
#include "ii/kit/styled_text.h"
#include "render/animation/animation_manager.h"
#include "render/scene/input_area.h"
#include "render/scene/node.h"

#include <array>
#include <chrono>
#include <functional>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>

class Renderer;
struct SystemStats;
class SystemMonitorService;

namespace ii::bar {

  // The keys of config.json that shape Resources.qml.
  struct ResourcesOptions {
    // bar.resources.*
    bool alwaysShowSwap = true;
    bool alwaysShowCpu = true;
    int memoryWarningThreshold = 95;
    int swapWarningThreshold = 85;
    int cpuWarningThreshold = 90;
    // resources.updateInterval (milliseconds): how often the numbers are read.
    int updateIntervalMs = 3000;
    // !bar.tooltips.clickToShow: hovering opens the popup; otherwise holding a press on the widget does.
    bool hoverPopup = true;

    [[nodiscard]] static ResourcesOptions fromJson(const nlohmann::json& root);
    bool operator==(const ResourcesOptions&) const = default;
  };

  // ResourceUsage.qml's memoryUsedPercentage, swapUsedPercentage and cpuUsage, as fractions 0..1.
  struct ResourceReading {
    double memory = 0.0;
    double swap = 0.0;
    double cpu = 0.0;

    bool operator==(const ResourceReading&) const = default;
  };

  [[nodiscard]] ResourceReading resourceReadingFrom(const SystemStats& stats);
  // The latest sample; nullopt before the monitor has taken one (or without a monitor).
  [[nodiscard]] std::optional<ResourceReading> resourceReadingFrom(const SystemMonitorService* monitor);

  // What the widget reads each time: the numbers and the title of the track the media widget shows. The title
  // decides whether swap and CPU make room for it; nullopt is "no player" (end-4's `trackTitle == null`).
  struct ResourcesData {
    ResourceReading reading;
    std::optional<std::string> mediaTitle;

    bool operator==(const ResourcesData&) const = default;
  };

  struct ResourceVisibility {
    bool memory = true;
    bool swap = true;
    bool cpu = true;

    bool operator==(const ResourceVisibility&) const = default;
  };

  // Resources.qml's `shown` of the three items.
  [[nodiscard]] ResourceVisibility resourceVisibility(
      const ResourcesOptions& options, double swapFraction, const std::optional<std::string>& mediaTitle,
      bool alwaysShowAll
  ) noexcept;

  // Resource.qml's `warning`: percentage * 100 >= threshold.
  [[nodiscard]] bool isResourceWarning(double fraction, int threshold) noexcept;
  // `Math.round(percentage * 100)`.
  [[nodiscard]] std::string resourcePercentText(double fraction);

  // Resource.qml: a pie disc with the resource's icon knocked out of it, and the rounded percentage beside it.
  // The item clips its content; when `shown` flips the content slides in or out of the item and the item's width
  // follows (500 ms, elementMove), so the neighbours move over. The width follows the QML binding literally: it is
  // 0 while the content is left of its resting place and the full row once it is there.
  //
  // Needs an AnimationManager on the scene to animate; without one (or with motion off) it jumps.
  class ResourceItem : public Node {
  public:
    static constexpr float kDiscSize = 20.0F;
    static constexpr float kSpacing = 2.0F;

    ResourceItem(const kit::Appearance& appearance, std::string iconName, int warningThreshold);
    ResourceItem(kit::Appearance&&, std::string, int) = delete;
    ResourceItem(const kit::Appearance&&, std::string, int) = delete;

    void setFraction(double fraction);
    void setWarningThreshold(int threshold);
    void setShown(bool shown);
    // Sizes the row and places its parts; call from the layout pass.
    void measureContent(Renderer& renderer);

    [[nodiscard]] bool shown() const noexcept { return m_shown; }
    [[nodiscard]] bool warning() const noexcept { return m_warning; }
    [[nodiscard]] const std::string& percentText() const noexcept { return m_text->text(); }
    // Width of the full row: the disc, the gap and a text box as wide as "100".
    [[nodiscard]] float rowWidth() const noexcept { return m_rowWidth; }
    [[nodiscard]] bool animating() const noexcept { return m_xAnimation != 0 || m_widthAnimation != 0; }
    [[nodiscard]] kit::CircularProgress& disc() noexcept { return *m_disc; }
    // Where the row is now relative to the item's left edge: 0 at rest, -rowWidth() when slid out.
    [[nodiscard]] float rowX() const noexcept { return m_x; }

  private:
    void applyFraction();
    void snapToState();
    void applyRowX(float x);
    void retargetWidth();
    void applyWidth(float width);

    const kit::Appearance& m_appearance;
    int m_threshold;
    double m_fraction = 0.0;
    bool m_warning = false;
    bool m_shown = true;
    bool m_measured = false;
    float m_rowWidth = 0.0F;
    float m_x = 0.0F;
    float m_widthTarget = 0.0F;
    AnimationManager::Id m_xAnimation = 0;
    AnimationManager::Id m_widthAnimation = 0;
    Node* m_row = nullptr;
    kit::CircularProgress* m_disc = nullptr;
    kit::StyledText* m_text = nullptr;
  };

  // Resources.qml: memory, swap and CPU, 4 px from each side, with 6 px before the swap and CPU items while they are
  // shown. Swap and CPU give way to a playing track's title (see resourceVisibility).
  //
  // Data comes through `Source`. An interval timer refreshes it; the owner disables polling when the bar is hidden.
  // refresh() also handles media title changes. The widget redraws only when the data changes.
  //
  // In the hella-shortened form of the bar the three items are always all shown and the widget fills its group
  // (`alwaysShowAllResources`, `Layout.fillWidth`).
  //
  // Placement: the first item of BarSlots::leftCenter, before the media widget.
  class ResourcesWidget : public InputArea {
  public:
    using Source = std::function<ResourcesData()>;

    static constexpr float kSideMargin = 4.0F;
    static constexpr float kLeadMargin = 6.0F;

    ResourcesWidget(const kit::Appearance& appearance, ResourcesOptions options, Source source);
    ResourcesWidget(kit::Appearance&&, ResourcesOptions, Source) = delete;
    ResourcesWidget(const kit::Appearance&&, ResourcesOptions, Source) = delete;

    void refresh();
    // Reads the source when updateIntervalMs has passed since the last read (always on the first call).
    void poll(std::chrono::steady_clock::time_point now);
    void setOptions(const ResourcesOptions& options);
    // The bar owner disables polling when its surface is hidden.
    void setPollingEnabled(bool enabled);
    [[nodiscard]] bool pollingEnabled() const noexcept { return m_pollingEnabled; }
    void setShortenedForm(ShortenedForm form);

    // Hook for the resources popup: the MouseArea's containsMouse (PopupTrigger), on hover or, with
    // bar.tooltips.clickToShow, while a left press is held. The popup shows while it is true.
    void setOnContainsMouseChanged(std::function<void(bool)> callback) {
      m_popupTrigger.setOnChanged(std::move(callback));
    }

    [[nodiscard]] const ResourcesData& data() const noexcept { return m_data; }
    [[nodiscard]] std::chrono::milliseconds updateInterval() const noexcept {
      return std::chrono::milliseconds(m_options.updateIntervalMs);
    }
    [[nodiscard]] ResourceItem& memory() noexcept { return *m_items[0]; }
    [[nodiscard]] ResourceItem& swap() noexcept { return *m_items[1]; }
    [[nodiscard]] ResourceItem& cpu() noexcept { return *m_items[2]; }
    [[nodiscard]] bool animating() const noexcept;

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    void apply();
    void armTimer();
    // Places the items from their current widths; returns the width the widget wants.
    float arrangeItems(Renderer& renderer);

    ResourcesOptions m_options;
    Source m_source;
    ResourcesData m_data;
    ShortenedForm m_form = ShortenedForm::None;
    bool m_loaded = false;
    std::optional<std::chrono::steady_clock::time_point> m_lastRead;
    bool m_pollingEnabled = true;
    Timer m_timer;
    std::array<ResourceItem*, 3> m_items{};
    PopupTrigger m_popupTrigger{*this};
  };

} // namespace ii::bar
