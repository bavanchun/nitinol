#include "ii/bar/clock_format.h"

#include "core/log.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <ctime>
#include <langinfo.h>
#include <string>
#include <vector>

namespace ii::bar {

  namespace {

    // One pattern token or literal run of a format string.
    enum class Token : unsigned char {
      Literal,
      Day,
      DayZero,
      DayShortName,
      DayLongName,
      Month,
      MonthZero,
      MonthShortName,
      MonthLongName,
      YearShort,
      YearLong,
      Hour,
      HourZero,
      Hour24,
      Hour24Zero,
      Minute,
      MinuteZero,
      Second,
      SecondZero,
      Millisecond,
      MillisecondZero,
      MeridiemUpper,
      MeridiemLower,
      Zone,
    };

    struct Piece {
      Token token = Token::Literal;
      std::string text; // the literal text
    };

    std::size_t runLength(std::string_view format, std::size_t at) {
      std::size_t length = 1;
      while (at + length < format.size() && format[at + length] == format[at]) {
        ++length;
      }
      return length;
    }

    // Splits a Qt format string. A run of a pattern letter longer than any pattern is read as several patterns, the
    // longest first, as QDateTimeParser does.
    std::vector<Piece> parse(std::string_view format) {
      std::vector<Piece> pieces;
      const auto literal = [&pieces](std::string_view text) {
        if (!pieces.empty() && pieces.back().token == Token::Literal) {
          pieces.back().text += text;
        } else {
          pieces.push_back(Piece{Token::Literal, std::string(text)});
        }
      };
      const auto emit = [&pieces](Token token) { pieces.push_back(Piece{token, {}}); };

      std::size_t i = 0;
      while (i < format.size()) {
        const char c = format[i];
        if (c == '\'') {
          // Quoted text, in which '' is a single quote.
          std::size_t j = i + 1;
          std::string quoted;
          while (j < format.size()) {
            if (format[j] == '\'') {
              if (j + 1 < format.size() && format[j + 1] == '\'') {
                quoted += '\'';
                j += 2;
                continue;
              }
              ++j;
              break;
            }
            quoted += format[j];
            ++j;
          }
          if (i + 1 < format.size() && format[i + 1] == '\'' && quoted.empty()) {
            quoted = "'";
          }
          literal(quoted);
          i = j;
          continue;
        }

        const std::size_t run = runLength(format, i);
        switch (c) {
        case 'd': {
          const std::size_t n = std::min<std::size_t>(run, 4);
          emit(n == 1 ? Token::Day : n == 2 ? Token::DayZero : n == 3 ? Token::DayShortName : Token::DayLongName);
          i += n;
          continue;
        }
        case 'M': {
          const std::size_t n = std::min<std::size_t>(run, 4);
          emit(
              n == 1       ? Token::Month
                  : n == 2 ? Token::MonthZero
                  : n == 3 ? Token::MonthShortName
                           : Token::MonthLongName
          );
          i += n;
          continue;
        }
        case 'y':
          if (run >= 4) {
            emit(Token::YearLong);
            i += 4;
          } else if (run >= 2) {
            emit(Token::YearShort);
            i += 2;
          } else {
            literal("y");
            i += 1;
          }
          continue;
        case 'h': {
          const std::size_t n = std::min<std::size_t>(run, 2);
          emit(n == 1 ? Token::Hour : Token::HourZero);
          i += n;
          continue;
        }
        case 'H': {
          const std::size_t n = std::min<std::size_t>(run, 2);
          emit(n == 1 ? Token::Hour24 : Token::Hour24Zero);
          i += n;
          continue;
        }
        case 'm': {
          const std::size_t n = std::min<std::size_t>(run, 2);
          emit(n == 1 ? Token::Minute : Token::MinuteZero);
          i += n;
          continue;
        }
        case 's': {
          const std::size_t n = std::min<std::size_t>(run, 2);
          emit(n == 1 ? Token::Second : Token::SecondZero);
          i += n;
          continue;
        }
        case 'z':
          if (run >= 3) {
            emit(Token::MillisecondZero);
            i += 3;
          } else {
            emit(Token::Millisecond);
            i += 1;
          }
          continue;
        case 'A':
        case 'a': {
          // "AP" and "ap" are one pattern, a lone letter the same pattern.
          const bool upper = c == 'A';
          const char second = upper ? 'P' : 'p';
          emit(upper ? Token::MeridiemUpper : Token::MeridiemLower);
          i += (i + 1 < format.size() && format[i + 1] == second) ? 2 : 1;
          continue;
        }
        case 't':
          emit(Token::Zone);
          i += std::min<std::size_t>(run, 1);
          continue;
        default:
          literal(std::string_view(&format[i], 1));
          i += 1;
          continue;
        }
      }
      return pieces;
    }

    std::string padded(int value, int width) {
      std::string text = std::to_string(value);
      if (static_cast<int>(text.size()) < width) {
        text.insert(0, static_cast<std::size_t>(width) - text.size(), '0');
      }
      return text;
    }

    std::string lower(std::string text) {
      std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return text;
    }

  } // namespace

  CalendarNames CalendarNames::english() {
    CalendarNames names;
    names.dayLong = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    names.dayShort = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    names.monthLong = {"January", "February", "March",     "April",   "May",      "June",
                       "July",    "August",   "September", "October", "November", "December"};
    names.monthShort = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    return names;
  }

