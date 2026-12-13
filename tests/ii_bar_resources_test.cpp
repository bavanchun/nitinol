// ResourcesWidget: the readings, the warning and visibility rules, the width animation, polling and the pixels.

#include "ii/bar/resources.h"
#include "ii/kit/appearance.h"
#include "render/animation/animation_manager.h"
#include "render/core/renderer.h"
#include "render/scene/node.h"
#include "system/system_monitor_service.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <chrono>
#include <limits>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>

namespace {

  using ii::bar::ResourceItem;
  using ii::bar::ResourceReading;
  using ii::bar::ResourcesData;
  using ii::bar::ResourcesOptions;
  using ii::bar::ResourcesWidget;
  using ii::bar::ShortenedForm;
  using ii::kit::Appearance;
  using namespace std::chrono_literals;

  void optionsCase() {
    const ResourcesOptions defaults;
    TEST_CHECK(defaults.alwaysShowSwap && defaults.alwaysShowCpu);
    TEST_CHECK(defaults.memoryWarningThreshold == 95 && defaults.swapWarningThreshold == 85);
    TEST_CHECK(defaults.cpuWarningThreshold == 90 && defaults.updateIntervalMs == 3000);

    const auto parsed = ResourcesOptions::fromJson(nlohmann::json::parse(R"({
      "bar": {"resources": {"alwaysShowSwap": false, "alwaysShowCpu": false, "memoryWarningThreshold": 70,
                            "swapWarningThreshold": 60, "cpuWarningThreshold": 50},
              "tooltips": {"clickToShow": true}},
      "resources": {"updateInterval": 1500}})"));
    TEST_CHECK(!parsed.alwaysShowSwap && !parsed.alwaysShowCpu);
    TEST_CHECK(parsed.memoryWarningThreshold == 70 && parsed.swapWarningThreshold == 60);
    TEST_CHECK(parsed.cpuWarningThreshold == 50 && parsed.updateIntervalMs == 1500 && !parsed.hoverPopup);

    // A stray value never reaches the widget.
    const auto bad = ResourcesOptions::fromJson(nlohmann::json::parse(R"({
      "bar": {"resources": {"alwaysShowSwap": "yes", "memoryWarningThreshold": -4}},
      "resources": {"updateInterval": 0}})"));
    TEST_CHECK(bad == ResourcesOptions{});
  }

  void readingCase() {
    SystemStats stats;
    stats.ramUsagePercent = 42.0;
    stats.swapUsedMb = 512;
    stats.swapTotalMb = 2048;
    stats.cpuUsagePercent = 7.5;
    const ResourceReading reading = ii::bar::resourceReadingFrom(stats);
    TEST_NEAR(reading.memory, 0.42, 1e-9);
    TEST_NEAR(reading.swap, 0.25, 1e-9);
    TEST_NEAR(reading.cpu, 0.075, 1e-9);

    // No swap at all is 0 %, and nothing leaves 0..1.
    stats.swapTotalMb = 0;
    stats.ramUsagePercent = 140.0;
    stats.cpuUsagePercent = -3.0;
    const ResourceReading odd = ii::bar::resourceReadingFrom(stats);
    TEST_NEAR(odd.swap, 0.0, 0.0);
    TEST_NEAR(odd.memory, 1.0, 0.0);
    TEST_NEAR(odd.cpu, 0.0, 0.0);

    // Without a monitor, or before its first sample, there is no reading.
    TEST_CHECK(!ii::bar::resourceReadingFrom(static_cast<const SystemMonitorService*>(nullptr)).has_value());
  }

