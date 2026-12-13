#pragma once

#include "ii/bar/popup_trigger.h"
#include "ii/kit/appearance.h"
#include "ii/kit/material_symbol.h"
#include "ii/kit/styled_text.h"
#include "render/scene/input_area.h"

#include <functional>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <string_view>

class Renderer;

namespace noctalia::core_bridge {
  class WeatherStore;
}

namespace ii::bar {

  // The keys of config.json that shape the weather item of BarContent.qml and WeatherBar.qml.
  struct WeatherOptions {
    // bar.weather.enable: the item (and its group) is there at all.
    bool enable = false;
    // !bar.tooltips.clickToShow: hovering opens the popup; otherwise holding a left press on the widget does.
    bool hoverPopup = true;

    [[nodiscard]] static WeatherOptions fromJson(const nlohmann::json& root);
    bool operator==(const WeatherOptions&) const = default;
  };

  // What WeatherBar.qml reads of Weather.data: the condition code and the temperature text ("24°C").
  struct WeatherReading {
    std::string code;
    std::string temp;

    bool operator==(const WeatherReading&) const = default;
  };

  // Icons.getWeatherIcon with WeatherBar.qml's fallback: the Material symbol of a wttr.in condition code, "cloud"
  // for a code the map does not know.
  [[nodiscard]] const char* weatherIconFor(std::string_view code) noexcept;
  // `Weather.data?.temp ?? "--°"`. Weather.qml starts from a temperature of 0 before its first answer; the store has
  // no number then, so the placeholder shows instead.
  [[nodiscard]] std::string weatherTempText(const WeatherReading& reading);

  // The data of the Rust weather service, once it has some (Ready, or Stale with the last answer); empty otherwise.
  [[nodiscard]] WeatherReading weatherReadingFrom(const noctalia::core_bridge::WeatherStore& store);

  // WeatherBar.qml: the condition symbol (17 px) and the temperature (15 px), both in the layer 1 text colour, 10 px
  // from each side, as tall as the bar.
  //
  // A right press asks for fresh data (Weather.getData() and the "Refreshing" notification, through setOnRefresh).
  // The QML hands that press on (`mouse.accepted = false`) to the right side's area, which only acts on the left
  // button, so here both buttons simply stop at the widget. Handing it on still counts for the popup: with
  // bar.tooltips.clickToShow a right press does not open it (PopupTrigger).
  //
  // refresh() reads the source (call it when the weather store changed); the widget redraws only when the reading
  // differs from the last.
  //
  // Placement: alone in a BarGroup at the left end of BarSlots::right, 4 px in (BarContent.qml's weather Loader),
  // only while bar.weather.enable is set.
  class WeatherBar : public InputArea {
  public:
    using Source = std::function<WeatherReading()>;

    static constexpr float kSidePadding = 10.0F;
    // QtQuick.Layouts' default RowLayout spacing.
    static constexpr float kSpacing = 5.0F;

    WeatherBar(const kit::Appearance& appearance, WeatherOptions options, Source source);
    WeatherBar(kit::Appearance&&, WeatherOptions, Source) = delete;
    WeatherBar(const kit::Appearance&&, WeatherOptions, Source) = delete;

    void refresh();
    void setOptions(const WeatherOptions& options);

    void setOnRefresh(std::function<void()> action) { m_onRefresh = std::move(action); }
    // Hook for the weather popup: the MouseArea's containsMouse (PopupTrigger). The popup shows while it is true.
    void setOnContainsMouseChanged(std::function<void(bool)> callback) {
      m_popupTrigger.setOnChanged(std::move(callback));
    }

    [[nodiscard]] const WeatherReading& reading() const noexcept { return m_reading; }
    [[nodiscard]] const std::string& iconName() const noexcept { return m_icon->text(); }
    [[nodiscard]] const std::string& tempText() const noexcept { return m_temp->text(); }

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    void apply();
    // Places the symbol and the text; returns the widget's width.
    float place(Renderer& renderer, float height);

    WeatherOptions m_options;
    Source m_source;
    WeatherReading m_reading;
    bool m_loaded = false;
    kit::MaterialSymbol* m_icon = nullptr;
    kit::StyledText* m_temp = nullptr;
    std::function<void()> m_onRefresh;
    PopupTrigger m_popupTrigger;
  };

} // namespace ii::bar
