#pragma once

#include "ii/kit/appearance.h"
#include "ii/kit/popup_rows.h"
#include "render/scene/node.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

struct SystemStats;
class SystemMonitorService;

namespace ii::bar {

  // What ResourcesPopup.qml reads of ResourceUsage, in its units: kilobytes and a 0..1 CPU load. The defaults are
  // ResourceUsage.qml's before its first read (a total of 1 kB, nothing free).
  struct ResourcesPopupData {
    double memoryTotalKb = 1.0;
    double memoryFreeKb = 0.0;
    double swapTotalKb = 1.0;
    double swapFreeKb = 0.0;
    double cpu = 0.0;

    [[nodiscard]] double memoryUsedKb() const noexcept { return memoryTotalKb - memoryFreeKb; }
    [[nodiscard]] double swapUsedKb() const noexcept { return swapTotalKb - swapFreeKb; }
    bool operator==(const ResourcesPopupData&) const = default;
  };

  // The monitor's numbers (megabytes there; "free" is the available memory, as MemAvailable is in the QML).
  [[nodiscard]] ResourcesPopupData resourcesPopupDataFrom(const SystemStats& stats);
  // The latest sample; the defaults before the monitor has taken one, or without a monitor.
  [[nodiscard]] ResourcesPopupData resourcesPopupDataFrom(const SystemMonitorService* monitor);

  // ResourcesPopup.qml's formatKB: "7.8 GB".
  [[nodiscard]] std::string resourcesGbText(double kilobytes);

  // One column of the popup: a header and its value rows.
  struct ResourcesPopupSection {
    std::string icon;
    std::string title;
    std::vector<kit::PopupRowText> rows;
    bool visible = true;
  };

  // RAM (used, free, total), swap (the same, shown only with swap) and CPU (load).
  [[nodiscard]] std::array<ResourcesPopupSection, 3> resourcesPopupSections(const ResourcesPopupData& data);

  // ResourcesPopup.qml's content: the sections side by side, 12 px apart and top-aligned; in each the header and,
  // 8 px below, the rows 4 px apart at their own widths.
  [[nodiscard]] std::unique_ptr<Node>
  makeResourcesPopup(const kit::Appearance& appearance, const ResourcesPopupData& data);

} // namespace ii::bar