  void rulesCase() {
    TEST_CHECK(ii::bar::isResourceWarning(0.95, 95));
    TEST_CHECK(!ii::bar::isResourceWarning(0.949, 95));
    TEST_CHECK(ii::bar::isResourceWarning(1.0, 100));
    TEST_CHECK(ii::bar::resourcePercentText(std::numeric_limits<double>::quiet_NaN()) == "0");
    TEST_CHECK(ii::bar::resourcePercentText(0.0) == "0");
    TEST_CHECK(ii::bar::resourcePercentText(1.0) == "100");
    TEST_CHECK(ii::bar::resourcePercentText(0.126) == "13");
    TEST_CHECK(ii::bar::resourcePercentText(0.124) == "12");

    // Swap and CPU make room for a track's title. Stock options: both always shown, but swap only when it is used.
    const ResourcesOptions stock;
    const std::optional<std::string> none;
    const std::optional<std::string> title = "Song";
    const std::optional<std::string> empty = "";
    using ii::bar::resourceVisibility;
    auto v = resourceVisibility(stock, 0.0, none, false);
    TEST_CHECK(v.memory && v.swap && v.cpu);
    v = resourceVisibility(stock, 0.0, title, false);
    TEST_CHECK(v.memory && !v.swap && v.cpu);
    v = resourceVisibility(stock, 0.3, title, false);
    TEST_CHECK(v.swap && v.cpu);
    // A player with an empty title counts as a player for swap and as no title for CPU.
    v = resourceVisibility(ResourcesOptions{.alwaysShowSwap = false, .alwaysShowCpu = false}, 0.3, empty, false);
    TEST_CHECK(!v.swap && v.cpu);
    v = resourceVisibility(ResourcesOptions{.alwaysShowSwap = false, .alwaysShowCpu = false}, 0.3, title, false);
    TEST_CHECK(!v.swap && !v.cpu);
    v = resourceVisibility(ResourcesOptions{.alwaysShowSwap = false, .alwaysShowCpu = false}, 0.0, none, false);
    TEST_CHECK(v.swap && v.cpu);
    // The hella-shortened form shows everything.
    v = resourceVisibility(ResourcesOptions{.alwaysShowSwap = false, .alwaysShowCpu = false}, 0.0, title, true);
    TEST_CHECK(v.memory && v.swap && v.cpu);
  }

  struct Fixture {
    Appearance appearance;
    ResourcesData data;
    int reads = 0;
  };

