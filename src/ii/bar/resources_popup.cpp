#include "ii/bar/resources_popup.h"

#include "ii/bar/resources.h"
#include "ii/kit/popup_rows.h"
#include "ii/kit/translation.h"
#include "system/system_monitor_service.h"

#include <algorithm>
#include <chrono>

namespace ii::bar {

  namespace {

    using kit::PopupRowText;

    // The Row of sections and the spacing inside a section (header to rows, row to row).
    constexpr float kSectionSpacing = 12.0F;
    constexpr float kHeaderSpacing = 8.0F;
    constexpr float kRowSpacing = 4.0F;

    double kilobytes(std::uint64_t megabytes) noexcept { return static_cast<double>(megabytes) * 1024.0; }

    std::vector<PopupRowText> amounts(double usedKb, double freeKb, double totalKb) {
      return {
          PopupRowText{.icon = "clock_loader_60", .label = kit::tr("Used:"), .value = resourcesGbText(usedKb)},
          PopupRowText{.icon = "check_circle", .label = kit::tr("Free:"), .value = resourcesGbText(freeKb)},
          PopupRowText{.icon = "empty_dashboard", .label = kit::tr("Total:"), .value = resourcesGbText(totalKb)},
      };
    }

    // Row { spacing: 12 } of top-aligned columns.
    class SectionRow final : public Node {
    protected:
      void doLayout(Renderer& renderer) override {
        float x = 0.0F;
        float height = 0.0F;
        bool first = true;
        for (const auto& child : children()) {
          if (!child->visible()) {
            continue;
          }
          child->layout(renderer);
          if (!first) {
            x += kSectionSpacing;
          }
          first = false;
          child->setPosition(x, 0.0F);
          x += child->width();
          height = std::max(height, child->height());
        }
        setSize(x, height);
      }
    };

  } // namespace

  ResourcesPopupData resourcesPopupDataFrom(const SystemStats& stats) {
    ResourcesPopupData data;
    data.memoryTotalKb = kilobytes(stats.ramTotalMb);
    data.memoryFreeKb = kilobytes(stats.ramTotalMb >= stats.ramUsedMb ? stats.ramTotalMb - stats.ramUsedMb : 0);
    data.swapTotalKb = kilobytes(stats.swapTotalMb);
    data.swapFreeKb = kilobytes(stats.swapTotalMb >= stats.swapUsedMb ? stats.swapTotalMb - stats.swapUsedMb : 0);
    data.cpu = resourceReadingFrom(stats).cpu;
    return data;
  }

  ResourcesPopupData resourcesPopupDataFrom(const SystemMonitorService* monitor) {
    if (monitor == nullptr) {
      return {};
    }
    const SystemStats stats = monitor->latest();
    if (stats.sampledAt == std::chrono::steady_clock::time_point{}) {
      return {};
    }
    return resourcesPopupDataFrom(stats);
  }

  std::string resourcesGbText(double kilobytes) { return kit::toFixed(kilobytes / (1024.0 * 1024.0), 1) + " GB"; }

  std::array<ResourcesPopupSection, 3> resourcesPopupSections(const ResourcesPopupData& data) {
    return {
        ResourcesPopupSection{
            .icon = "memory",
            .title = "RAM",
            .rows = amounts(data.memoryUsedKb(), data.memoryFreeKb, data.memoryTotalKb),
        },
        ResourcesPopupSection{
            .icon = "swap_horiz",
            .title = "Swap",
            .rows = amounts(data.swapUsedKb(), data.swapFreeKb, data.swapTotalKb),
            .visible = data.swapTotalKb > 0.0,
        },
        ResourcesPopupSection{
            .icon = "planner_review",
            .title = "CPU",
            .rows = {
                PopupRowText{.icon = "bolt", .label = kit::tr("Load:"), .value = resourcePercentText(data.cpu) + "%"}
            },
        },
    };
  }

  std::unique_ptr<Node> makeResourcesPopup(const kit::Appearance& appearance, const ResourcesPopupData& data) {
    auto row = std::make_unique<SectionRow>();
    for (const ResourcesPopupSection& section : resourcesPopupSections(data)) {
      auto column = std::make_unique<kit::PopupColumn>(kHeaderSpacing, false);
      column->setVisible(section.visible);
      column->add(std::make_unique<kit::PopupHeaderRow>(appearance, section.icon, section.title));
      auto rows = std::make_unique<kit::PopupColumn>(kRowSpacing, false);
      for (const PopupRowText& text : section.rows) {
        rows->add(std::make_unique<kit::PopupValueRow>(appearance, text.icon, text.label, text.value));
      }
      column->add(std::move(rows));
      row->addChild(std::move(column));
    }
    return row;
  }

} // namespace ii::bar
