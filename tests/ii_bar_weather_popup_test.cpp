// WeatherPopup and WeatherCard: the last-refresh stamp, the store adapter before an answer, the header, card and
// footer texts, and the cards, grid and content laid out and drawn for real.

#include "core_bridge/weather_store.h"
#include "ii/bar/clock_format.h"
#include "ii/bar/weather_popup.h"
#include "ii/kit/appearance.h"
#include "ii/kit/popup_rows.h"
#include "render/scene/rect_node.h"
#include "tests/ii_popup_test_support.h"
#include "tests/test_check.h"

#include <memory>
#include <string>

namespace {

  using ii::bar::WeatherCard;
  using ii::bar::WeatherCardText;
  using ii::bar::WeatherPopupData;
  using ii::kit::Appearance;

  WeatherPopupData sample() {
    return WeatherPopupData{
        .city = "Hanoi",
        .temp = "24°C",
        .tempFeelsLike = "26°C",
        .uv = "5",
        .wind = "11 km/h",
        .windDir = "NE",
        .precip = "0.1 mm",
        .humidity = "78%",
        .visib = "10 km",
        .press = "1012 hPa",
        .sunrise = "06:21 AM",
        .sunset = "05:17 PM",
        .lastRefresh = "14:05 • 13/12/2026",
    };
  }

  void stampCase() {
    const ii::bar::DateTimeParts parts{.year = 2026, .month = 12, .day = 13, .weekday = 6, .hour = 14, .minute = 5};
    const auto names = ii::bar::CalendarNames::english();
    TEST_CHECK(ii::bar::weatherLastRefreshText(true, parts, {}, names) == "14:05 • 13/12/2026");
    TEST_CHECK(
        ii::bar::weatherLastRefreshText(true, parts, {.time = "h:mm AP", .date = "yyyy-MM-dd"}, names)
        == "2:05 PM • 2026-12-13"
    );
    // Before an answer Weather.qml shows its seed.
    TEST_CHECK(ii::bar::weatherLastRefreshText(false, parts, {}, names) == "0");

    // A store without an answer: the seeds, and the bar's placeholder for the temperatures.
    const noctalia::core_bridge::WeatherStore closed;
    const WeatherPopupData data = ii::bar::weatherPopupDataFrom(closed, {}, names);
    TEST_CHECK(data.city == "0");
    TEST_CHECK(data.temp == "--°" && data.tempFeelsLike == "--°");
    TEST_CHECK(data.uv == "0" && data.wind == "0" && data.windDir == "0" && data.sunset == "0");
    TEST_CHECK(data.lastRefresh == "0");
  }

  void textCase() {
    const WeatherPopupData data = sample();
    TEST_CHECK(ii::bar::weatherPopupTempLine(data) == "24°C • Feels like 26°C");
    TEST_CHECK(ii::bar::weatherPopupFooter(data) == "Last refresh: 14:05 • 13/12/2026");
    const auto cards = ii::bar::weatherPopupCards(data);
    const WeatherCardText expected[] = {
        {.title = "UV Index", .symbol = "wb_sunny", .value = "5"},
        {.title = "Wind", .symbol = "air", .value = "(NE) 11 km/h"},
        {.title = "Precipitation", .symbol = "rainy_light", .value = "0.1 mm"},
        {.title = "Humidity", .symbol = "humidity_low", .value = "78%"},
        {.title = "Visibility", .symbol = "visibility", .value = "10 km"},
        {.title = "Pressure", .symbol = "readiness_score", .value = "1012 hPa"},
        {.title = "Sunrise", .symbol = "wb_twilight", .value = "06:21 AM"},
        {.title = "Sunset", .symbol = "bedtime", .value = "05:17 PM"},
    };
    for (std::size_t i = 0; i < cards.size(); ++i) {
      TEST_CHECK(cards[i] == expected[i]);
    }
  }