  CalendarNames CalendarNames::fromLocale() {
    CalendarNames names = english();
    const auto take = [](nl_item item, std::string& into) {
      const char* text = nl_langinfo(item);
      if (text != nullptr && text[0] != '\0') {
        into = text;
      }
    };
    for (int i = 0; i < 7; ++i) {
      take(static_cast<nl_item>(DAY_1 + i), names.dayLong[static_cast<std::size_t>(i)]);
      take(static_cast<nl_item>(ABDAY_1 + i), names.dayShort[static_cast<std::size_t>(i)]);
    }
    for (int i = 0; i < 12; ++i) {
      take(static_cast<nl_item>(MON_1 + i), names.monthLong[static_cast<std::size_t>(i)]);
      take(static_cast<nl_item>(ABMON_1 + i), names.monthShort[static_cast<std::size_t>(i)]);
    }
    take(AM_STR, names.am);
    take(PM_STR, names.pm);
    return names;
  }

  bool formatShowsSeconds(std::string_view format) {
    const auto pieces = parse(format);
    return std::ranges::any_of(pieces, [](const Piece& piece) {
      return piece.token == Token::Second
          || piece.token == Token::SecondZero
          || piece.token == Token::Millisecond
          || piece.token == Token::MillisecondZero;
    });
  }

  std::string formatDateTime(const DateTimeParts& parts, std::string_view format, const CalendarNames& names) {
    const auto pieces = parse(format);
    const bool twelveHour = std::ranges::any_of(pieces, [](const Piece& piece) {
      return piece.token == Token::MeridiemUpper || piece.token == Token::MeridiemLower;
    });
    const int weekday = std::clamp(parts.weekday, 0, 6);
    const int monthIndex = std::clamp(parts.month, 1, 12) - 1;
    const int hour12 = parts.hour % 12 == 0 ? 12 : parts.hour % 12;
    const int shownHour = twelveHour ? hour12 : parts.hour;
    const bool pm = parts.hour >= 12;

    std::string out;
    for (const Piece& piece : pieces) {
      switch (piece.token) {
      case Token::Literal:
        out += piece.text;
        break;
      case Token::Day:
        out += std::to_string(parts.day);
        break;
      case Token::DayZero:
        out += padded(parts.day, 2);
        break;
      case Token::DayShortName:
        out += names.dayShort[static_cast<std::size_t>(weekday)];
        break;
      case Token::DayLongName:
        out += names.dayLong[static_cast<std::size_t>(weekday)];
        break;
      case Token::Month:
        out += std::to_string(parts.month);
        break;
      case Token::MonthZero:
        out += padded(parts.month, 2);
        break;
      case Token::MonthShortName:
        out += names.monthShort[static_cast<std::size_t>(monthIndex)];
        break;
      case Token::MonthLongName:
        out += names.monthLong[static_cast<std::size_t>(monthIndex)];
        break;
      case Token::YearShort:
        out += padded(((parts.year % 100) + 100) % 100, 2);
        break;
      case Token::YearLong:
        out += padded(parts.year, 4);
        break;
      case Token::Hour:
        out += std::to_string(shownHour);
        break;
      case Token::HourZero:
        out += padded(shownHour, 2);
        break;
      case Token::Hour24:
        out += std::to_string(parts.hour);
        break;
      case Token::Hour24Zero:
        out += padded(parts.hour, 2);
        break;
      case Token::Minute:
        out += std::to_string(parts.minute);
        break;
      case Token::MinuteZero:
        out += padded(parts.minute, 2);
        break;
      case Token::Second:
        out += std::to_string(parts.second);
        break;
      case Token::SecondZero:
        out += padded(parts.second, 2);
        break;
      case Token::Millisecond:
        out += std::to_string(parts.millisecond);
        break;
      case Token::MillisecondZero:
        out += padded(parts.millisecond, 3);
        break;
      case Token::MeridiemUpper:
        out += pm ? names.pm : names.am;
        break;
      case Token::MeridiemLower:
        out += lower(pm ? names.pm : names.am);
        break;
      case Token::Zone:
        out += parts.zone;
        break;
      }
    }
    return out;
  }

  DateTimeParts localParts(std::chrono::system_clock::time_point time) {
    const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch());
    auto seconds = std::chrono::floor<std::chrono::seconds>(time);
    const std::time_t raw = std::chrono::system_clock::to_time_t(seconds);
    std::tm local{};
    DateTimeParts parts;
    ::tzset();
    if (localtime_r(&raw, &local) == nullptr) {
      static bool logged = false;
      if (!logged) {
        Logger("ii_clock").warn("failed to convert local time");
        logged = true;
      }
      return parts;
    }
    parts.year = local.tm_year + 1900;
    parts.month = local.tm_mon + 1;
    parts.day = local.tm_mday;
    parts.weekday = local.tm_wday;
    parts.hour = local.tm_hour;
    parts.minute = local.tm_min;
    parts.second = local.tm_sec;
    const long long ms = millis.count() % 1000;
    parts.millisecond = static_cast<int>(ms < 0 ? ms + 1000 : ms);
    if (local.tm_zone != nullptr) {
      parts.zone = local.tm_zone;
    }
    return parts;
  }

  std::chrono::milliseconds delayToNextTick(std::chrono::system_clock::time_point now, bool seconds) {
    using namespace std::chrono;
    const auto sinceEpoch = duration_cast<milliseconds>(now.time_since_epoch());
    const long long period = seconds ? 1000 : 60'000;
    long long into = sinceEpoch.count() % period;
    if (into < 0) {
      into += period;
    }
    return milliseconds(period - into);
  }

} // namespace ii::bar
