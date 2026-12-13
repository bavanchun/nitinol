#pragma once

#include "ii/bar/clock_format.h"
#include "ii/kit/appearance.h"
#include "render/scene/node.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ii::bar {

  // What ClockWidgetPopup.qml shows, as final text.
  struct ClockPopupData {
    // "Saturday, December 13, 2026"
    std::string date;
    // DateTime.uptime: "2d, 3h, 4m"
    std::string uptime;
    // The to-do section under "To Do:".
    std::string todos;

    bool operator==(const ClockPopupData&) const = default;
  };

  // The header's date: Qt.locale().toString(date, "dddd, MMMM dd, yyyy").
  [[nodiscard]] std::string clockPopupDate(const DateTimeParts& parts, const CalendarNames& names);

  // DateTime.qml's uptime text: days, hours and minutes, each only when not zero, minutes also when nothing else
  // shows ("0m" right after boot).
  [[nodiscard]] std::string uptimeText(double seconds);
  // The first number of /proc/uptime's text; nullopt when it is not a non-negative number.
  [[nodiscard]] std::optional<double> parseUptime(std::string_view procUptime);

  // The contents of the unfinished items of Todo.qml's file (a JSON array of {"content", "done"}), in order. A file
  // that is not such an array has none; an item without a string content shows as JavaScript prints it.
  [[nodiscard]] std::vector<std::string> unfinishedTodos(std::string_view json);
  // ClockWidgetPopup.qml's getUpcomingTodos: "No pending tasks", or the first five numbered and indented, with a
  // line counting the rest.
  [[nodiscard]] std::string todoSectionText(const std::vector<std::string>& unfinished);

  // Directories.todoPath: <XDG state home>/quickshell/user/todo.json (StandardPaths.StateLocation of the
  // "quickshell" application). Empty when neither variable is an absolute path.
  [[nodiscard]] std::filesystem::path todoFilePath(const char* xdgStateHome, const char* home);

  // The popup's data now: the local date, /proc/uptime and the to-do file named by the environment.
  [[nodiscard]] ClockPopupData readClockPopupData(const CalendarNames& names);

  // ClockWidgetPopup.qml's content: the date header, the uptime row as wide as the column, then the "To Do:" row and
  // the to-do text, left-aligned, all 4 px apart (the to-do row and its text touch).
  [[nodiscard]] std::unique_ptr<Node> makeClockPopup(const kit::Appearance& appearance, const ClockPopupData& data);

} // namespace ii::bar
