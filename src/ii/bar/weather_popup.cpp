#include "ii/bar/weather_popup.h"

#include "core_bridge/weather_store.h"
#include "ii/bar/weather.h"
#include "ii/kit/popup_rows.h"
#include "ii/kit/tokens.h"
#include "ii/kit/translation.h"
#include "render/core/renderer.h"

#include <algorithm>
#include <chrono>

namespace ii::bar {

  namespace {

    using Store = noctalia::core_bridge::WeatherStore;

    // WeatherPopup.qml's ColumnLayout, its header's ColumnLayout and the header's RowLayout.
    constexpr float kSpacing = 5.0F;
    constexpr float kHeaderSpacing = 2.0F;
    constexpr float kCityRowSpacing = 6.0F;
    // The GridLayout of cards.
    constexpr int kColumns = 2;
    constexpr float kGridSpacing = 5.0F;

    // A field of Weather.data before the first answer: Weather.qml seeds every field with 0.
    std::string orSeed(const std::string& value) { return value.empty() ? std::string("0") : value; }

    std::unique_ptr<kit::StyledText> makeText(const kit::Appearance& appearance, std::string_view text, int size) {
      auto label = std::make_unique<kit::StyledText>(appearance);
      label->setColor(appearance.colors().colOnSurfaceVariant);
      label->setPixelSize(static_cast<float>(size));
      label->setText(text);
      return label;
    }

    // GridLayout { columns: 2; uniformCellWidths: true } of WeatherCards.
    class CardGrid final : public Node {
    protected:
      void doLayout(Renderer& renderer) override {
        float cell = 0.0F;
        float rowHeight = 0.0F;
        std::vector<WeatherCard*> cards;
        for (const auto& child : children()) {
          auto* card = dynamic_cast<WeatherCard*>(child.get());
          if (card == nullptr || !card->visible()) {
            continue;
          }
          card->setCellWidth(0.0F);
          card->layout(renderer);
          cell = std::max(cell, card->implicitWidth());
          rowHeight = std::max(rowHeight, card->height());
          cards.push_back(card);
        }
        const auto rows = static_cast<int>((cards.size() + kColumns - 1) / kColumns);
        for (std::size_t i = 0; i < cards.size(); ++i) {
          WeatherCard& card = *cards[i];
          card.setCellWidth(cell);
          card.layout(renderer);
          const auto column = static_cast<float>(i % kColumns);
          const auto row = static_cast<float>(i / kColumns);
          card.setPosition(
              column * (cell + kGridSpacing), row * (rowHeight + kGridSpacing) + (rowHeight - card.height()) / 2.0F
          );
        }
        const auto used = static_cast<float>(std::min<std::size_t>(cards.size(), kColumns));
        setSize(
            cards.empty() ? 0.0F : used * cell + (used - 1.0F) * kGridSpacing,
            rows == 0 ? 0.0F : static_cast<float>(rows) * rowHeight + static_cast<float>(rows - 1) * kGridSpacing
        );
      }
    };

  } // namespace

  std::string weatherLastRefreshText(
      bool answered, const DateTimeParts& parts, const WeatherStampFormats& formats, const CalendarNames& names
  ) {
    if (!answered) {
      return "0";
    }
    return formatDateTime(parts, formats.time, names) + " \xE2\x80\xA2 " + formatDateTime(parts, formats.date, names);
  }

  WeatherPopupData
  weatherPopupDataFrom(const Store& store, const WeatherStampFormats& formats, const CalendarNames& names) {
    // The same answers the bar item shows (weatherReadingFrom).
    const bool answered = store.status() == Store::Status::Ready || store.status() == Store::Status::Stale;
    const Store::Data empty;
    const Store::Data& data = answered ? store.data() : empty;
    const bool stamped = answered && store.fetchedUnix() != 0;
    DateTimeParts stamp;
    if (stamped) {
      stamp = localParts(std::chrono::system_clock::time_point(std::chrono::seconds(store.fetchedUnix())));
    }
    return WeatherPopupData{
        .city = orSeed(data.city),
        .temp = weatherTempText(WeatherReading{.temp = data.temp}),
        .tempFeelsLike = weatherTempText(WeatherReading{.temp = data.tempFeelsLike}),
        .uv = orSeed(data.uv),
        .wind = orSeed(data.wind),
        .windDir = orSeed(data.windDir),
        .precip = orSeed(data.precip),
        .humidity = orSeed(data.humidity),
        .visib = orSeed(data.visib),
        .press = orSeed(data.press),
        .sunrise = orSeed(data.sunrise),
        .sunset = orSeed(data.sunset),
        .lastRefresh = weatherLastRefreshText(stamped, stamp, formats, names),
    };
  }

