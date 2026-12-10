#pragma once

#include <array>
#include <chrono>
#include <string>
#include <string_view>

namespace ii::bar {

  // A calendar moment broken into the fields a format string reads. `weekday` counts from Sunday = 0.
  struct DateTimeParts {
    int year = 1970;
    int month = 1; // 1 to 12
    int day = 1;
    int weekday = 4;
    int hour = 0;
    int minute = 0;
    int second = 0;
    int millisecond = 0;
    std::string zone; // abbreviation, for the `t` pattern

    bool operator==(const DateTimeParts&) const = default;
  };

  // Day, month and AM/PM names, which Qt takes from the locale.
  struct CalendarNames {
    std::array<std::string, 7> dayLong;
    std::array<std::string, 7> dayShort;
    std::array<std::string, 12> monthLong;
    std::array<std::string, 12> monthShort;
    std::string am = "AM";
    std::string pm = "PM";

    [[nodiscard]] static CalendarNames english();
    // The names of the process's locale (LC_TIME); English where the locale has none.
    [[nodiscard]] static CalendarNames fromLocale();
  };

  // QDateTime::toString / QLocale::toString(date, format): the pattern letters d dd ddd dddd, M MM MMM MMMM, yy yyyy,
  // h hh H HH m mm s ss z zzz, AP A ap a, t, and '...' for literal text. `h` and `hh` count from 1 to 12 when the
  // format has an AM/PM pattern, from 0 to 23 otherwise. Any other character is copied.
  [[nodiscard]] std::string
  formatDateTime(const DateTimeParts& parts, std::string_view format, const CalendarNames& names);

  // True when the format prints seconds (or finer), so a clock showing it has to tick every second.
  [[nodiscard]] bool formatShowsSeconds(std::string_view format);

  // `time` in the machine's local time zone.
  [[nodiscard]] DateTimeParts localParts(std::chrono::system_clock::time_point time);

  // How long until the clock's displayed text can next change: the start of the next minute, or of the next second
  // when seconds are shown. Never zero, so a timer armed with it cannot spin.
  [[nodiscard]] std::chrono::milliseconds delayToNextTick(std::chrono::system_clock::time_point now, bool seconds);

} // namespace ii::bar
