// Qt-style date and time formats: the pattern letters, quoting, the 12-hour clock, local time and the tick delay.

#include "ii/bar/clock_format.h"
#include "tests/test_check.h"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <string>

namespace {

  using ii::bar::CalendarNames;
  using ii::bar::DateTimeParts;
  using ii::bar::delayToNextTick;
  using ii::bar::formatDateTime;
  using ii::bar::formatShowsSeconds;

  // Friday 11 December 2026, 14:05:09.042.
  DateTimeParts friday() {
    return DateTimeParts{
        .year = 2026,
        .month = 12,
        .day = 11,
        .weekday = 5,
        .hour = 14,
        .minute = 5,
        .second = 9,
        .millisecond = 42,
        .zone = "+07",
    };
  }

  std::string fmt(const char* format, const DateTimeParts& parts = friday()) {
    return formatDateTime(parts, format, CalendarNames::english());
  }

  void endFourDefaults() {
    // end-4's defaults: time.format, shortDateFormat, dateWithYearFormat, dateFormat.
    TEST_CHECK(fmt("hh:mm") == "14:05");
    TEST_CHECK(fmt("dd/MM") == "11/12");
    TEST_CHECK(fmt("dd/MM/yyyy") == "11/12/2026");
    TEST_CHECK(fmt("ddd, dd/MM") == "Fri, 11/12");
    TEST_CHECK(fmt("dddd, dd/MM") == "Friday, 11/12");
    TEST_CHECK(fmt("dddd, MMMM dd") == "Friday, December 11");
  }

  void patterns() {
    TEST_CHECK(fmt("d") == "11");
    TEST_CHECK(fmt("M") == "12");
    TEST_CHECK(fmt("MMM") == "Dec");
    TEST_CHECK(fmt("yy") == "26");
    TEST_CHECK(fmt("H:mm:ss") == "14:05:09");
    TEST_CHECK(fmt("m:s") == "5:9");
    TEST_CHECK(fmt("hh:mm:ss.zzz") == "14:05:09.042");
    TEST_CHECK(fmt("z") == "42");
    TEST_CHECK(fmt("t") == "+07");

    DateTimeParts early = friday();
    early.day = 3;
    early.month = 2;
    early.hour = 7;
    TEST_CHECK(fmt("d/M H h", early) == "3/2 7 7");
    TEST_CHECK(fmt("dd/MM HH", early) == "03/02 07");
  }

  void twelveHour() {
    // `h` counts 1 to 12 once the format has an AM/PM pattern, 0 to 23 otherwise; `H` never changes.
    TEST_CHECK(fmt("h:mm AP") == "2:05 PM");
    TEST_CHECK(fmt("hh:mm ap") == "02:05 pm");
    TEST_CHECK(fmt("h:mm A") == "2:05 PM");
    TEST_CHECK(fmt("H:mm AP") == "14:05 PM");

    DateTimeParts midnight = friday();
    midnight.hour = 0;
    TEST_CHECK(fmt("h:mm AP", midnight) == "12:05 AM");
    DateTimeParts noon = friday();
    noon.hour = 12;
    TEST_CHECK(fmt("h AP", noon) == "12 PM");
    TEST_CHECK(fmt("h", midnight) == "0");
  }

  void quoting() {
    TEST_CHECK(fmt("'Week' d") == "Week 11");
    TEST_CHECK(fmt("hh 'h' mm") == "14 h 05");
    TEST_CHECK(fmt("'o''clock'") == "o'clock");
    TEST_CHECK(fmt("''") == "'");
    TEST_CHECK(fmt("hh'h'mm") == "14h05");
    // An unclosed quote keeps the rest as text.
    TEST_CHECK(fmt("d 'x y") == "11 x y");
    // Characters that are not patterns, and a single `y`, are copied.
    TEST_CHECK(fmt("[d] - (M) y") == "[11] - (12) y");
    TEST_CHECK(fmt("") == "");
  }

  void runs() {
    // Letters repeated past the longest pattern read as several patterns.
    TEST_CHECK(fmt("ddddd") == "Friday11");
    TEST_CHECK(fmt("mmm") == "055");
  }