  float measuredWidth(ResourcesWidget& widget, Renderer& renderer) {
    const LayoutSize size = widget.measure(renderer, LayoutConstraints::unconstrained());
    widget.arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = size.width, .height = size.height});
    return size.width;
  }

  void layoutCase(gl_test::Harness& harness) {
    Fixture f;
    f.data.reading = ResourceReading{.memory = 0.5, .swap = 0.1, .cpu = 0.2};
    ResourcesWidget widget(f.appearance, ResourcesOptions{}, [&] {
      ++f.reads;
      return f.data;
    });
    auto renderer = ii_test::makeRenderer(harness);

    // All three items shown (no player): 4 px each side, 6 px before the second and third.
    float width = measuredWidth(widget, renderer);
    const float row = widget.memory().rowWidth();
    TEST_CHECK(row > ResourceItem::kDiscSize + ResourceItem::kSpacing);
    TEST_NEAR(width, 8.0F + 12.0F + 3.0F * row, 0.01F);
    TEST_NEAR(widget.height(), 40.0F, 0.0F);
    TEST_NEAR(widget.memory().x(), 4.0F, 0.01F);
    TEST_NEAR(widget.swap().x(), 4.0F + row + 6.0F, 0.01F);
    TEST_NEAR(widget.cpu().x(), 4.0F + 2.0F * row + 12.0F, 0.01F);
    TEST_NEAR(widget.memory().y(), 0.0F, 0.0F);
    // In a group the widget gets the 30 px inside; its bar-high items stay centred on it, 5 px over each edge, as the
    // QML RowLayout centres the 40 px Resources item.
    widget.arrange(renderer, LayoutRect{.x = 0.0F, .y = 5.0F, .width = width, .height = 30.0F});
    widget.layout(renderer);
    TEST_NEAR(widget.memory().y(), -5.0F, 0.0F);
    TEST_NEAR(widget.cpu().y(), -5.0F, 0.0F);
    measuredWidth(widget, renderer);
    TEST_CHECK(widget.memory().percentText() == "50" && widget.swap().percentText() == "10");
    TEST_CHECK(widget.cpu().percentText() == "20");

    // A track with a title: swap (nothing in it) gives way, and takes its margin with it.
    f.data.reading.swap = 0.0;
    f.data.mediaTitle = "Song";
    widget.refresh();
    width = measuredWidth(widget, renderer);
    TEST_NEAR(width, 8.0F + 6.0F + 2.0F * row, 0.01F);
    TEST_CHECK(!widget.swap().visible() && widget.cpu().visible());
    TEST_NEAR(widget.cpu().x(), 4.0F + row + 6.0F, 0.01F);

    // In the hella-shortened form everything shows and the widget wants the rest of its group.
    widget.setShortenedForm(ShortenedForm::HellaShortened);
    width = measuredWidth(widget, renderer);
    TEST_NEAR(width, 8.0F + 12.0F + 3.0F * row, 0.01F);
    TEST_NEAR(widget.flexGrow(), 1.0F, 0.0F);
    widget.setShortenedForm(ShortenedForm::None);
    TEST_NEAR(widget.flexGrow(), 0.0F, 0.0F);
  }

  void updateCase() {
    Fixture f;
    f.data.reading = ResourceReading{.memory = 0.5};
    ResourcesWidget widget(f.appearance, ResourcesOptions{}, [&] {
      ++f.reads;
      return f.data;
    });
    TEST_CHECK(f.reads == 1);

    // Nothing changed: no redraw and no layout.
    widget.clearDirty();
    widget.refresh();
    TEST_CHECK(f.reads == 2);
    TEST_CHECK(!widget.layoutDirty());
    f.data.reading.memory = 0.6;
    widget.refresh();
    TEST_CHECK(widget.layoutDirty());
    TEST_CHECK(widget.memory().percentText() == "60");

    // The warning follows the thresholds, from the options too.
    f.data.reading.memory = 0.96;
    widget.refresh();
    TEST_CHECK(widget.memory().warning());
    widget.setOptions(ResourcesOptions{.memoryWarningThreshold = 99});
    TEST_CHECK(!widget.memory().warning());

    // Polling reads once per update interval (3 s) and always on the first call.
    const auto t0 = std::chrono::steady_clock::now();
    f.reads = 0;
    widget.poll(t0);
    TEST_CHECK(f.reads == 1);
    widget.poll(t0 + 1s);
    widget.poll(t0 + 2999ms);
    TEST_CHECK(f.reads == 1);
    widget.poll(t0 + 3s);
    TEST_CHECK(f.reads == 2);
    widget.poll(t0 + 5s);
    TEST_CHECK(f.reads == 2);
    widget.poll(t0 + 6s);
    TEST_CHECK(f.reads == 3);
    TEST_CHECK(widget.updateInterval() == 3000ms);
    widget.setPollingEnabled(false);
    widget.refresh();
    widget.poll(t0 + 10s);
    TEST_CHECK(f.reads == 3);
    widget.setPollingEnabled(true);
    TEST_CHECK(f.reads == 4);

    Node parent;
    int hiddenReads = 0;
    auto child = std::make_unique<ResourcesWidget>(f.appearance, ResourcesOptions{}, [&] {
      ++hiddenReads;
      return ResourcesData{};
    });
    auto* childPtr = static_cast<ResourcesWidget*>(parent.addChild(std::move(child)));
    parent.setVisible(false);
    childPtr->refresh();
    childPtr->poll(t0 + 10s);
    TEST_CHECK(hiddenReads == 1);
  }

  void animationCase(gl_test::Harness& harness) {
    auto renderer = ii_test::makeRenderer(harness);
    Fixture f;
    f.data.reading = ResourceReading{.memory = 0.5, .swap = 0.1, .cpu = 0.2};

    // Motion off: every animation lands at once.
    {
      ii_test::MotionGuard instant(false);
      AnimationManager animations;
      Node root;
      root.setAnimationManager(&animations);
      auto* widget = static_cast<ResourcesWidget*>(
          root.addChild(std::make_unique<ResourcesWidget>(f.appearance, ResourcesOptions{}, [&] { return f.data; }))
      );
      measuredWidth(*widget, renderer);
      const float row = widget->swap().rowWidth();
      TEST_NEAR(widget->swap().width(), row, 0.01F);
      f.data.reading.swap = 0.0;
      f.data.mediaTitle = "Song";
      widget->refresh();
      TEST_NEAR(widget->swap().width(), 0.0F, 0.01F);
      TEST_CHECK(!widget->swap().visible());
      TEST_NEAR(widget->swap().rowX(), -row, 0.01F);
      f.data.mediaTitle.reset();
      widget->refresh();
      TEST_NEAR(widget->swap().width(), row, 0.01F);
      TEST_NEAR(widget->swap().rowX(), 0.0F, 0.01F);
    }

    // Slow motion: part way through, the row is moving and the width follows the QML binding, which keeps the item at
    // zero width while the row is still left of its resting place.
    {
      ii_test::MotionGuard slow(true, 0.01F);
      AnimationManager animations;
      Node root;
      root.setAnimationManager(&animations);
      f.data.mediaTitle.reset();
      auto* widget = static_cast<ResourcesWidget*>(
          root.addChild(std::make_unique<ResourcesWidget>(f.appearance, ResourcesOptions{}, [&] { return f.data; }))
      );
      measuredWidth(*widget, renderer);
      const float row = widget->swap().rowWidth();
      f.data.reading.swap = 0.0;
      f.data.mediaTitle = "Song";
      widget->refresh();
      TEST_CHECK(widget->animating());
      animations.tick(0.0F);
      TEST_CHECK(widget->swap().rowX() <= 0.0F);
      TEST_CHECK(widget->swap().width() > 0.0F && widget->swap().width() <= row);
      TEST_CHECK(widget->swap().visible());

      // Coming back while the row is still out: the width stays 0 until it gets there.
      Node second;
      second.setAnimationManager(&animations);
      f.data.mediaTitle = "Other";
      f.data.reading.swap = 0.0;
      auto* hidden = static_cast<ResourcesWidget*>(
          second.addChild(std::make_unique<ResourcesWidget>(f.appearance, ResourcesOptions{}, [&] { return f.data; }))
      );
      measuredWidth(*hidden, renderer);
      TEST_NEAR(hidden->swap().width(), 0.0F, 0.0F);
      f.data.mediaTitle.reset();
      hidden->refresh();
      animations.tick(0.0F);
      TEST_CHECK(hidden->animating());
      TEST_NEAR(hidden->swap().width(), 0.0F, 0.0F);
      TEST_CHECK(hidden->swap().rowX() < 0.0F);
    }
  }

  gl_test::Pixel densest(const gl_test::Image& image) {
    gl_test::Pixel best;
    for (std::uint32_t y = 0; y < image.height; ++y) {
      for (std::uint32_t x = 0; x < image.width; ++x) {
        if (image.at(x, y).a > best.a) {
          best = image.at(x, y);
        }
      }
    }
    return best;
  }

  gl_test::Image drawItem(gl_test::Harness& harness, const Appearance& appearance, double fraction, float scale) {
    Node root;
    root.setSize(60.0F, 40.0F);
    auto* item = static_cast<ResourceItem*>(root.addChild(std::make_unique<ResourceItem>(appearance, "memory", 95)));
    item->setFraction(fraction);
    auto renderer = ii_test::makeRenderer(harness);
    item->measureContent(renderer);
    root.layout(renderer);
    return harness.render(root, 60.0F, 40.0F, scale);
  }

  void pixelCase(gl_test::Harness& harness) {
    const Appearance appearance;
    for (const float scale : {1.0F, 2.0F}) {
      // Below the threshold the pie is the secondary-container colour, at or above it the error colour.
      const gl_test::Pixel normal = densest(drawItem(harness, appearance, 0.5, scale));
      const Color base = appearance.colors().colOnSecondaryContainer;
      TEST_NEAR(normal.a, 1.0F, 0.05F);
      TEST_NEAR(normal.r, base.r, 0.06F);
      TEST_NEAR(normal.b, base.b, 0.06F);

      const gl_test::Pixel warning = densest(drawItem(harness, appearance, 0.97, scale));
      const Color error = appearance.colors().colError;
      TEST_NEAR(warning.a, 1.0F, 0.05F);
      TEST_NEAR(warning.r, error.r, 0.06F);
      TEST_NEAR(warning.b, error.b, 0.06F);

      // A resource at 0 still draws its disc: the half-alpha track is there, and nothing is outside the 20 px disc
      // centred in the 40 px height.
      const gl_test::Image empty = drawItem(harness, appearance, 0.0, scale);
      bool track = false;
      for (std::uint32_t x = 0; x < static_cast<std::uint32_t>(20.0F * scale); ++x) {
        const float alpha = empty.at(x, static_cast<std::uint32_t>(20.0F * scale)).a;
        track = track || (alpha > 0.4F && alpha < 0.6F);
      }
      TEST_CHECK(track);
      TEST_NEAR(empty.at(static_cast<std::uint32_t>(10 * scale), static_cast<std::uint32_t>(5 * scale)).a, 0.0F, 0.0F);
      TEST_NEAR(empty.at(static_cast<std::uint32_t>(10 * scale), static_cast<std::uint32_t>(35 * scale)).a, 0.0F, 0.0F);
    }
  }

} // namespace

int main() {
  optionsCase();
  readingCase();
  rulesCase();
  updateCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  layoutCase(harness);
  animationCase(harness);
  pixelCase(harness);
  return 0;
}
