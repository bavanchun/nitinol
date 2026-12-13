#include "ii/bar/weather.h"

#include "core_bridge/weather_store.h"
#include "ii/bar/option_reader.h"
#include "ii/kit/tokens.h"
#include "render/core/renderer.h"

#include <algorithm>
#include <array>
#include <linux/input-event-codes.h>
#include <memory>
#include <utility>

namespace ii::bar {

  namespace {

    struct WeatherIcon {
      std::string_view code;
      const char* icon;
    };

    // Icons.qml's weatherIconMap.
    constexpr std::array<WeatherIcon, 48> kWeatherIcons{{
        {"113", "clear_day"},      {"116", "partly_cloudy_day"},
        {"119", "cloud"},          {"122", "cloud"},
        {"143", "foggy"},          {"176", "rainy"},
        {"179", "rainy"},          {"182", "rainy"},
        {"185", "rainy"},          {"200", "thunderstorm"},
        {"227", "cloudy_snowing"}, {"230", "snowing_heavy"},
        {"248", "foggy"},          {"260", "foggy"},
        {"263", "rainy"},          {"266", "rainy"},
        {"281", "rainy"},          {"284", "rainy"},
        {"293", "rainy"},          {"296", "rainy"},
        {"299", "rainy"},          {"302", "weather_hail"},
        {"305", "rainy"},          {"308", "weather_hail"},
        {"311", "rainy"},          {"314", "rainy"},
        {"317", "rainy"},          {"320", "cloudy_snowing"},
        {"323", "cloudy_snowing"}, {"326", "cloudy_snowing"},
        {"329", "snowing_heavy"},  {"332", "snowing_heavy"},
        {"335", "snowing"},        {"338", "snowing_heavy"},
        {"350", "rainy"},          {"353", "rainy"},
        {"356", "rainy"},          {"359", "weather_hail"},
        {"362", "rainy"},          {"365", "rainy"},
        {"368", "cloudy_snowing"}, {"371", "snowing"},
        {"374", "rainy"},          {"377", "rainy"},
        {"386", "thunderstorm"},   {"389", "thunderstorm"},
        {"392", "thunderstorm"},   {"395", "snowing"},
    }};

    constexpr const char* kFallbackIcon = "cloud";
    constexpr const char* kNoTemperature = "--°";

  } // namespace

  WeatherOptions WeatherOptions::fromJson(const nlohmann::json& root) {
    WeatherOptions options;
    options.enable = option_reader::readBool(root, "/bar/weather/enable", options.enable);
    options.hoverPopup = !option_reader::readBool(root, "/bar/tooltips/clickToShow", !options.hoverPopup);
    return options;
  }

  const char* weatherIconFor(std::string_view code) noexcept {
    const auto it = std::ranges::find(kWeatherIcons, code, &WeatherIcon::code);
    return it != kWeatherIcons.end() ? it->icon : kFallbackIcon;
  }

  std::string weatherTempText(const WeatherReading& reading) {
    return reading.temp.empty() ? std::string(kNoTemperature) : reading.temp;
  }

  WeatherReading weatherReadingFrom(const noctalia::core_bridge::WeatherStore& store) {
    using Status = noctalia::core_bridge::WeatherStore::Status;
    if (store.status() != Status::Ready && store.status() != Status::Stale) {
      return {};
    }
    return WeatherReading{.code = store.data().wCode, .temp = store.data().temp};
  }

  WeatherBar::WeatherBar(const kit::Appearance& appearance, WeatherOptions options, Source source)
      : m_options(options), m_source(std::move(source)),
        // The right press refreshes and is handed on, WeatherBar.qml's `mouse.accepted = false`.
        m_popupTrigger(
            *this,
            [this](const PointerData& data) {
              if (data.pressed && data.button == BTN_RIGHT && m_onRefresh) {
                m_onRefresh();
              }
            },
            buttonMask(BTN_RIGHT)
        ) {
    setSize(2.0F * kSidePadding, tokens::sizes::baseBarHeight);
    setAcceptedButtons(buttonMask({BTN_LEFT, BTN_RIGHT}));
    m_popupTrigger.setHoverEnabled(m_options.hoverPopup);

    const Color& color = appearance.colors().colOnLayer1;
    auto icon = std::make_unique<kit::MaterialSymbol>(kFallbackIcon, static_cast<float>(tokens::font_px::large), 0.0F);
    icon->setColor(color);
    icon->setHitTestVisible(false);
    m_icon = static_cast<kit::MaterialSymbol*>(addChild(std::move(icon)));

    auto temp = std::make_unique<kit::StyledText>(appearance);
    temp->setPixelSize(static_cast<float>(tokens::font_px::small));
    temp->setColor(color);
    temp->setMaxLines(1);
    temp->setHitTestVisible(false);
    m_temp = static_cast<kit::StyledText*>(addChild(std::move(temp)));

    refresh();
  }

  void WeatherBar::refresh() {
    WeatherReading next = m_source ? m_source() : WeatherReading{};
    if (m_loaded && next == m_reading) {
      return;
    }
    m_loaded = true;
    m_reading = std::move(next);
    apply();
  }

  void WeatherBar::setOptions(const WeatherOptions& options) {
    m_options = options;
    m_popupTrigger.setHoverEnabled(m_options.hoverPopup);
  }

  void WeatherBar::apply() {
    const bool iconChanged = m_icon->text() != weatherIconFor(m_reading.code);
    if (iconChanged) {
      m_icon->setText(weatherIconFor(m_reading.code));
    }
    const bool tempChanged = m_temp->setText(weatherTempText(m_reading));
    if (iconChanged || tempChanged) {
      markLayoutDirty();
    }
  }

  float WeatherBar::place(Renderer& renderer, float height) {
    // The symbol by its ink, as the other bar glyphs; the text by its line box. Both centred on the bar.
    const TextMetrics glyph = renderer.measureText(m_icon->text(), m_icon->fontSize(), m_icon->font());
    m_temp->measure(renderer);
    const float glyphWidth = glyph.width;
    m_icon->setPosition(kSidePadding, height / 2.0F - (glyph.top + glyph.bottom) / 2.0F);
    m_temp->setPosition(kSidePadding + glyphWidth + kSpacing, (height - m_temp->height()) / 2.0F);
    return kSidePadding + glyphWidth + kSpacing + m_temp->width() + kSidePadding;
  }

  LayoutSize WeatherBar::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
    const float height = tokens::sizes::baseBarHeight;
    return constraints.constrain(LayoutSize{.width = place(renderer, height), .height = height});
  }

  void WeatherBar::doLayout(Renderer& renderer) {
    const float height = sizeAssignedByLayout() ? this->height() : tokens::sizes::baseBarHeight;
    const float width = place(renderer, height);
    if (!sizeAssignedByLayout()) {
      setSize(width, height);
    }
    Node::doLayout(renderer);
  }

} // namespace ii::bar