  void names() {
    CalendarNames vietnamese = CalendarNames::english();
    vietnamese.dayLong[5] = "Thu Sau";
    vietnamese.monthLong[11] = "Thang Muoi Hai";
    vietnamese.pm = "CH";
    TEST_CHECK(formatDateTime(friday(), "dddd, MMMM", vietnamese) == "Thu Sau, Thang Muoi Hai");
    TEST_CHECK(formatDateTime(friday(), "h AP", vietnamese) == "2 CH");
    TEST_CHECK(formatDateTime(friday(), "h ap", vietnamese) == "2 ch");
    // The locale's own tables are always filled in.
    const CalendarNames locale = CalendarNames::fromLocale();
    TEST_CHECK(!locale.dayLong[0].empty() && !locale.monthShort[11].empty() && !locale.am.empty());
  }

  void seconds() {
    TEST_CHECK(!formatShowsSeconds("hh:mm"));
    TEST_CHECK(!formatShowsSeconds("dddd, dd/MM"));
    TEST_CHECK(formatShowsSeconds("hh:mm:ss"));
    TEST_CHECK(formatShowsSeconds("h:m:s AP"));
    TEST_CHECK(formatShowsSeconds("HH:mm:ss.zzz"));
    // Quoted letters are not patterns.
    TEST_CHECK(!formatShowsSeconds("hh:mm 'seconds'"));
  }

  void tickDelay() {
    using namespace std::chrono;
    const auto at = [](long long ms) { return system_clock::time_point(milliseconds(ms)); };
    // 60 s boundaries of the epoch are the start of each minute in every modern zone.
    TEST_CHECK(delayToNextTick(at(0), false) == milliseconds(60'000));
    TEST_CHECK(delayToNextTick(at(1), false) == milliseconds(59'999));
    TEST_CHECK(delayToNextTick(at(59'999), false) == milliseconds(1));
    TEST_CHECK(delayToNextTick(at(60'000 * 7 + 30'000), false) == milliseconds(30'000));
    TEST_CHECK(delayToNextTick(at(1'234), true) == milliseconds(766));
    TEST_CHECK(delayToNextTick(at(2'000), true) == milliseconds(1'000));
    // Before the epoch the remainder is still positive.
    TEST_CHECK(delayToNextTick(at(-1'500), true) == milliseconds(500));
    TEST_CHECK(delayToNextTick(at(-1), false) > milliseconds(0));
  }

  void localTime() {
    // 2026-12-11 12:00:00 UTC is 19:00 in Asia/Saigon (UTC+7, no daylight saving).
    setenv("TZ", "Asia/Saigon", 1);
    tzset();
    const auto noonUtc = std::chrono::system_clock::time_point(std::chrono::seconds(1'796'990'400));
    const DateTimeParts parts = ii::bar::localParts(noonUtc + std::chrono::milliseconds(250));
    TEST_CHECK(parts.year == 2026 && parts.month == 12 && parts.day == 11);
    TEST_CHECK(parts.hour == 19 && parts.minute == 0 && parts.second == 0);
    TEST_CHECK(parts.weekday == 5);
    TEST_CHECK(parts.millisecond == 250);
    TEST_CHECK(formatDateTime(parts, "hh:mm", CalendarNames::english()) == "19:00");

    // The date rolls over with the zone: 20:00 UTC is already the next day in Saigon.
    const DateTimeParts next = ii::bar::localParts(noonUtc + std::chrono::hours(8));
    TEST_CHECK(next.day == 12 && next.hour == 3 && next.weekday == 6);

    setenv("TZ", "UTC", 1);
    tzset();
    const DateTimeParts utc = ii::bar::localParts(noonUtc);
    TEST_CHECK(utc.hour == 12 && utc.day == 11);
  }

} // namespace

int main() {
  endFourDefaults();
  patterns();
  twelveHour();
  quoting();
  runs();
  names();
  seconds();
  tickDelay();
  localTime();
  return 0;
}
