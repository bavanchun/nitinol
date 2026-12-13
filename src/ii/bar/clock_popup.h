#pragma once

#include "ii/bar/clock_format.h"
#include "ii/kit/appearance.h"
#include "render/scene/node.h"

#include <cstddef>
#include <cstdint>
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
  // shows ("0m" right after boot). Values beyond what an int64 holds count as its largest whole second count.
  [[nodiscard]] std::string uptimeText(double seconds);
  // The first number of /proc/uptime's text; nullopt when it is not a non-negative number.
  [[nodiscard]] std::optional<double> parseUptime(std::string_view procUptime);

  // The contents of the unfinished items of Todo.qml's file (a JSON array of {"content", "done"}), in order. A file
  // that is not such an array has none; an item without a string content shows as JavaScript prints it.
  [[nodiscard]] std::vector<std::string> unfinishedTodos(std::string_view json);
  // ClockWidgetPopup.qml's getUpcomingTodos: "No pending tasks", or the first five numbered and indented, with a
  // line counting the rest. Unlike the QML, each item shows only its first line, cut to kMaxTodoCodePoints with an
  // ellipsis, so a pasted page of text cannot grow the popup past the screen.
  inline constexpr std::size_t kMaxTodoCodePoints = 200;
  [[nodiscard]] std::string todoSectionText(const std::vector<std::string>& unfinished);

  // The contents of a regular file of at most `limit` bytes; nullopt for anything else (a FIFO, a device, a
  // directory, a missing file), a larger file or a read error. A FIFO or device is never opened, so this cannot block.
  [[nodiscard]] std::optional<std::string> readRegularFile(const std::filesystem::path& path, std::size_t limit);

  // Todo.qml's list as the popup polls it: the unfinished items of the to-do file, parsed again only when the file
  // changed (its identity, size or modification time), since the popup asks on every update tick.
  class TodoFile {
  public:
    // Todo.qml keeps a short list; anything larger is not a to-do file.
    static constexpr std::size_t kMaxBytes = std::size_t{1} << 20U;

    [[nodiscard]] const std::vector<std::string>& unfinished(const std::filesystem::path& path);

  private:
    struct Stamp {
      std::filesystem::path path;
      std::uint64_t device = 0;
      std::uint64_t inode = 0;
      std::int64_t size = 0;
      std::int64_t mtimeSec = 0;
      std::int64_t mtimeNsec = 0;
      bool operator==(const Stamp&) const = default;
    };

    std::optional<Stamp> m_stamp;
    std::vector<std::string> m_unfinished;
  };

  // Directories.todoPath: <XDG state home>/quickshell/user/todo.json (StandardPaths.StateLocation of the
  // "quickshell" application). Empty when neither variable is an absolute path.
  [[nodiscard]] std::filesystem::path todoFilePath(const char* xdgStateHome, const char* home);

  // The popup's data now: the local date, /proc/uptime and the to-do file named by the environment, through `todos`.
  [[nodiscard]] ClockPopupData readClockPopupData(const CalendarNames& names, TodoFile& todos);

  // ClockWidgetPopup.qml's content: the date header, the uptime row as wide as the column, then the "To Do:" row and
  // the to-do text, left-aligned, all 4 px apart (the to-do row and its text touch).
  [[nodiscard]] std::unique_ptr<Node> makeClockPopup(const kit::Appearance& appearance, const ClockPopupData& data);

} // namespace ii::bar
