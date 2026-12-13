#pragma once

#include "core/timer_manager.h"
#include "ii/bar/clock_format.h"
#include "ii/bar/feed.h"
#include "ii/bar/popup_trigger.h"
#include "ii/kit/appearance.h"
#include "ii/kit/styled_text.h"
#include "render/scene/input_area.h"
#include "render/scene/node.h"

#include <chrono>
#include <functional>
#include <nlohmann/json_fwd.hpp>
#include <string>

namespace ii::bar {

  // The `time.*` keys of config.json the clock reads.
  struct ClockOptions {
    std::string timeFormat = "hh:mm";
    std::string dateFormat = "ddd, dd/MM";
    bool secondPrecision = false;

    [[nodiscard]] static ClockOptions fromJson(const nlohmann::json& root);
    // True when the clock has to tick every second.
    [[nodiscard]] bool ticksEverySecond() const;
    bool operator==(const ClockOptions&) const = default;
  };

  struct ClockTexts {
    std::string time;     // DateTime.time
    std::string longDate; // DateTime.longDate
    bool operator==(const ClockTexts&) const = default;
  };

  // DateTime.qml's clock: the formatted time and date, republished when the text changes. It ticks at the start of
  // each second, publishing only when the formatted text changes and only while somebody listens, so a closed bar costs
  // nothing.
  class ClockSource {
  public:
    struct Environment {
      std::function<std::chrono::system_clock::time_point()> now;
      std::function<DateTimeParts(std::chrono::system_clock::time_point)> parts;
      CalendarNames names;

      // The system clock, the machine's time zone and locale.
      [[nodiscard]] static Environment system();
    };

    explicit ClockSource(Environment environment = Environment::system());
    ~ClockSource() = default;
    ClockSource(const ClockSource&) = delete;
    ClockSource& operator=(const ClockSource&) = delete;

    void setOptions(const ClockOptions& options);
    [[nodiscard]] const ClockOptions& options() const noexcept { return m_options; }

    // Starts the ticking if this is the first listener. Read texts() for the text to show now.
    [[nodiscard]] Feed<ClockTexts>::Subscription subscribe(Feed<ClockTexts>::Listener listener);
    [[nodiscard]] const ClockTexts& texts() const noexcept { return m_feed.current(); }

    // Reads the clock, publishes a change and arms the next tick; what the timer runs.
    void tick();
    [[nodiscard]] bool ticking() const noexcept { return m_timer.active(); }

  private:
    void refresh();
    void arm();

    Environment m_environment;
    ClockOptions m_options;
    Feed<ClockTexts> m_feed;
    Timer m_timer;
    bool m_primed = false;
  };

  // end-4 ClockWidget.qml: the time at 17 px and, in a verbose bar, a bullet and the date at 15 px, centred in the
  // room the bar group gives it. It takes the group's spare width (flex grow 1). Like the QML's MouseArea it takes
  // the pointer, so hovering it can open the clock popup.
  class ClockWidget : public InputArea {
  public:
    static constexpr float kSpacing = 4.0F;

    ClockWidget(const kit::Appearance& appearance, ClockSource& source);
    ClockWidget(kit::Appearance&&, ClockSource&) = delete;
    ClockWidget(const kit::Appearance&&, ClockSource&) = delete;

    // `showDate` of ClockWidget.qml; BarContent.qml passes verbose and not the hella-shortened form.
    void setShowDate(bool show);
    [[nodiscard]] bool showDate() const noexcept { return m_showDate; }

    // The MouseArea's hoverEnabled: !bar.tooltips.clickToShow. While it is off a held left press opens the popup.
    void setHoverPopup(bool enabled) { m_popupTrigger.setHoverEnabled(enabled); }
    // Hook for the clock popup: the MouseArea's containsMouse (PopupTrigger). The popup shows while it is true.
    void setOnContainsMouseChanged(std::function<void(bool)> callback) {
      m_popupTrigger.setOnChanged(std::move(callback));
    }

    [[nodiscard]] const std::string& timeText() const noexcept { return m_time->text(); }
    [[nodiscard]] const std::string& dateText() const noexcept { return m_date->text(); }

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doArrange(Renderer& renderer, const LayoutRect& rect) override;

  private:
    void apply(const ClockTexts& texts);
    [[nodiscard]] float contentWidth(Renderer& renderer);

    kit::StyledText* m_time = nullptr;
    kit::StyledText* m_dot = nullptr;
    kit::StyledText* m_date = nullptr;
    bool m_showDate = true;
    PopupTrigger m_popupTrigger{*this};
    Feed<ClockTexts>::Subscription m_subscription;
  };

} // namespace ii::bar
