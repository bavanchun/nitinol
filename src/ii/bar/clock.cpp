#include "ii/bar/clock.h"

#include "ii/bar/json_read.h"
#include "ii/kit/tokens.h"
#include "render/core/renderer.h"

#include <algorithm>
#include <memory>
#include <utility>

namespace ii::bar {

  ClockOptions ClockOptions::fromJson(const nlohmann::json& root) {
    ClockOptions options;
    options.timeFormat = json_read::readString(root, "/time/format", options.timeFormat);
    options.dateFormat = json_read::readString(root, "/time/dateFormat", options.dateFormat);
    options.secondPrecision = json_read::readBool(root, "/time/secondPrecision", options.secondPrecision);
    return options;
  }

  bool ClockOptions::ticksEverySecond() const {
    return secondPrecision || formatShowsSeconds(timeFormat) || formatShowsSeconds(dateFormat);
  }

  ClockSource::Environment ClockSource::Environment::system() {
    return Environment{
        .now = [] { return std::chrono::system_clock::now(); },
        .parts = [](std::chrono::system_clock::time_point time) { return localParts(time); },
        .names = CalendarNames::fromLocale(),
    };
  }

  ClockSource::ClockSource(Environment environment) : m_environment(std::move(environment)) {}

  void ClockSource::setOptions(const ClockOptions& options) {
    if (options == m_options) {
      return;
    }
    m_options = options;
    if (m_primed) {
      refresh();
      arm();
    }
  }

  Feed<ClockTexts>::Subscription ClockSource::subscribe(Feed<ClockTexts>::Listener listener) {
    const bool first = m_feed.listeners() == 0;
    auto subscription = m_feed.subscribe(std::move(listener));
    if (first) {
      refresh();
      arm();
    }
    return subscription;
  }

  void ClockSource::tick() {
    refresh();
    arm();
  }

  void ClockSource::refresh() {
    m_primed = true;
    const auto parts = m_environment.parts(m_environment.now());
    ClockTexts texts{
        .time = formatDateTime(parts, m_options.timeFormat, m_environment.names),
        .longDate = formatDateTime(parts, m_options.dateFormat, m_environment.names),
    };
    if (texts != m_feed.current()) {
      m_feed.publish(std::move(texts));
    }
  }

  void ClockSource::arm() {
    if (m_feed.listeners() == 0) {
      m_timer.stop();
      return;
    }
    // Recheck wall time each second so suspend and clock steps cannot leave a stale minute.
    m_timer.start(delayToNextTick(m_environment.now(), true), [this] { tick(); });
  }

  ClockWidget::ClockWidget(const kit::Appearance& appearance, ClockSource& source) {
    const auto& color = appearance.colors().colOnLayer1;
    const auto make = [&](float size) {
      auto text = std::make_unique<kit::StyledText>(appearance);
      text->setPixelSize(size);
      text->setColor(color);
      return text;
    };
    m_time = static_cast<kit::StyledText*>(addChild(make(static_cast<float>(tokens::font_px::large))));
    m_dot = static_cast<kit::StyledText*>(addChild(make(static_cast<float>(tokens::font_px::small))));
    m_date = static_cast<kit::StyledText*>(addChild(make(static_cast<float>(tokens::font_px::small))));
    m_dot->setText("\xE2\x80\xA2"); // U+2022 bullet
    setFlexGrow(1.0F);
    setOnEnter([this](const PointerData&) {
      if (m_hoverPopup && m_onHoverChanged) {
        m_onHoverChanged(true);
      }
    });
    setOnLeave([this] {
      if (m_hoverPopup && m_onHoverChanged) {
        m_onHoverChanged(false);
      }
    });
    m_subscription = source.subscribe([this](const ClockTexts& texts) { apply(texts); });
    // The first subscriber primes the source, which may have published before this widget could hear it.
    apply(source.texts());
  }

  void ClockWidget::apply(const ClockTexts& texts) {
    const bool timeChanged = m_time->setText(texts.time);
    const bool dateChanged = m_date->setText(texts.longDate);
    if (timeChanged || dateChanged) {
      markLayoutDirty();
    }
  }

  void ClockWidget::setShowDate(bool show) {
    if (show == m_showDate) {
      return;
    }
    m_showDate = show;
    m_dot->setVisible(show);
    m_date->setVisible(show);
    markLayoutDirty();
  }

  float ClockWidget::contentWidth(Renderer& renderer) {
    const auto unconstrained = LayoutConstraints::unconstrained();
    float width = m_time->measure(renderer, unconstrained).width;
    if (m_showDate) {
      width += kSpacing + m_dot->measure(renderer, unconstrained).width;
      width += kSpacing + m_date->measure(renderer, unconstrained).width;
    }
    return width;
  }

  LayoutSize ClockWidget::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
    return constraints.constrain(LayoutSize{.width = contentWidth(renderer), .height = tokens::sizes::baseBarHeight});
  }

  void ClockWidget::doArrange(Renderer& renderer, const LayoutRect& rect) {
    setPosition(rect.x, rect.y);
    setSize(rect.width, rect.height);

    const auto unconstrained = LayoutConstraints::unconstrained();
    const float total = contentWidth(renderer);
    float x = std::max(0.0F, (rect.width - total) / 2.0F);
    const auto place = [&](kit::StyledText& text) {
      const LayoutSize size = text.measure(renderer, unconstrained);
      text.arrange(
          renderer,
          LayoutRect{.x = x, .y = (rect.height - size.height) / 2.0F, .width = size.width, .height = size.height}
      );
      x += size.width + kSpacing;
    };
    place(*m_time);
    if (m_showDate) {
      place(*m_dot);
      place(*m_date);
    }
  }

} // namespace ii::bar
