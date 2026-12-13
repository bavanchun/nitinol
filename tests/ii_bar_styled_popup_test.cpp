// The shared pieces of the bar popups: JavaScript's toFixed, StyledPopupHeaderRow and StyledPopupValueRow, and the
// ColumnLayout / Column stacks, laid out and drawn for real.

#include "ii/kit/appearance.h"
#include "ii/kit/popup_rows.h"
#include "tests/ii_popup_test_support.h"
#include "tests/test_check.h"

#include <cmath>
#include <limits>
#include <memory>

namespace {

  using ii::kit::Appearance;
  using ii::kit::PopupColumn;
  using ii::kit::PopupHeaderRow;
  using ii::kit::PopupValueRow;

  void toFixedCase() {
    using ii::kit::toFixed;
    TEST_CHECK(toFixed(12.345678, 2) == "12.35");
    TEST_CHECK(toFixed(0.0, 2) == "0.00");
    TEST_CHECK(toFixed(7.84, 1) == "7.8");
    TEST_CHECK(toFixed(91.0, 1) == "91.0");
    // An exact binary tie goes up, where printf would round it to even.
    TEST_CHECK(toFixed(0.125, 2) == "0.13");
    TEST_CHECK(toFixed(2.5, 0) == "3");
    TEST_CHECK(toFixed(0.5, 0) == "1");
    // 1.005 is just below the tie in binary, so it rounds down as JavaScript does.
    TEST_CHECK(toFixed(1.005, 2) == "1.00");
    // The sign stays even when the digits round to zero.
    TEST_CHECK(toFixed(-0.001, 2) == "-0.00");
    TEST_CHECK(toFixed(-1.25, 1) == "-1.3");
    TEST_CHECK(toFixed(std::numeric_limits<double>::quiet_NaN(), 2) == "NaN");
    TEST_CHECK(toFixed(std::numeric_limits<double>::infinity(), 1) == "Infinity");
  }

