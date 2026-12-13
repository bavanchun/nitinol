// The golden-capture geometry lines: the opt-in switch, the line format, and that a widget is written only when its
// rect changes, in output coordinates, and again after it was hidden.

#include "ii/bar/golden_geometry.h"
#include "render/scene/node.h"
#include "tests/test_check.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace {

  using ii::bar::GoldenGeometryLog;

  void switchCase() {
    TEST_CHECK(ii::bar::goldenGeometryRequested("1"));
    TEST_CHECK(!ii::bar::goldenGeometryRequested(nullptr));
    TEST_CHECK(!ii::bar::goldenGeometryRequested(""));
    TEST_CHECK(!ii::bar::goldenGeometryRequested("0"));
    TEST_CHECK(!ii::bar::goldenGeometryRequested("true"));
  }

  void lineCase() {
    TEST_CHECK(
        ii::bar::goldenGeometryLine("resources", 53.0F, 0.0F, 152.0F, 40.0F) == "NITINOL_GEOM resources 53 0 152 40"
    );
    // Half up, as Math.round: 0.5 -> 1, -0.5 -> 0, 2.49 -> 2.
    TEST_CHECK(ii::bar::goldenGeometryLine("clock", 0.5F, -0.5F, 2.49F, 39.5F) == "NITINOL_GEOM clock 1 0 2 40");
  }

  void logCase() {
    std::vector<std::string> lines;
    GoldenGeometryLog log([&](std::string_view line) { lines.emplace_back(line); });

    Node root;
    auto* group = root.addChild(std::make_unique<Node>());
    group->setPosition(100.0F, 4.0F);
    auto* widget = group->addChild(std::make_unique<Node>());
    widget->setPosition(10.0F, 0.0F);
    widget->setSize(50.0F, 32.0F);
    auto* other = root.addChild(std::make_unique<Node>());
    other->setSize(20.0F, 40.0F);

    const std::array<GoldenGeometryLog::Item, 3> items{{
        {.name = "resources", .node = widget},
        {.name = "clock", .node = other},
        {.name = "battery", .node = nullptr},
    }};

    // First report: both shown widgets, offset by the scene's origin on the output.
    log.report(items, 0.0F, 1000.0F);
    TEST_CHECK(lines.size() == 2);
    TEST_CHECK(lines[0] == "NITINOL_GEOM resources 110 1004 50 32");
    TEST_CHECK(lines[1] == "NITINOL_GEOM clock 0 1000 20 40");

    // Nothing moved: nothing written.
    log.report(items, 0.0F, 1000.0F);
    TEST_CHECK(lines.size() == 2);

    // A parent moves: only the widget under it is written.
    group->setPosition(120.0F, 4.0F);
    log.report(items, 0.0F, 1000.0F);
    TEST_CHECK(lines.size() == 3);
    TEST_CHECK(lines[2] == "NITINOL_GEOM resources 130 1004 50 32");

    // Hidden through an ancestor: skipped, and written again once shown even at the same rect.
    group->setVisible(false);
    log.report(items, 0.0F, 1000.0F);
    TEST_CHECK(lines.size() == 3);
    group->setVisible(true);
    log.report(items, 0.0F, 1000.0F);
    TEST_CHECK(lines.size() == 4);
    TEST_CHECK(lines[3] == "NITINOL_GEOM resources 130 1004 50 32");

    // A resize is a change too.
    other->setSize(24.0F, 40.0F);
    log.report(items, 0.0F, 1000.0F);
    TEST_CHECK(lines.size() == 5);
    TEST_CHECK(lines[4] == "NITINOL_GEOM clock 0 1000 24 40");
  }

  void qmlHeightCase() {
    std::vector<std::string> lines;
    GoldenGeometryLog log([&](std::string_view line) { lines.emplace_back(line); });
    Node root;
    auto* slot = root.addChild(std::make_unique<Node>());
    slot->setPosition(146.0F, 5.0F);
    slot->setSize(164.0F, 30.0F);
    // A 40 px QML item centred on a 30 px slot: 5 px above and below.
    const std::array<GoldenGeometryLog::Item, 1> items{{{.name = "resources", .node = slot, .height = 40.0F}}};
    log.report(items, 0.0F, 0.0F);
    TEST_CHECK(lines.size() == 1 && lines[0] == "NITINOL_GEOM resources 146 0 164 40");
  }

} // namespace

int main() {
  switchCase();
  lineCase();
  logCase();
  qmlHeightCase();
  return 0;
}
