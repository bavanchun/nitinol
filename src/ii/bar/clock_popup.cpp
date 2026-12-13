#include "ii/bar/clock_popup.h"

#include "core/log.h"
#include "ii/kit/popup_rows.h"
#include "ii/kit/styled_text.h"
#include "ii/kit/translation.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>

namespace ii::bar {

  namespace {

    constexpr Logger kLog("ii-clock-popup");
    constexpr float kSpacing = 4.0F;
    // Todo.qml keeps a short list; anything larger than this is not a to-do file.
    constexpr std::size_t kMaxTodoFileBytes = 1U << 20U;
    constexpr std::size_t kShownTodos = 5;

    // JavaScript truthiness of a JSON value.
    bool truthy(const nlohmann::json& value) {
      if (value.is_boolean()) {
        return value.get<bool>();
      }
      if (value.is_number()) {
        const double number = value.get<double>();
        return number != 0.0 && !std::isnan(number);
      }
      if (value.is_string()) {
        return !value.get_ref<const std::string&>().empty();
      }
      return !value.is_null();
    }

    // `${item.content}` of a JSON value.
    std::string templateText(const nlohmann::json* value) {
      if (value == nullptr) {
        return "undefined";
      }
      if (value->is_string()) {
        return value->get<std::string>();
      }
      if (value->is_object()) {
        return "[object Object]";
      }
      return value->dump();
    }

    std::optional<std::string> readFile(const std::filesystem::path& path, std::size_t limit) {
      std::ifstream file(path, std::ios::binary);
      if (!file.is_open()) {
        return std::nullopt;
      }
      std::string text;
      text.resize(limit + 1);
      file.read(text.data(), static_cast<std::streamsize>(text.size()));
      if (file.bad()) {
        return std::nullopt;
      }
      text.resize(static_cast<std::size_t>(file.gcount()));
      if (text.size() > limit) {
        return std::nullopt;
      }
      return text;
    }

  } // namespace

  std::string clockPopupDate(const DateTimeParts& parts, const CalendarNames& names) {
    return formatDateTime(parts, "dddd, MMMM dd, yyyy", names);
  }

  std::string uptimeText(double seconds) {
    const auto total = std::isfinite(seconds) && seconds > 0.0 ? static_cast<std::int64_t>(seconds) : 0;
    const std::int64_t days = total / 86400;
    const std::int64_t hours = (total % 86400) / 3600;
    const std::int64_t minutes = (total % 3600) / 60;
    std::string text;
    if (days > 0) {
      text += std::format("{}d", days);
    }
    if (hours > 0) {
      text += std::format("{}{}h", text.empty() ? "" : ", ", hours);
    }
    if (minutes > 0 || text.empty()) {
      text += std::format("{}{}m", text.empty() ? "" : ", ", minutes);
    }
    return text;
  }

  std::optional<double> parseUptime(std::string_view procUptime) {
    const std::size_t end = procUptime.find_first_of(" \n");
    const std::string first(procUptime.substr(0, end));
    if (first.empty()) {
      return std::nullopt;
    }
    char* parsedEnd = nullptr;
    const double value = std::strtod(first.c_str(), &parsedEnd);
    if (parsedEnd != first.c_str() + first.size() || !std::isfinite(value) || value < 0.0) {
      return std::nullopt;
    }
    return value;
  }

  std::vector<std::string> unfinishedTodos(std::string_view json) {
    const nlohmann::json list = nlohmann::json::parse(json, nullptr, false);
    std::vector<std::string> result;
    if (!list.is_array()) {
      return result;
    }
    for (const nlohmann::json& item : list) {
      const nlohmann::json* done = nullptr;
      const nlohmann::json* content = nullptr;
      if (item.is_object()) {
        if (const auto it = item.find("done"); it != item.end()) {
          done = &*it;
        }
        if (const auto it = item.find("content"); it != item.end()) {
          content = &*it;
        }
      }
      if (done == nullptr || !truthy(*done)) {
        result.push_back(templateText(content));
      }
    }
    return result;
  }

  std::string todoSectionText(const std::vector<std::string>& unfinished) {
    if (unfinished.empty()) {
      return kit::tr("No pending tasks");
    }
    std::string text;
    for (std::size_t i = 0; i < unfinished.size() && i < kShownTodos; ++i) {
      if (i > 0) {
        text += '\n';
      }
      text += std::format("  {}. {}", i + 1, unfinished[i]);
    }
    if (unfinished.size() > kShownTodos) {
      text += "\n  " + kit::trArgs("... and %1 more", {std::to_string(unfinished.size() - kShownTodos)});
    }
    return text;
  }

  std::filesystem::path todoFilePath(const char* xdgStateHome, const char* home) {
    std::filesystem::path base;
    if (xdgStateHome != nullptr && xdgStateHome[0] == '/') {
      base = xdgStateHome;
    } else if (home != nullptr && home[0] == '/') {
      base = std::filesystem::path(home) / ".local" / "state";
    } else {
      return {};
    }
    return base / "quickshell" / "user" / "todo.json";
  }

  ClockPopupData readClockPopupData(const CalendarNames& names) {
    ClockPopupData data;
    data.date = clockPopupDate(localParts(std::chrono::system_clock::now()), names);

    // Number("") is 0 in DateTime.qml, so an unreadable file shows no uptime rather than an error.
    const std::optional<std::string> uptime = readFile("/proc/uptime", 256);
    data.uptime = uptimeText(uptime.has_value() ? parseUptime(*uptime).value_or(0.0) : 0.0);

    std::vector<std::string> todos;
    if (const auto path = todoFilePath(std::getenv("XDG_STATE_HOME"), std::getenv("HOME")); !path.empty()) {
      if (const auto text = readFile(path, kMaxTodoFileBytes); text.has_value()) {
        todos = unfinishedTodos(*text);
      } else if (std::error_code error; std::filesystem::exists(path, error)) {
        kLog.debug("cannot read the to-do list {}", path.string());
      }
    }
    data.todos = todoSectionText(todos);
    return data;
  }

  std::unique_ptr<Node> makeClockPopup(const kit::Appearance& appearance, const ClockPopupData& data) {
    auto column = std::make_unique<kit::PopupColumn>(kSpacing, true);
    column->add(std::make_unique<kit::PopupHeaderRow>(appearance, "calendar_month", data.date));
    column->add(std::make_unique<kit::PopupValueRow>(appearance, "timelapse", kit::tr("System uptime:"), data.uptime));

    // Column { spacing: 0 }: a plain Column, so the "To Do:" row keeps its own width.
    auto tasks = std::make_unique<kit::PopupColumn>(0.0F, false);
    tasks->add(std::make_unique<kit::PopupValueRow>(appearance, "checklist", kit::tr("To Do:"), ""));
    auto text = std::make_unique<kit::StyledText>(appearance);
    text->setColor(appearance.colors().colOnSurfaceVariant);
    text->setText(data.todos);
    tasks->add(std::move(text));
    column->add(std::move(tasks));
    return column;
  }

} // namespace ii::bar
