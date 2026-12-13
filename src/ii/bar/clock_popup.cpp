#include "ii/bar/clock_popup.h"

#include "core/log.h"
#include "ii/kit/popup_rows.h"
#include "ii/kit/styled_text.h"
#include "ii/kit/translation.h"
#include "util/string_utils.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fcntl.h>
#include <format>
#include <nlohmann/json.hpp>
#include <sys/stat.h>
#include <unistd.h>

namespace ii::bar {

  namespace {

    constexpr Logger kLog("ii-clock-popup");
    constexpr float kSpacing = 4.0F;
    constexpr std::size_t kShownTodos = 5;
    // The largest whole second count uptimeText takes: below 2^63, so the conversion to int64 is defined.
    constexpr double kMaxUptimeSeconds = 9.0e18;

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

    class FileDescriptor {
    public:
      explicit FileDescriptor(int fd) noexcept : m_fd(fd) {}
      ~FileDescriptor() {
        if (m_fd >= 0) {
          ::close(m_fd);
        }
      }
      FileDescriptor(const FileDescriptor&) = delete;
      FileDescriptor& operator=(const FileDescriptor&) = delete;
      [[nodiscard]] int get() const noexcept { return m_fd; }

    private:
      int m_fd;
    };

    // One to-do item as the section shows it: the first line, at most kMaxTodoCodePoints long.
    std::string shownTodo(std::string_view item) {
      const std::string_view line = item.substr(0, item.find('\n'));
      std::string shown = StringUtils::truncateUtf8CodePoints(line, kMaxTodoCodePoints);
      if (shown.size() < item.size()) {
        shown += "\u2026";
      }
      return shown;
    }

  } // namespace

  std::string clockPopupDate(const DateTimeParts& parts, const CalendarNames& names) {
    return formatDateTime(parts, "dddd, MMMM dd, yyyy", names);
  }

  std::string uptimeText(double seconds) {
    const auto total =
        std::isfinite(seconds) && seconds > 0.0 ? static_cast<std::int64_t>(std::min(seconds, kMaxUptimeSeconds)) : 0;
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
      text += std::format("  {}. {}", i + 1, shownTodo(unfinished[i]));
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

  std::optional<std::string> readRegularFile(const std::filesystem::path& path, std::size_t limit) {
    // Checked before opening, so a FIFO (whose open waits for a writer) or a device is never opened.
    std::error_code error;
    if (std::filesystem::status(path, error).type() != std::filesystem::file_type::regular) {
      return std::nullopt;
    }
    // Non-blocking in case the path was swapped for a FIFO since; fstat then rejects it.
    const FileDescriptor fd(::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY));
    if (fd.get() < 0) {
      return std::nullopt;
    }
    struct stat info{};
    if (::fstat(fd.get(), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0
        || static_cast<std::uint64_t>(info.st_size) > limit) {
      return std::nullopt;
    }
    std::string text;
    // procfs reports 0 for its files, so the size is a hint; the read stops one byte past the limit.
    text.reserve(static_cast<std::size_t>(info.st_size));
    char chunk[4096];
    while (true) {
      const ssize_t count = ::read(fd.get(), chunk, sizeof(chunk));
      if (count < 0) {
        if (errno == EINTR) {
          continue;
        }
        return std::nullopt;
      }
      if (count == 0) {
        return text;
      }
      text.append(chunk, static_cast<std::size_t>(count));
      if (text.size() > limit) {
        return std::nullopt;
      }
    }
  }

  const std::vector<std::string>& TodoFile::unfinished(const std::filesystem::path& path) {
    std::optional<Stamp> stamp;
    if (struct stat info{}; !path.empty() && ::stat(path.c_str(), &info) == 0) {
      stamp = Stamp{
          .path = path,
          .device = static_cast<std::uint64_t>(info.st_dev),
          .inode = static_cast<std::uint64_t>(info.st_ino),
          .size = static_cast<std::int64_t>(info.st_size),
          .mtimeSec = static_cast<std::int64_t>(info.st_mtim.tv_sec),
          .mtimeNsec = static_cast<std::int64_t>(info.st_mtim.tv_nsec),
      };
    }
    if (stamp.has_value() && stamp == m_stamp) {
      return m_unfinished;
    }
    m_stamp = stamp;
    m_unfinished.clear();
    if (!stamp.has_value()) {
      return m_unfinished;
    }
    if (const auto text = readRegularFile(path, kMaxBytes); text.has_value()) {
      m_unfinished = unfinishedTodos(*text);
    } else {
      kLog.debug("cannot read the to-do list {}", path.string());
    }
    return m_unfinished;
  }

  ClockPopupData readClockPopupData(const CalendarNames& names, TodoFile& todos) {
    ClockPopupData data;
    data.date = clockPopupDate(localParts(std::chrono::system_clock::now()), names);

    // Number("") is 0 in DateTime.qml, so an unreadable file shows no uptime rather than an error.
    const std::optional<std::string> uptime = readRegularFile("/proc/uptime", 256);
    data.uptime = uptimeText(uptime.has_value() ? parseUptime(*uptime).value_or(0.0) : 0.0);

    data.todos = todoSectionText(todos.unfinished(todoFilePath(std::getenv("XDG_STATE_HOME"), std::getenv("HOME"))));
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
