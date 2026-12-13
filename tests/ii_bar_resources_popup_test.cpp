// ResourcesPopup: the system monitor adapter, the GB and load texts, the sections (swap only with swap), and the
// content laid out and drawn for real.

#include "ii/bar/resources_popup.h"
#include "ii/kit/appearance.h"
#include "ii/kit/popup_rows.h"
#include "system/system_monitor_service.h"
#include "tests/ii_popup_test_support.h"
#include "tests/test_check.h"

#include <chrono>
#include <cstdio>
#include <memory>

namespace {

  using ii::bar::ResourcesPopupData;
  using ii::kit::Appearance;

  void textCase() {
    using ii::bar::resourcesGbText;
    TEST_CHECK(resourcesGbText(0.0) == "0.0 GB");
    TEST_CHECK(resourcesGbText(16.0 * 1024.0 * 1024.0) == "16.0 GB");
    TEST_CHECK(resourcesGbText(8'000'000.0) == "7.6 GB");
    // The QML's defaults before the first read: 1 kB total, nothing free.
    const ResourcesPopupData seed;
    TEST_NEAR(seed.memoryUsedKb(), 1.0, 0.0);
    TEST_CHECK(resourcesGbText(seed.memoryTotalKb) == "0.0 GB");
  }

  void adapterCase() {
    SystemStats stats;
    stats.ramTotalMb = 16 * 1024;
    stats.ramUsedMb = 6 * 1024 + 512;
    stats.swapTotalMb = 8 * 1024;
    stats.swapUsedMb = 1024;
    stats.cpuUsagePercent = 23.6;
    const ResourcesPopupData data = ii::bar::resourcesPopupDataFrom(stats);
    TEST_NEAR(data.memoryTotalKb, 16.0 * 1024.0 * 1024.0, 0.0);
    TEST_NEAR(data.memoryFreeKb, 9.5 * 1024.0 * 1024.0, 0.0);
    TEST_NEAR(data.memoryUsedKb(), 6.5 * 1024.0 * 1024.0, 0.0);
    TEST_NEAR(data.swapFreeKb, 7.0 * 1024.0 * 1024.0, 0.0);
    TEST_NEAR(data.cpu, 0.236, 1e-9);

    // No monitor, or none sampled yet: the defaults.
    TEST_CHECK(
        ii::bar::resourcesPopupDataFrom(static_cast<const SystemMonitorService*>(nullptr)) == ResourcesPopupData{}
    );
  }

  void sectionsCase() {
    const ResourcesPopupData data{
        .memoryTotalKb = 16.0 * 1024.0 * 1024.0,
        .memoryFreeKb = 9.5 * 1024.0 * 1024.0,
        .swapTotalKb = 8.0 * 1024.0 * 1024.0,
        .swapFreeKb = 7.0 * 1024.0 * 1024.0,
        .cpu = 0.236,
    };
    const auto sections = ii::bar::resourcesPopupSections(data);
    TEST_CHECK(sections[0].icon == "memory" && sections[0].title == "RAM");
    TEST_CHECK(sections[0].rows.size() == 3);
    TEST_CHECK(sections[0].rows[0].icon == "clock_loader_60" && sections[0].rows[0].label == "Used:");
    TEST_CHECK(sections[0].rows[0].value == "6.5 GB");
    TEST_CHECK(sections[0].rows[1].icon == "check_circle" && sections[0].rows[1].label == "Free:");
    TEST_CHECK(sections[0].rows[1].value == "9.5 GB");
    TEST_CHECK(sections[0].rows[2].icon == "empty_dashboard" && sections[0].rows[2].label == "Total:");
    TEST_CHECK(sections[0].rows[2].value == "16.0 GB");
    TEST_CHECK(sections[1].icon == "swap_horiz" && sections[1].title == "Swap" && sections[1].visible);
    TEST_CHECK(sections[1].rows[0].value == "1.0 GB");
    TEST_CHECK(sections[1].rows[1].value == "7.0 GB");
    TEST_CHECK(sections[1].rows[2].value == "8.0 GB");
    TEST_CHECK(sections[2].icon == "planner_review" && sections[2].title == "CPU");
    TEST_CHECK(sections[2].rows.size() == 1);
    TEST_CHECK(sections[2].rows[0].icon == "bolt" && sections[2].rows[0].label == "Load:");
    TEST_CHECK(sections[2].rows[0].value == "24%");

    // No swap: its column hides.
    ResourcesPopupData noSwap = data;
    noSwap.swapTotalKb = 0.0;
    noSwap.swapFreeKb = 0.0;
    TEST_CHECK(!ii::bar::resourcesPopupSections(noSwap)[1].visible);
  }

