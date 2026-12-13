// ClockWidgetPopup: the header date, DateTime.qml's uptime text, the to-do file and section, the file path, reading
// the data off the environment, and the content laid out and drawn for real.

#include "ii/bar/clock_format.h"
#include "ii/bar/clock_popup.h"
#include "ii/kit/appearance.h"
#include "ii/kit/popup_rows.h"
#include "ii/kit/styled_text.h"
#include "tests/ii_popup_test_support.h"
#include "tests/test_check.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

  using ii::bar::ClockPopupData;
  using ii::kit::Appearance;

  void dateCase() {
    const ii::bar::DateTimeParts parts{.year = 2026, .month = 12, .day = 3, .weekday = 4, .hour = 9, .minute = 5};
    TEST_CHECK(ii::bar::clockPopupDate(parts, ii::bar::CalendarNames::english()) == "Thursday, December 03, 2026");
  }

  void uptimeCase() {
    using ii::bar::uptimeText;
    TEST_CHECK(uptimeText(0.0) == "0m");
    TEST_CHECK(uptimeText(59.9) == "0m");
    TEST_CHECK(uptimeText(61.0) == "1m");
    TEST_CHECK(uptimeText(3600.0) == "1h");
    TEST_CHECK(uptimeText(3660.0) == "1h, 1m");
    TEST_CHECK(uptimeText(86400.0) == "1d");
    TEST_CHECK(uptimeText(86400.0 + 120.0) == "1d, 2m");
    TEST_CHECK(uptimeText(2 * 86400.0 + 3 * 3600.0 + 4 * 60.0 + 5.5) == "2d, 3h, 4m");
    TEST_CHECK(uptimeText(-5.0) == "0m");
    // Past what an int64 holds (parseUptime takes "1e300"): capped at 9e18 s rather than overflowing.
    TEST_CHECK(uptimeText(1e300) == "104166666666666d, 16h");
    TEST_CHECK(uptimeText(9.0e18) == "104166666666666d, 16h");

    using ii::bar::parseUptime;
    TEST_NEAR(parseUptime("12345.67 98765.43\n"), 12345.67, 1e-9);
    TEST_NEAR(parseUptime("42\n"), 42.0, 0.0);
    TEST_CHECK(!parseUptime("").has_value());
    TEST_CHECK(!parseUptime("abc 1").has_value());
    TEST_CHECK(!parseUptime("-1 2").has_value());
  }

  void todoCase() {
    using ii::bar::unfinishedTodos;
    using Items = std::vector<std::string>;
    TEST_CHECK(
        unfinishedTodos(R"([{"content": "a", "done": false}, {"content": "b", "done": true},
                                   {"content": "c"}, {"content": "d", "done": 0}, {"content": "e", "done": "x"}])")
        == (Items{"a", "c", "d"})
    );
    // Values that are not strings print as JavaScript's template literal prints them.
    TEST_CHECK(
        unfinishedTodos(R"([{"done": false}, {"content": 7}, {"content": null}, {"content": {"x": 1}}, "bare"])")
        == (Items{"undefined", "7", "null", "[object Object]", "undefined"})
    );
    // Not a list, or not JSON: nothing.
    TEST_CHECK(unfinishedTodos(R"({"content": "a"})").empty());
    TEST_CHECK(unfinishedTodos("not json").empty());
    TEST_CHECK(unfinishedTodos("").empty());

    using ii::bar::todoSectionText;
    TEST_CHECK(todoSectionText({}) == "No pending tasks");
    // Each item shows its first line, cut to 200 code points (not bytes) with an ellipsis.
    TEST_CHECK(todoSectionText({"first\nsecond"}) == "  1. first\u2026");
    const std::string longItem(250, 'x');
    TEST_CHECK(todoSectionText({longItem}) == "  1. " + std::string(200, 'x') + "\u2026");
    std::string wide;
    for (int i = 0; i < 210; ++i) {
      wide += "\u00e9";
    }
    std::string wideShown;
    for (int i = 0; i < 200; ++i) {
      wideShown += "\u00e9";
    }
    TEST_CHECK(todoSectionText({wide}) == "  1. " + wideShown + "\u2026");
    TEST_CHECK(todoSectionText({std::string(200, 'y')}) == "  1. " + std::string(200, 'y'));
    TEST_CHECK(todoSectionText({"Buy milk", "Call mom"}) == "  1. Buy milk\n  2. Call mom");
    TEST_CHECK(todoSectionText({"a", "b", "c", "d", "e"}) == "  1. a\n  2. b\n  3. c\n  4. d\n  5. e");
    TEST_CHECK(
        todoSectionText({"a", "b", "c", "d", "e", "f", "g"})
        == "  1. a\n  2. b\n  3. c\n  4. d\n  5. e\n  ... and 2 more"
    );

    using ii::bar::todoFilePath;
    TEST_CHECK(todoFilePath("/state", "/home/u") == std::filesystem::path("/state/quickshell/user/todo.json"));
    TEST_CHECK(
        todoFilePath(nullptr, "/home/u") == std::filesystem::path("/home/u/.local/state/quickshell/user/todo.json")
    );
    TEST_CHECK(
        todoFilePath("relative", "/home/u") == std::filesystem::path("/home/u/.local/state/quickshell/user/todo.json")
    );
    TEST_CHECK(todoFilePath("", "").empty());
    TEST_CHECK(todoFilePath(nullptr, nullptr).empty());
  }

  std::filesystem::path makeTempDir() {
    std::string pattern = (std::filesystem::temp_directory_path() / "ii-clock-popup-XXXXXX").string();
    TEST_CHECK(mkdtemp(pattern.data()) != nullptr);
    return pattern;
  }

  void fileCase() {
    using ii::bar::readRegularFile;
    const std::filesystem::path dir = makeTempDir();
    const std::filesystem::path regular = dir / "todo.json";
    {
      std::ofstream file(regular);
      file << "[]";
    }
    TEST_CHECK(readRegularFile(regular, 16) == std::optional<std::string>("[]"));
    // Over the limit, a directory, a missing file: nothing.
    TEST_CHECK(!readRegularFile(regular, 1).has_value());
    TEST_CHECK(!readRegularFile(dir, 1024).has_value());
    TEST_CHECK(!readRegularFile(dir / "missing", 1024).has_value());
    // A device is never opened.
    TEST_CHECK(!readRegularFile("/dev/null", 1024).has_value());
    // A FIFO without a writer would block an open(); it is refused without waiting, directly and through a symlink.
    const std::filesystem::path fifo = dir / "fifo";
    TEST_CHECK(mkfifo(fifo.c_str(), 0600) == 0);
    TEST_CHECK(!readRegularFile(fifo, 1024).has_value());
    std::filesystem::create_symlink(fifo, dir / "link");
    TEST_CHECK(!readRegularFile(dir / "link", 1024).has_value());
    // procfs files report a size of 0 but still read.
    TEST_CHECK(ii::bar::parseUptime(readRegularFile("/proc/uptime", 256).value_or("")).has_value());

    // The to-do list: a FIFO or a file over the limit has no items, and later becomes readable once replaced.
    ii::bar::TodoFile todos;
    TEST_CHECK(todos.unfinished(fifo).empty());
    {
      std::ofstream file(regular, std::ios::trunc);
      file << "[" << std::string(ii::bar::TodoFile::kMaxBytes, ' ') << "]";
    }
    TEST_CHECK(todos.unfinished(regular).empty());
    {
      std::ofstream file(regular, std::ios::trunc);
      file << R"([{"content": "Ship it", "done": false}])";
    }
    TEST_CHECK(todos.unfinished(regular) == std::vector<std::string>{"Ship it"});
    // Unchanged: the same list again.
    TEST_CHECK(todos.unfinished(regular) == std::vector<std::string>{"Ship it"});
    std::filesystem::remove(regular);
    TEST_CHECK(todos.unfinished(regular).empty());
    TEST_CHECK(todos.unfinished({}).empty());
    std::filesystem::remove_all(dir);
  }

  void environmentCase() {
    // A private state directory with a to-do file.
    const std::filesystem::path state = makeTempDir();
    std::filesystem::create_directories(state / "quickshell" / "user");
    {
      std::ofstream file(state / "quickshell" / "user" / "todo.json");
      file << R"([{"content": "Write tests", "done": false}, {"content": "Old", "done": true}])";
    }
    TEST_CHECK(setenv("XDG_STATE_HOME", state.c_str(), 1) == 0);
    ii::bar::TodoFile todos;
    const ClockPopupData data = ii::bar::readClockPopupData(ii::bar::CalendarNames::english(), todos);
    TEST_CHECK(data.todos == "  1. Write tests");
    TEST_CHECK(!data.uptime.empty());
    TEST_CHECK(data.date.find(", ") != std::string::npos);

    // No file: nothing pending.
    std::filesystem::remove(state / "quickshell" / "user" / "todo.json");
    TEST_CHECK(ii::bar::readClockPopupData(ii::bar::CalendarNames::english(), todos).todos == "No pending tasks");
    std::filesystem::remove_all(state);
    unsetenv("XDG_STATE_HOME");
  }

  void pixelCase(gl_test::Harness& harness) {
    const Appearance appearance;
    const ClockPopupData data{
        .date = "Saturday, December 13, 2026",
        .uptime = "2d, 3h, 4m",
        .todos = "  1. Write tests\n  2. Review",
    };
    auto content = ii::bar::makeClockPopup(appearance, data);
    const gl_test::Image image = ii_popup_test::layoutAndRender(harness, *content);
    const auto& children = content->children();
    TEST_CHECK(children.size() == 3);
    auto* header = dynamic_cast<ii::kit::PopupHeaderRow*>(children[0].get());
    auto* uptime = dynamic_cast<ii::kit::PopupValueRow*>(children[1].get());
    TEST_CHECK(header != nullptr && header->labelText() == data.date);
    TEST_CHECK(uptime != nullptr && uptime->labelText() == "System uptime:" && uptime->valueText() == data.uptime);
    // The uptime row fills the column, 4 px under the header; the tasks follow 4 px lower.
    TEST_NEAR(uptime->width(), content->width(), 0.01F);
    TEST_NEAR(uptime->y(), header->height() + 4.0F, 0.01F);
    TEST_NEAR(children[2]->y(), uptime->y() + uptime->height() + 4.0F, 0.01F);

    // The "To Do:" row keeps its width, the two-line text right under it.
    const auto& tasks = children[2]->children();
    TEST_CHECK(tasks.size() == 2);
    auto* todoRow = dynamic_cast<ii::kit::PopupValueRow*>(tasks[0].get());
    auto* text = dynamic_cast<ii::kit::StyledText*>(tasks[1].get());
    TEST_CHECK(todoRow != nullptr && todoRow->labelText() == "To Do:" && !todoRow->value().visible());
    TEST_NEAR(todoRow->width(), todoRow->implicitWidth(), 0.01F);
    TEST_CHECK(text != nullptr && text->text() == data.todos);
    TEST_NEAR(text->y(), todoRow->height(), 0.01F);
    // Two lines are taller than the one-line row.
    TEST_CHECK(text->height() > todoRow->height());

    TEST_CHECK(ii_popup_test::alphaOver(image, *header) > 30.0F);
    TEST_CHECK(ii_popup_test::alphaOver(image, *uptime) > 30.0F);
    TEST_CHECK(ii_popup_test::alphaOver(image, *text) > 30.0F);
  }

  // With end-4's fonts the content is as large as Qt lays ClockWidgetPopup out: rows of 21 px (the 17 px symbol's line
  // box; the 16 and 15 px texts are 21 and 19), the two to-do lines 38 px, so 21 + 4 + 21 + 4 + 21 + 38 tall, and the
  // header as wide as the symbol, 5 px and the demi-bold date (Qt: 16.98 + 5 + 210.28).
  void qtSizeCase(gl_test::Harness& harness) {
    const Appearance appearance;
    const ClockPopupData data{
        .date = "Saturday, December 13, 2026",
        .uptime = "2d, 3h, 4m",
        .todos = "  1. Write tests\n  2. Review",
    };
    auto content = ii::bar::makeClockPopup(appearance, data);
    ii_popup_test::layoutAndRender(harness, *content);
    const auto& children = content->children();
    TEST_NEAR(children[0]->height(), 21.0F, 0.0F);
    TEST_NEAR(children[1]->height(), 21.0F, 0.0F);
    TEST_NEAR(children[2]->height(), 21.0F + 38.0F, 0.0F);
    TEST_NEAR(content->height(), 109.0F, 0.0F);
    TEST_NEAR(children[0]->width(), 232.27F, 3.0F);
    TEST_NEAR(content->width(), children[0]->width(), 0.01F);
  }

} // namespace

int main() {
  dateCase();
  uptimeCase();
  todoCase();
  fileCase();
  environmentCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  pixelCase(harness);
  if (ii_test::fontInstalled(Appearance().fonts().main) && ii_test::fontInstalled("Material Symbols Rounded")) {
    qtSizeCase(harness);
  } else {
    std::fprintf(stderr, "skipping Qt size checks: end-4's fonts are not installed\n");
  }
  return 0;
}