  void cardCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);
    // On the popup's card colour, as in the popup: the tile's translucent colour composes to surface container high.
    Node root;
    auto* backdrop = static_cast<RectNode*>(root.addChild(std::make_unique<RectNode>()));
    RoundedRectStyle backdropStyle;
    backdropStyle.fill = appearance.m3colors().surfaceContainer;
    backdrop->setStyle(backdropStyle);
    auto* card = static_cast<WeatherCard*>(root.addChild(
        std::make_unique<WeatherCard>(
            appearance, WeatherCardText{.title = "Humidity", .symbol = "humidity_low", .value = "78%"}
        )
    ));
    card->layout(renderer);
    root.setSize(card->width(), card->height());
    backdrop->setSize(card->width(), card->height());
    const gl_test::Image image = harness.render(root, card->width(), card->height(), 1.0F);
    TEST_CHECK(card->titleText() == "Humidity" && card->valueText() == "78%" && card->symbolName() == "humidity_low");
    // 14 px of padding around the column.
    TEST_CHECK(card->width() > 2.0F * WeatherCard::kPadding + 40.0F);
    TEST_NEAR(card->implicitWidth(), card->width(), 0.01F);

    // The tile is the surface container high colour with rounded (small, 12 px) corners.
    const Color high = appearance.m3colors().surfaceContainerHigh;
    const Color low = appearance.m3colors().surfaceContainer;
    const gl_test::Pixel inside = image.at(3, static_cast<std::uint32_t>(card->height() / 2.0F));
    TEST_NEAR(inside.a, 1.0F, 0.02F);
    TEST_NEAR(inside.r, high.r, 0.02F);
    TEST_NEAR(inside.g, high.g, 0.02F);
    TEST_NEAR(inside.b, high.b, 0.02F);
    // The corner shows the backdrop only.
    const gl_test::Pixel corner = image.at(0, 0);
    TEST_NEAR(corner.r, low.r, 0.02F);

    // A wider grid cell widens the tile and keeps the texts centred.
    const float own = card->width();
    card->setCellWidth(own + 40.0F);
    card->layout(renderer);
    TEST_NEAR(card->width(), own + 40.0F, 0.01F);
    const auto& children = card->children();
    const Node& value = *children.back();
    TEST_NEAR(value.x() + value.width() / 2.0F, card->width() / 2.0F, 0.6F);
    // The ColumnLayout fills the tile: each row's cell gets half of the 28 px spare height and the row sits in its
    // middle; the value's cell starts 10 px (spacing -10) before the title's cell ends.
    const Node& title = *children[2];
    const float half = WeatherCard::kPadding / 2.0F;
    const float titleRow = 2.0F * (title.y() + title.height() / 2.0F - half);
    TEST_NEAR(value.y(), titleRow + WeatherCard::kPadding + WeatherCard::kRowSpacing + half, 0.01F);
    TEST_CHECK(value.y() + value.height() < card->height());
  }

  void popupCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto content = ii::bar::makeWeatherPopup(appearance, sample());
    const gl_test::Image image = ii_popup_test::layoutAndRender(harness, *content);
    const auto& parts = content->children();
    TEST_CHECK(parts.size() == 3);
    const Node& header = *parts[0];
    const Node& grid = *parts[1];
    const Node& footer = *parts[2];

    // Header and footer centred over the grid, 5 px apart.
    TEST_NEAR(header.x() + header.width() / 2.0F, content->width() / 2.0F, 0.6F);
    TEST_NEAR(footer.x() + footer.width() / 2.0F, content->width() / 2.0F, 0.6F);
    TEST_NEAR(grid.y(), header.height() + 5.0F, 0.01F);
    TEST_NEAR(footer.y(), grid.y() + grid.height() + 5.0F, 0.01F);

    // Eight cards in two columns of equal width, 5 px apart.
    const auto& cards = grid.children();
    TEST_CHECK(cards.size() == 8);
    const float cell = cards[0]->width();
    for (std::size_t i = 0; i < cards.size(); ++i) {
      TEST_NEAR(cards[i]->width(), cell, 0.01F);
      TEST_NEAR(cards[i]->x(), (i % 2 == 0) ? 0.0F : cell + 5.0F, 0.01F);
      TEST_CHECK(ii_popup_test::alphaOver(image, *cards[i]) > 100.0F);
    }
    TEST_NEAR(cards[2]->y(), cards[0]->height() + 5.0F, 0.01F);
    TEST_NEAR(grid.width(), 2.0F * cell + 5.0F, 0.01F);
    TEST_NEAR(grid.height(), 4.0F * cards[0]->height() + 15.0F, 0.01F);
    // The cards keep their data in grid order.
    auto* wind = dynamic_cast<WeatherCard*>(cards[1].get());
    TEST_CHECK(wind != nullptr && wind->valueText() == "(NE) 11 km/h");

    // The city row centred inside the header; the temperature line left-aligned under it.
    const auto& headerParts = header.children();
    auto* city = dynamic_cast<ii::kit::PopupHeaderRow*>(headerParts[0].get());
    TEST_CHECK(city != nullptr && city->labelText() == "Hanoi");
    TEST_CHECK(city->label().font().weight == FontWeight::Medium);
    TEST_NEAR(headerParts[1]->x(), 0.0F, 0.0F);
    TEST_NEAR(headerParts[1]->y(), city->height() + 2.0F, 0.01F);
    TEST_CHECK(ii_popup_test::alphaOver(image, header) > 30.0F);
    TEST_CHECK(ii_popup_test::alphaOver(image, footer) > 30.0F);
  }

} // namespace

int main() {
  stampCase();
  textCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  cardCase(harness);
  popupCase(harness);
  return 0;
}