  void pixelCase(gl_test::Harness& harness) {
    const Appearance appearance;
    ResourcesPopupData data{
        .memoryTotalKb = 16.0 * 1024.0 * 1024.0,
        .memoryFreeKb = 9.5 * 1024.0 * 1024.0,
        .swapTotalKb = 8.0 * 1024.0 * 1024.0,
        .swapFreeKb = 7.0 * 1024.0 * 1024.0,
        .cpu = 0.5,
    };
    auto content = ii::bar::makeResourcesPopup(appearance, data);
    const gl_test::Image image = ii_popup_test::layoutAndRender(harness, *content);
    const auto& columns = content->children();
    TEST_CHECK(columns.size() == 3);
    // Side by side, 12 px apart, top-aligned; each has ink.
    float x = 0.0F;
    for (const auto& column : columns) {
      TEST_NEAR(column->x(), x, 0.01F);
      TEST_NEAR(column->y(), 0.0F, 0.0F);
      TEST_CHECK(ii_popup_test::alphaOver(image, *column) > 30.0F);
      x += column->width() + 12.0F;
    }
    // Header, 8 px, then the rows 4 px apart at their own widths.
    const auto& ram = columns[0]->children();
    TEST_CHECK(ram.size() == 2);
    TEST_NEAR(ram[1]->y(), ram[0]->height() + 8.0F, 0.01F);
    const auto& rows = ram[1]->children();
    TEST_CHECK(rows.size() == 3);
    TEST_NEAR(rows[1]->y(), rows[0]->height() + 4.0F, 0.01F);
    auto* used = dynamic_cast<ii::kit::PopupValueRow*>(rows[0].get());
    TEST_CHECK(used != nullptr && used->valueText() == "6.5 GB");
    TEST_NEAR(used->width(), used->implicitWidth(), 0.01F);
    // The CPU column is shorter than RAM's and starts at the top.
    TEST_CHECK(columns[2]->height() < columns[0]->height());

    // Without swap the CPU column moves next to RAM.
    data.swapTotalKb = 0.0;
    auto narrow = ii::bar::makeResourcesPopup(appearance, data);
    (void)ii_popup_test::layoutAndRender(harness, *narrow);
    TEST_CHECK(!narrow->children()[1]->visible());
    TEST_NEAR(narrow->children()[2]->x(), narrow->children()[0]->width() + 12.0F, 0.01F);
    TEST_CHECK(narrow->width() < content->width());
  }

} // namespace

// With end-4's fonts every row is 21 px (the 17 px symbol's line box; the 16 px header text is 21 and the 15 px
// texts 19), so a section is 21 + 8 + 3 x 21 + 2 x 4 = 100 px tall, as Qt lays ResourcesPopup out.
void qtSizeCase(gl_test::Harness& harness) {
  const Appearance appearance;
  const ResourcesPopupData data{
      .memoryTotalKb = 16.0 * 1024.0 * 1024.0,
      .memoryFreeKb = 9.5 * 1024.0 * 1024.0,
      .swapTotalKb = 8.0 * 1024.0 * 1024.0,
      .swapFreeKb = 7.0 * 1024.0 * 1024.0,
      .cpu = 0.5,
  };
  auto content = ii::bar::makeResourcesPopup(appearance, data);
  ii_popup_test::layoutAndRender(harness, *content);
  const auto& columns = content->children();
  TEST_CHECK(columns.size() == 3);
  const auto& ram = columns[0]->children();
  TEST_NEAR(ram[0]->height(), 21.0F, 0.0F);
  TEST_NEAR(ram[1]->height(), 3.0F * 21.0F + 2.0F * 4.0F, 0.0F);
  TEST_NEAR(content->height(), 100.0F, 0.0F);
}

int main() {
  textCase();
  adapterCase();
  sectionsCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  pixelCase(harness);
  if (ii_test::fontInstalled(Appearance().fonts().main) && ii_test::fontInstalled("Material Symbols Rounded")) {
    qtSizeCase(harness);
  } else {
    std::fprintf(stderr, "skipping Qt size checks: end-4's fonts are not installed\n");
  }
  return 0;
}
