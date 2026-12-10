// ClockSource (what it publishes and when it ticks) and the ClockWidget's layout and pixels.

#include "ii/bar/clock.h"
#include "ii/kit/appearance.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <chrono>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace {

  using namespace ii::bar;
  using ii::kit::Appearance;

  // A clock that is told what time it is.
  struct FakeTime {
    std::chrono::system_clock::time_point now{std::chrono::seconds(1'796'990'400)}; // 2026-12-11 12:00:00 UTC
    int hourOffset = 7;                                                             // Asia/Saigon

    ClockSource::Environment environment() {
      return ClockSource::Environment{
          .now = [this] { return now; },
          .parts =
              [this](std::chrono::system_clock::time_point time) {
                const auto local = time + std::chrono::hours(hourOffset);
                const auto days = std::chrono::floor<std::chrono::days>(local);
                const std::chrono::year_month_day date{days};
                const std::chrono::hh_mm_ss<std::chrono::milliseconds> clock{
                    std::chrono::duration_cast<std::chrono::milliseconds>(local - days)
                };
                DateTimeParts parts;
                parts.year = static_cast<int>(date.year());
                parts.month = static_cast<int>(static_cast<unsigned>(date.month()));
                parts.day = static_cast<int>(static_cast<unsigned>(date.day()));
                parts.weekday = static_cast<int>(std::chrono::weekday{days}.c_encoding());
                parts.hour = static_cast<int>(clock.hours().count());
                parts.minute = static_cast<int>(clock.minutes().count());
                parts.second = static_cast<int>(clock.seconds().count());
                parts.millisecond = static_cast<int>(clock.subseconds().count());
                return parts;
              },
          .names = CalendarNames::english(),
      };
    }
  };

  void options() {
    const ClockOptions defaults = ClockOptions::fromJson(nlohmann::json::object());
    TEST_CHECK(defaults == ClockOptions{});
    TEST_CHECK(defaults.timeFormat == "hh:mm" && defaults.dateFormat == "ddd, dd/MM" && !defaults.secondPrecision);
    TEST_CHECK(!defaults.ticksEverySecond());

    const auto json =
        nlohmann::json::parse(R"({"time":{"format":"h:mm:ss AP","dateFormat":"dddd","secondPrecision":false}})");
    const ClockOptions read = ClockOptions::fromJson(json);
    TEST_CHECK(read.timeFormat == "h:mm:ss AP" && read.dateFormat == "dddd");
    TEST_CHECK(read.ticksEverySecond()); // the format shows seconds

    ClockOptions precise;
    precise.secondPrecision = true;
    TEST_CHECK(precise.ticksEverySecond());
    // A wrong type keeps the default.
    TEST_CHECK(ClockOptions::fromJson(nlohmann::json::parse(R"({"time":{"format":5}})")).timeFormat == "hh:mm");
  }

  void source() {
    FakeTime time;
    ClockSource source(time.environment());
    TEST_CHECK(!source.ticking());

    std::vector<ClockTexts> seen;
    auto subscription = source.subscribe([&seen](const ClockTexts& texts) { seen.push_back(texts); });
    // The first listener primes the text and arms the timer.
    TEST_CHECK(source.ticking());
    // Even minute-only formats recheck wall time within a second after resume or a clock step.
    TEST_CHECK(TimerManager::instance().pollTimeoutMs() <= 1000);
    TEST_CHECK(source.texts().time == "19:00");
    TEST_CHECK(source.texts().longDate == "Fri, 11/12");
    TEST_CHECK(seen.size() == 1);

    // A tick in the same minute publishes nothing.
    time.now += std::chrono::seconds(20);
    source.tick();
    TEST_CHECK(seen.size() == 1);
    // The next minute does.
    time.now += std::chrono::seconds(45);
    source.tick();
    TEST_CHECK(seen.size() == 2 && seen.back().time == "19:01");
    // So does the next day, with the date.
    time.now += std::chrono::hours(6);
    source.tick();
    TEST_CHECK(seen.back().time == "01:01" && seen.back().longDate == "Sat, 12/12");

    // Options change the text at once.
    ClockOptions twelve;
    twelve.timeFormat = "h:mm AP";
    twelve.dateFormat = "dd/MM/yyyy";
    source.setOptions(twelve);
    TEST_CHECK(source.texts().time == "1:01 AM" && source.texts().longDate == "12/12/2026");

    // Without listeners the next tick stops the timer.
    subscription.reset();
    source.tick();
    TEST_CHECK(!source.ticking());
    // A new listener gets the current text even though the clock stood still.
    time.now += std::chrono::hours(1);
    auto again = source.subscribe([](const ClockTexts&) {});
    TEST_CHECK(source.ticking() && source.texts().time == "2:01 AM");
  }

  void widget(gl_test::Harness& harness) {
    const Appearance appearance;
    FakeTime time;
    ClockSource source(time.environment());
    auto renderer = ii_test::makeRenderer(harness);

    Node root;
    root.setSize(360.0F, 40.0F);
    auto* clock = static_cast<ClockWidget*>(root.addChild(std::make_unique<ClockWidget>(appearance, source)));
    TEST_CHECK(source.ticking());
    TEST_CHECK(clock->timeText() == "19:00");
    TEST_CHECK(clock->dateText() == "Fri, 11/12");
    TEST_NEAR(clock->flexGrow(), 1.0F, 0.0F);

    const auto unconstrained = LayoutConstraints::unconstrained();
    const LayoutSize full = clock->measure(renderer, unconstrained);
    TEST_NEAR(full.height, 40.0F, 0.0F);
    const float timeWidth = clock->children()[0]->measure(renderer, unconstrained).width;
    const float dotWidth = clock->children()[1]->measure(renderer, unconstrained).width;
    const float dateWidth = clock->children()[2]->measure(renderer, unconstrained).width;
    TEST_NEAR(full.width, timeWidth + dotWidth + dateWidth + 8.0F, 0.01F);
    TEST_CHECK(timeWidth > 0.0F && dotWidth > 0.0F && dateWidth > timeWidth * 0.5F);

    // Centred in the room it is given, items 4 px apart and centred across the bar.
    clock->arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = 360.0F, .height = 40.0F});
    const float left = (360.0F - full.width) / 2.0F;
    TEST_NEAR(clock->children()[0]->x(), left, 0.01F);
    TEST_NEAR(clock->children()[1]->x(), left + timeWidth + 4.0F, 0.01F);
    TEST_NEAR(clock->children()[2]->x(), left + timeWidth + dotWidth + 8.0F, 0.01F);
    for (const auto& child : clock->children()) {
      TEST_NEAR(child->y() + child->height() / 2.0F, 20.0F, 0.6F);
    }

    // The date and bullet are left out of a short bar.
    clock->setShowDate(false);
    TEST_CHECK(!clock->showDate());
    TEST_NEAR(clock->measure(renderer, unconstrained).width, timeWidth, 0.01F);
    clock->arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = 360.0F, .height = 40.0F});
    TEST_NEAR(clock->children()[0]->x(), (360.0F - timeWidth) / 2.0F, 0.01F);

    // The text follows the clock without a rebuild.
    clock->setShowDate(true);
    time.now += std::chrono::minutes(5);
    source.tick();
    TEST_CHECK(clock->timeText() == "19:05");
    const float widthAfter = clock->measure(renderer, unconstrained).width;
    TEST_NEAR(widthAfter, full.width, 4.0F);

    // It paints something in the middle of the bar and nothing at the edges.
    root.layout(renderer);
    for (const float scale : {1.0F, 2.0F}) {
      const gl_test::Image image = harness.render(root, 360.0F, 40.0F, scale);
      TEST_CHECK(ii_test::alphaSum(image) > 10.0F * scale * scale);
      TEST_NEAR(image.at(0, 20).a, 0.0F, 0.0F);
      TEST_NEAR(image.at(static_cast<std::uint32_t>(359 * scale), 20).a, 0.0F, 0.0F);
    }

    // Dropping the widget stops the listening.
    (void)root.removeChild(clock);
    source.tick();
    TEST_CHECK(!source.ticking());
  }

} // namespace

int main() {
  options();
  source();
  gl_test::Harness harness;
  if (!harness.init()) {
    return 77;
  }
  widget(harness);
  return 0;
}
