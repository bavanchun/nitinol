#pragma once

#include "ii/bar/clock_format.h"
#include "ii/kit/appearance.h"
#include "ii/kit/material_symbol.h"
#include "ii/kit/styled_text.h"
#include "render/scene/node.h"
#include "render/scene/rect_node.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace noctalia::core_bridge {
  class WeatherStore;
}

namespace ii::bar {

  // What WeatherPopup.qml reads of Weather.data, as the text it shows.
  struct WeatherPopupData {
    std::string city;
    std::string temp;
    std::string tempFeelsLike;
    std::string uv;
    std::string wind;
    std::string windDir;
    std::string precip;
    std::string humidity;
    std::string visib;
    std::string press;
    std::string sunrise;
    std::string sunset;
    // Weather.data.lastRefresh: DateTime.time + " • " + DateTime.date at the time of the answer.
    std::string lastRefresh;

    bool operator==(const WeatherPopupData&) const = default;
  };

  // The `time.*` formats Weather.qml stamps an answer with.
  struct WeatherStampFormats {
    std::string time = "hh:mm";      // time.format
    std::string date = "dd/MM/yyyy"; // time.dateWithYearFormat

    bool operator==(const WeatherStampFormats&) const = default;
  };

  // Weather.data.lastRefresh for an answer at `parts`; "0" (Weather.qml's seed) when there was none.
  [[nodiscard]] std::string weatherLastRefreshText(
      bool answered, const DateTimeParts& parts, const WeatherStampFormats& formats, const CalendarNames& names
  );

  // The store's last answer (Ready, or Stale with the previous answer). Before one, the fields keep Weather.qml's
  // seed of 0, except the temperatures, which show the bar's "--°" placeholder so the popup agrees with the bar.
  [[nodiscard]] WeatherPopupData weatherPopupDataFrom(
      const noctalia::core_bridge::WeatherStore& store, const WeatherStampFormats& formats, const CalendarNames& names
  );

  // A WeatherCard as the popup fills it: translated title, symbol and value.
  struct WeatherCardText {
    std::string title;
    std::string symbol;
    std::string value;

    bool operator==(const WeatherCardText&) const = default;
  };

  // The eight cards in grid order: UV index, wind, precipitation, humidity, visibility, pressure, sunrise, sunset.
  [[nodiscard]] std::array<WeatherCardText, 8> weatherPopupCards(const WeatherPopupData& data);
  // The line under the city: "24°C • Feels like 26°C".
  [[nodiscard]] std::string weatherPopupTempLine(const WeatherPopupData& data);
  // The footer: "Last refresh: 14:05 • 13/12/2026".
  [[nodiscard]] std::string weatherPopupFooter(const WeatherPopupData& data);

  // end-4 WeatherCard.qml: a small-rounded surface-container-high tile holding a row of an unfilled symbol (normal
  // size) and the title (smaller), and under it the value (small), each centred, 14 px in from every side. The
  // ColumnLayout overlaps the two rows by 10 px (spacing -10) and, filling the tile, gives each row half of the
  // padding as room above and below it.
  class WeatherCard : public Node {
  public:
    static constexpr float kPadding = 14.0F;
    static constexpr float kRowSpacing = -10.0F;
    // QtQuick.Layouts' default RowLayout spacing, between the symbol and the title.
    static constexpr float kTitleSpacing = 5.0F;

    WeatherCard(const kit::Appearance& appearance, const WeatherCardText& text);
    WeatherCard(kit::Appearance&&, const WeatherCardText&) = delete;
    WeatherCard(const kit::Appearance&&, const WeatherCardText&) = delete;

    // The width the grid gives the tile (uniform cell widths); at or below the implicit width the tile keeps that.
    void setCellWidth(float width);
    [[nodiscard]] float implicitWidth() const noexcept { return m_implicitWidth; }

    [[nodiscard]] const std::string& titleText() const noexcept { return m_title->text(); }
    [[nodiscard]] const std::string& valueText() const noexcept { return m_value->text(); }
    [[nodiscard]] const std::string& symbolName() const noexcept { return m_symbol->text(); }

  protected:
    void doLayout(Renderer& renderer) override;

  private:
    RectNode* m_background = nullptr;
    kit::MaterialSymbol* m_symbol = nullptr;
    kit::StyledText* m_title = nullptr;
    kit::StyledText* m_value = nullptr;
    float m_cellWidth = 0.0F;
    float m_implicitWidth = 0.0F;
  };

  // WeatherPopup.qml's content: the centred city header (location symbol and city, the temperatures under them),
  // the two-column grid of cards with uniform widths, 5 px apart, and the centred "Last refresh" footer, 5 px apart.
  [[nodiscard]] std::unique_ptr<Node> makeWeatherPopup(const kit::Appearance& appearance, const WeatherPopupData& data);

} // namespace ii::bar