  std::array<WeatherCardText, 8> weatherPopupCards(const WeatherPopupData& data) {
    return {
        WeatherCardText{.title = kit::tr("UV Index"), .symbol = "wb_sunny", .value = data.uv},
        WeatherCardText{.title = kit::tr("Wind"), .symbol = "air", .value = "(" + data.windDir + ") " + data.wind},
        WeatherCardText{.title = kit::tr("Precipitation"), .symbol = "rainy_light", .value = data.precip},
        WeatherCardText{.title = kit::tr("Humidity"), .symbol = "humidity_low", .value = data.humidity},
        WeatherCardText{.title = kit::tr("Visibility"), .symbol = "visibility", .value = data.visib},
        WeatherCardText{.title = kit::tr("Pressure"), .symbol = "readiness_score", .value = data.press},
        WeatherCardText{.title = kit::tr("Sunrise"), .symbol = "wb_twilight", .value = data.sunrise},
        WeatherCardText{.title = kit::tr("Sunset"), .symbol = "bedtime", .value = data.sunset},
    };
  }

  std::string weatherPopupTempLine(const WeatherPopupData& data) {
    return data.temp + " \xE2\x80\xA2 " + kit::trArgs("Feels like %1", {data.tempFeelsLike});
  }

  std::string weatherPopupFooter(const WeatherPopupData& data) {
    return kit::trArgs("Last refresh: %1", {data.lastRefresh});
  }

  WeatherCard::WeatherCard(const kit::Appearance& appearance, const WeatherCardText& text) {
    const Color& color = appearance.colors().colOnSurfaceVariant;
    m_background = static_cast<RectNode*>(addChild(std::make_unique<RectNode>()));
    RoundedRectStyle style;
    style.fill = appearance.colors().colSurfaceContainerHigh;
    style.radius = Radii(static_cast<float>(tokens::rounding::small));
    m_background->setStyle(style);

    auto symbol = std::make_unique<kit::MaterialSymbol>(text.symbol, static_cast<float>(tokens::font_px::normal), 0.0F);
    symbol->setColor(color);
    m_symbol = static_cast<kit::MaterialSymbol*>(addChild(std::move(symbol)));
    m_title = static_cast<kit::StyledText*>(addChild(makeText(appearance, text.title, tokens::font_px::smaller)));
    m_value = static_cast<kit::StyledText*>(addChild(makeText(appearance, text.value, tokens::font_px::small)));
  }

  void WeatherCard::setCellWidth(float width) {
    if (width != m_cellWidth) {
      m_cellWidth = width;
      markLayoutDirty();
    }
  }

  void WeatherCard::doLayout(Renderer& renderer) {
    const LayoutSize symbol = kit::symbolSize(renderer, *m_symbol);
    m_title->layout(renderer);
    m_value->layout(renderer);
    const float titleRowWidth = symbol.width + kTitleSpacing + m_title->width();
    const float titleRowHeight = std::max(symbol.height, m_title->height());
    const float columnWidth = std::max(titleRowWidth, m_value->width());
    const float columnHeight = titleRowHeight + kRowSpacing + m_value->height();

    m_implicitWidth = columnWidth + 2.0F * kPadding;
    const float width = std::max(m_implicitWidth, m_cellWidth);
    const float height = columnHeight + 2.0F * kPadding;
    setSize(width, height);
    m_background->setPosition(0.0F, 0.0F);
    m_background->setSize(width, height);

    // The ColumnLayout fills the tile; neither row can grow, so each row's cell takes half of the spare height and
    // the row sits in the middle of it.
    const float spare = kPadding;
    const float titleY = spare / 2.0F;
    const float titleX = (width - titleRowWidth) / 2.0F;
    kit::placeSymbol(renderer, *m_symbol, titleX, titleY + (titleRowHeight - symbol.height) / 2.0F);
    m_title->setPosition(titleX + symbol.width + kTitleSpacing, titleY + (titleRowHeight - m_title->height()) / 2.0F);
    const float valueY = titleRowHeight + spare + kRowSpacing + spare / 2.0F;
    m_value->setPosition((width - m_value->width()) / 2.0F, valueY);
  }

  std::unique_ptr<Node> makeWeatherPopup(const kit::Appearance& appearance, const WeatherPopupData& data) {
    using Align = kit::PopupColumn::Align;
    auto column = std::make_unique<kit::PopupColumn>(kSpacing, false);

    auto header = std::make_unique<kit::PopupColumn>(kHeaderSpacing, false);
    auto city = std::make_unique<kit::PopupHeaderRow>(appearance, "location_on", data.city);
    city->setSpacing(kCityRowSpacing);
    city->label().setFontWeight(FontWeight::Medium);
    header->add(std::move(city), Align::Center);
    header->add(makeText(appearance, weatherPopupTempLine(data), tokens::font_px::smaller));
    column->add(std::move(header), Align::Center);

    auto grid = std::make_unique<CardGrid>();
    for (const WeatherCardText& card : weatherPopupCards(data)) {
      grid->addChild(std::make_unique<WeatherCard>(appearance, card));
    }
    column->add(std::move(grid));

    auto footer = makeText(appearance, weatherPopupFooter(data), tokens::font_px::smaller);
    footer->setFontWeight(FontWeight::Medium);
    column->add(std::move(footer), Align::Center);
    return column;
  }

} // namespace ii::bar