  void rowsCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);

    PopupHeaderRow header(appearance, "battery_android_full", "Battery");
    header.layout(renderer);
    TEST_CHECK(header.labelText() == "Battery");
    TEST_CHECK(header.label().font().weight == FontWeight::SemiBold);
    TEST_NEAR(header.label().fontSize(), 16.0F, 0.0F);
    TEST_NEAR(header.icon().fontSize(), 17.0F, 0.0F);
    TEST_NEAR(header.icon().fill(), 0.0F, 0.0F);
    // The label starts 5 px after the symbol and the row is as wide as both.
    TEST_NEAR(header.width(), header.label().x() + header.label().width(), 0.01F);
    TEST_CHECK(header.label().x() > PopupHeaderRow::kSpacing);
    const float labelX = header.label().x();
    header.setSpacing(6.0F);
    header.layout(renderer);
    TEST_NEAR(header.label().x(), labelX + 1.0F, 0.01F);

    // A value row keeps its own width until a ColumnLayout stretches it; the value then sits at the right end.
    PopupValueRow row(appearance, "heart_check", "Health:", "91.0%");
    row.layout(renderer);
    const float own = row.width();
    TEST_NEAR(row.implicitWidth(), own, 0.01F);
    TEST_NEAR(row.value().x() + row.value().width(), own, 0.01F);
    row.setFillWidth(own + 50.0F);
    row.layout(renderer);
    TEST_NEAR(row.width(), own + 50.0F, 0.01F);
    TEST_NEAR(row.value().x() + row.value().width(), own + 50.0F, 0.01F);
    TEST_NEAR(row.implicitWidth(), own, 0.01F);
    // Narrower than its content it keeps its own width.
    row.setFillWidth(10.0F);
    row.layout(renderer);
    TEST_NEAR(row.width(), own, 0.01F);

    // An empty value is not shown and takes no room.
    PopupValueRow bare(appearance, "checklist", "To Do:", "");
    bare.layout(renderer);
    TEST_CHECK(!bare.value().visible());
    TEST_CHECK(bare.width() < own);
  }

  void columnCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);

    // ColumnLayout: rows fill the widest child; the header keeps its width.
    PopupColumn layout(4.0F, true);
    auto* header =
        layout.add(std::make_unique<PopupHeaderRow>(appearance, "calendar_month", "Saturday, December 13, 2026"));
    auto* row = layout.add(std::make_unique<PopupValueRow>(appearance, "timelapse", "System uptime:", "2h, 5m"));
    auto* hidden = layout.add(std::make_unique<PopupValueRow>(appearance, "bolt", "Hidden:", "x"));
    hidden->setVisible(false);
    auto* last = layout.add(std::make_unique<PopupValueRow>(appearance, "bolt", "Load:", "3%"));
    layout.layout(renderer);
    TEST_NEAR(layout.width(), header->width(), 0.01F);
    TEST_NEAR(row->width(), layout.width(), 0.01F);
    TEST_NEAR(last->width(), layout.width(), 0.01F);
    TEST_NEAR(row->y(), header->height() + 4.0F, 0.01F);
    // The hidden row takes no room.
    TEST_NEAR(last->y(), row->y() + row->height() + 4.0F, 0.01F);
    TEST_NEAR(layout.height(), last->y() + last->height(), 0.01F);

    // Column: nothing stretches; a centred child sits in the middle.
    PopupColumn plain(8.0F, false);
    auto* wide = plain.add(std::make_unique<PopupHeaderRow>(appearance, "memory", "A much longer header"));
    auto* narrow = plain.add(std::make_unique<PopupValueRow>(appearance, "bolt", "Load:", "3%"));
    auto* centred =
        plain.add(std::make_unique<PopupValueRow>(appearance, "bolt", "Load:", "3%"), PopupColumn::Align::Center);
    plain.layout(renderer);
    TEST_CHECK(narrow->width() < wide->width());
    TEST_NEAR(narrow->x(), 0.0F, 0.0F);
    TEST_NEAR(centred->x(), (plain.width() - centred->width()) / 2.0F, 0.01F);
    TEST_NEAR(narrow->y(), wide->height() + 8.0F, 0.01F);
  }

  void pixelCase(gl_test::Harness& harness) {
    const Appearance appearance;
    PopupColumn column(4.0F, true);
    auto* header =
        column.add(std::make_unique<PopupHeaderRow>(appearance, "battery_android_full", "Battery Battery Battery"));
    auto* row = column.add(std::make_unique<PopupValueRow>(appearance, "heart_check", "Health:", "91.0%"));
    const gl_test::Image image = ii_popup_test::layoutAndRender(harness, column);
    TEST_CHECK(ii_popup_test::alphaOver(image, *header) > 30.0F);
    // The value is drawn at the right end of the stretched row and nothing between label and value.
    const float valueX = row->value().x();
    const Node& label = *row->children()[1];
    const float labelEnd = label.x() + label.width();
    TEST_CHECK(valueX > labelEnd + 20.0F);
    TEST_CHECK(ii_popup_test::alphaIn(image, valueX, row->y(), row->width(), row->y() + row->height()) > 10.0F);
    TEST_NEAR(
        ii_popup_test::alphaIn(image, labelEnd + 2.0F, row->y(), valueX - 2.0F, row->y() + row->height()), 0.0F, 0.5F
    );
    // In the on-surface-variant colour.
    const Color expected = appearance.colors().colOnSurfaceVariant;
    bool found = false;
    for (std::uint32_t y = 0; y < image.height && !found; ++y) {
      for (std::uint32_t x = static_cast<std::uint32_t>(valueX); x < image.width && !found; ++x) {
        const gl_test::Pixel p = image.at(x, y);
        if (p.a > 0.98F) {
          found = gl_test::near(p.r, expected.r, 0.05F)
              && gl_test::near(p.g, expected.g, 0.05F)
              && gl_test::near(p.b, expected.b, 0.05F);
        }
      }
    }
    TEST_CHECK(found);
  }

} // namespace

int main() {
  toFixedCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  rowsCase(harness);
  columnCase(harness);
  pixelCase(harness);
  return 0;
}
