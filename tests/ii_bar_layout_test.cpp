// The bar's options (config.json mapping), surface request, vertical metrics and input region, with no GL involved.
// argv[1] is end-4's defaults/config.json.

#include "ii/bar/bar_layout.h"
#include "shell/wayland/layer_surface.h"
#include "tests/test_check.h"

#include <cstdio>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace {

  using ii::bar::BarOptions;
  using ii::bar::BarRect;
  using ii::bar::ShortenedForm;
  using nlohmann::json;

  constexpr std::uint32_t kTop = LayerShellAnchor::Top | LayerShellAnchor::Left | LayerShellAnchor::Right;
  constexpr std::uint32_t kBottom = LayerShellAnchor::Bottom | LayerShellAnchor::Left | LayerShellAnchor::Right;

  void defaultsMatchEnd4(const std::string& path) {
    std::ifstream file(path);
    TEST_CHECK(file.good());
    const json defaults = json::parse(file);
    // The built-in defaults are the ones end-4 ships.
    TEST_CHECK(BarOptions::fromJson(defaults) == BarOptions{});
    TEST_CHECK(BarOptions::fromJson(json::object()) == BarOptions{});
    TEST_CHECK(BarOptions::fromJson(json(42)) == BarOptions{});
  }

  void readsEveryKey() {
    const json config = json::parse(R"({
      "bar": {
        "bottom": true, "cornerStyle": 1, "showBackground": false, "borderless": true, "floatStyleShadow": false,
        "verbose": false, "vertical": true,
        "autoHide": {"enable": true, "hoverRegionWidth": 7, "pushWindows": true,
                     "showWhenPressingSuper": {"enable": false, "delay": 250}},
        "screenList": ["DP-1", 3, "HDMI-A-1"]
      },
      "interactions": {"deadPixelWorkaround": {"enable": true}}
    })");
    const BarOptions options = BarOptions::fromJson(config);
    TEST_CHECK(options.bottom);
    TEST_CHECK(options.cornerStyle == 1);
    TEST_CHECK(options.floating());
    TEST_CHECK(!options.showBackground);
    TEST_CHECK(options.borderless);
    TEST_CHECK(!options.floatStyleShadow);
    TEST_CHECK(!options.verbose);
    TEST_CHECK(options.vertical);
    TEST_CHECK(options.deadPixelWorkaround);
    TEST_CHECK(options.autoHide.enable);
    TEST_CHECK(options.autoHide.hoverRegionWidth == 7);
    TEST_CHECK(options.autoHide.pushWindows);
    TEST_CHECK(!options.autoHide.showWhenPressingSuper);
    TEST_CHECK(options.autoHide.superDelayMs == 250);
    // A non-string entry is skipped.
    TEST_CHECK((options.screenList == std::vector<std::string>{"DP-1", "HDMI-A-1"}));
    TEST_CHECK(options.showsOn("DP-1"));
    TEST_CHECK(!options.showsOn("eDP-1"));
    TEST_CHECK(BarOptions{}.showsOn("anything"));
  }

  void wrongTypesKeepDefaults() {
    const json config = json::parse(R"({
      "bar": {"bottom": "yes", "cornerStyle": "float", "showBackground": 0, "verbose": null,
              "autoHide": {"enable": "true", "hoverRegionWidth": -3, "showWhenPressingSuper": {"delay": 1e12}},
              "screenList": "DP-1"},
      "interactions": {"deadPixelWorkaround": true}
    })");
    TEST_CHECK(BarOptions::fromJson(config) == BarOptions{});
  }

  void shortenedForms() {
    using ii::bar::centerSideModuleWidth;
    using ii::bar::shortenedFormFor;
    TEST_CHECK(shortenedFormFor(1920.0F) == ShortenedForm::None);
    TEST_CHECK(shortenedFormFor(1201.0F) == ShortenedForm::None);
    TEST_CHECK(shortenedFormFor(1200.0F) == ShortenedForm::Shortened);
    TEST_CHECK(shortenedFormFor(1001.0F) == ShortenedForm::Shortened);
    TEST_CHECK(shortenedFormFor(1000.0F) == ShortenedForm::HellaShortened);
    TEST_CHECK(shortenedFormFor(0.0F) == ShortenedForm::HellaShortened);
    TEST_NEAR(centerSideModuleWidth(ShortenedForm::None, true), 360.0F, 0.0F);
    TEST_NEAR(centerSideModuleWidth(ShortenedForm::None, false), 140.0F, 0.0F);
    TEST_NEAR(centerSideModuleWidth(ShortenedForm::Shortened, true), 280.0F, 0.0F);
    TEST_NEAR(centerSideModuleWidth(ShortenedForm::HellaShortened, false), 190.0F, 0.0F);
  }

  void surfaceRequests() {
    using ii::bar::surfaceSpec;
    BarOptions options;

    // Hugging bar at the top: 40 px reserved, plus the strip for the corner decorators in the surface.
    auto spec = surfaceSpec(options, false);
    TEST_CHECK(spec.anchor == kTop);
    TEST_CHECK(spec.height == 63U);
    TEST_CHECK(spec.exclusiveZone == 40);
    TEST_CHECK(spec.marginRight == 0 && spec.marginBottom == 0);

    options.bottom = true;
    TEST_CHECK(surfaceSpec(options, false).anchor == kBottom);

    // A floating bar is 10 px taller and reserves its gap on top of the 40 px.
    options = BarOptions{};
    options.cornerStyle = 1;
    spec = surfaceSpec(options, false);
    TEST_CHECK(spec.height == 73U);
    TEST_CHECK(spec.exclusiveZone == 45);
    options.cornerStyle = 2;
    spec = surfaceSpec(options, false);
    TEST_CHECK(spec.height == 40U + 23U);
    TEST_CHECK(spec.exclusiveZone == 40);

    // Auto-hide reserves nothing, except while revealed with pushWindows.
    options = BarOptions{};
    options.autoHide.enable = true;
    TEST_CHECK(surfaceSpec(options, false).exclusiveZone == 0);
    TEST_CHECK(surfaceSpec(options, true).exclusiveZone == 0);
    options.autoHide.pushWindows = true;
    TEST_CHECK(surfaceSpec(options, false).exclusiveZone == 0);
    TEST_CHECK(surfaceSpec(options, true).exclusiveZone == 40);
    options.cornerStyle = 1;
    TEST_CHECK(surfaceSpec(options, true).exclusiveZone == 45);

    // The dead pixel workaround pushes the surface one pixel off the right edge, and off the bottom edge for a
    // bottom bar.
    options = BarOptions{};
    options.deadPixelWorkaround = true;
    spec = surfaceSpec(options, false);
    TEST_CHECK(spec.marginRight == -1 && spec.marginBottom == 0);
    options.bottom = true;
    spec = surfaceSpec(options, false);
    TEST_CHECK(spec.marginRight == -1 && spec.marginBottom == -1);
  }

  void verticalMetrics() {
    using ii::bar::metricsFor;
    BarOptions options;
    auto metrics = metricsFor(options);
    TEST_NEAR(metrics.barHeight, 40.0F, 0.0F);
    TEST_NEAR(metrics.surfaceHeight, 63.0F, 0.0F);
    TEST_NEAR(metrics.contentY, 0.0F, 0.0F);
    TEST_NEAR(metrics.decoratorY, 40.0F, 0.0F);
    TEST_NEAR(metrics.backgroundInset, 0.0F, 0.0F);
    TEST_NEAR(metrics.hiddenOffset, -40.0F, 0.0F);

    options.bottom = true;
    metrics = metricsFor(options);
    TEST_NEAR(metrics.contentY, 23.0F, 0.0F);
    TEST_NEAR(metrics.decoratorY, 0.0F, 0.0F);
    TEST_NEAR(metrics.hiddenOffset, 40.0F, 0.0F);

    options.cornerStyle = 1;
    metrics = metricsFor(options);
    TEST_NEAR(metrics.barHeight, 50.0F, 0.0F);
    TEST_NEAR(metrics.surfaceHeight, 73.0F, 0.0F);
    TEST_NEAR(metrics.contentY, 23.0F, 0.0F);
    TEST_NEAR(metrics.backgroundInset, 5.0F, 0.0F);
    TEST_NEAR(metrics.hiddenOffset, 50.0F, 0.0F);
  }

  void inputRegions() {
    using ii::bar::inputRegion;
    BarOptions options;
    // Top bar: the bar and the hover margin below it; the corner decorators below that take no input.
    TEST_CHECK((inputRegion(options, 1920, false) == std::vector<BarRect>{{0, 0, 1920, 42}}));
    // Hidden: the strip along the screen edge.
    TEST_CHECK((inputRegion(options, 1920, true) == std::vector<BarRect>{{0, 0, 1920, 2}}));

    options.bottom = true;
    TEST_CHECK((inputRegion(options, 1920, false) == std::vector<BarRect>{{0, 21, 1920, 42}}));
    TEST_CHECK((inputRegion(options, 1920, true) == std::vector<BarRect>{{0, 61, 1920, 2}}));

    options.deadPixelWorkaround = true;
    TEST_CHECK((inputRegion(options, 1920, true) == std::vector<BarRect>{{0, 60, 1920, 3}}));
    options.deadPixelWorkaround = false;
    options.bottom = false;
    options.cornerStyle = 1;
    TEST_CHECK((inputRegion(options, 800, false) == std::vector<BarRect>{{0, 0, 800, 52}}));

    options.autoHide.hoverRegionWidth = 5;
    TEST_CHECK((inputRegion(options, 800, true) == std::vector<BarRect>{{0, 0, 800, 5}}));
    // Nothing to reveal it by without a hover margin.
    options.autoHide.hoverRegionWidth = 0;
    TEST_CHECK(inputRegion(options, 800, true).empty());
    TEST_CHECK(inputRegion(options, 0, false).empty());
  }

  void hiddenOnlyWhenAutoHideAndNotRevealed() {
    BarOptions options;
    TEST_CHECK(!ii::bar::isHidden(options, false));
    options.autoHide.enable = true;
    TEST_CHECK(ii::bar::isHidden(options, false));
    TEST_CHECK(!ii::bar::isHidden(options, true));
  }

} // namespace

int main(int argc, char* argv[]) {
  if (argc != 2) {
    std::fprintf(stderr, "ii_bar_layout_test: expected end-4's defaults/config.json\n");
    return 1;
  }
  defaultsMatchEnd4(argv[1]);
  readsEveryKey();
  wrongTypesKeepDefaults();
  shortenedForms();
  surfaceRequests();
  verticalMetrics();
  inputRegions();
  hiddenOnlyWhenAutoHideAndNotRevealed();
  return 0;
}
