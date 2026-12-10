#include "ii/bar/bar_layout.h"

#include "ii/kit/appearance.h"
#include "ii/kit/tokens.h"
#include "shell/wayland/layer_surface.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <nlohmann/json.hpp>

namespace ii::bar {

  namespace {

    using nlohmann::json;

    const json* find(const json& root, const char* pointer) {
      try {
        const json::json_pointer path(pointer);
        if (root.contains(path)) {
          return &root.at(path);
        }
      } catch (const json::exception&) {
      }
      return nullptr;
    }

    bool readBool(const json& root, const char* pointer, bool fallback) {
      const json* node = find(root, pointer);
      return node != nullptr && node->is_boolean() ? node->get<bool>() : fallback;
    }

    int readInt(const json& root, const char* pointer, int fallback, int minimum, int maximum) {
      const json* node = find(root, pointer);
      if (node == nullptr || !node->is_number()) {
        return fallback;
      }
      const double value = node->get<double>();
      if (!std::isfinite(value) || value < static_cast<double>(minimum) || value > static_cast<double>(maximum)) {
        return fallback;
      }
      return static_cast<int>(value);
    }

    std::vector<std::string> readStrings(const json& root, const char* pointer) {
      std::vector<std::string> result;
      const json* node = find(root, pointer);
      if (node == nullptr || !node->is_array()) {
        return result;
      }
      for (const auto& item : *node) {
        if (item.is_string()) {
          result.push_back(item.get<std::string>());
        }
      }
      return result;
    }

    constexpr int kMaxHoverRegion = 1000;
    constexpr int kMaxDelayMs = 60'000;

  } // namespace

  bool BarOptions::showsOn(const std::string& connector) const {
    return screenList.empty() || std::ranges::find(screenList, connector) != screenList.end();
  }

  BarOptions BarOptions::fromJson(const nlohmann::json& root) {
    BarOptions options;
    options.bottom = readBool(root, "/bar/bottom", options.bottom);
    // Any integer is kept: Bar.qml compares against 0 and 1 only, so another value behaves like "plain rectangle".
    options.cornerStyle = readInt(
        root, "/bar/cornerStyle", options.cornerStyle, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()
    );
    options.showBackground = readBool(root, "/bar/showBackground", options.showBackground);
    options.borderless = readBool(root, "/bar/borderless", options.borderless);
    options.floatStyleShadow = readBool(root, "/bar/floatStyleShadow", options.floatStyleShadow);
    options.verbose = readBool(root, "/bar/verbose", options.verbose);
    options.vertical = readBool(root, "/bar/vertical", options.vertical);
    options.deadPixelWorkaround =
        readBool(root, "/interactions/deadPixelWorkaround/enable", options.deadPixelWorkaround);
    options.autoHide.enable = readBool(root, "/bar/autoHide/enable", options.autoHide.enable);
    options.autoHide.hoverRegionWidth =
        readInt(root, "/bar/autoHide/hoverRegionWidth", options.autoHide.hoverRegionWidth, 0, kMaxHoverRegion);
    options.autoHide.pushWindows = readBool(root, "/bar/autoHide/pushWindows", options.autoHide.pushWindows);
    options.autoHide.showWhenPressingSuper =
        readBool(root, "/bar/autoHide/showWhenPressingSuper/enable", options.autoHide.showWhenPressingSuper);
    options.autoHide.superDelayMs =
        readInt(root, "/bar/autoHide/showWhenPressingSuper/delay", options.autoHide.superDelayMs, 0, kMaxDelayMs);
    options.screenList = readStrings(root, "/bar/screenList");
    return options;
  }

  ShortenedForm shortenedFormFor(float screenWidth) noexcept {
    if (tokens::sizes::barHellaShortenScreenWidthThreshold >= screenWidth) {
      return ShortenedForm::HellaShortened;
    }
    if (tokens::sizes::barShortenScreenWidthThreshold >= screenWidth) {
      return ShortenedForm::Shortened;
    }
    return ShortenedForm::None;
  }

  float centerSideModuleWidth(ShortenedForm form, bool verbose) noexcept {
    switch (form) {
    case ShortenedForm::HellaShortened:
      return tokens::sizes::barCenterSideModuleWidthHellaShortened;
    case ShortenedForm::Shortened:
      return tokens::sizes::barCenterSideModuleWidthShortened;
    case ShortenedForm::None:
      break;
    }
    return verbose ? 360.0F : 140.0F;
  }

  SurfaceSpec surfaceSpec(const BarOptions& options, bool mustShow) {
    SurfaceSpec spec;
    spec.anchor = LayerShellAnchor::Left
        | LayerShellAnchor::Right
        | (options.bottom ? LayerShellAnchor::Bottom : LayerShellAnchor::Top);
    spec.height = static_cast<std::uint32_t>(metricsFor(options).surfaceHeight);

    const bool reserves = !options.autoHide.enable || (mustShow && options.autoHide.pushWindows);
    spec.exclusiveZone = reserves
        ? static_cast<std::int32_t>(
              tokens::sizes::baseBarHeight + (options.floating() ? tokens::sizes::hyprlandGapsOut : 0.0F)
          )
        : 0;

    // The window overhangs the screen by one pixel on the edges it is anchored to at the right and bottom.
    if (options.deadPixelWorkaround) {
      spec.marginRight = -1;
      spec.marginBottom = options.bottom ? -1 : 0;
    }
    return spec;
  }

  BarMetrics metricsFor(const BarOptions& options) noexcept {
    BarMetrics metrics;
    metrics.barHeight = kit::Appearance::barHeight(options.cornerStyle);
    const auto rounding = static_cast<float>(tokens::rounding::screenRounding);
    metrics.surfaceHeight = metrics.barHeight + rounding;
    metrics.contentY = options.bottom
        ? metrics.surfaceHeight - metrics.barHeight - (options.deadPixelWorkaround ? 1.0F : 0.0F)
        : 0.0F;
    metrics.decoratorY = options.bottom ? metrics.contentY - rounding : metrics.contentY + metrics.barHeight;
    metrics.backgroundInset = options.floating() ? tokens::sizes::hyprlandGapsOut : 0.0F;
    metrics.hiddenOffset = options.bottom ? metrics.barHeight : -metrics.barHeight;
    return metrics;
  }

  std::vector<BarRect> inputRegion(const BarOptions& options, int surfaceWidth, bool hidden) {
    const BarMetrics metrics = metricsFor(options);
    const float hover = static_cast<float>(options.autoHide.hoverRegionWidth);
    const float contentTop = metrics.contentY + (hidden ? metrics.hiddenOffset : 0.0F);
    const float top = std::max(0.0F, contentTop - hover);
    const float bottom = std::min(metrics.surfaceHeight, contentTop + metrics.barHeight + hover);
    if (surfaceWidth <= 0 || bottom <= top) {
      return {};
    }
    return {BarRect{
        .x = 0,
        .y = static_cast<int>(std::lround(top)),
        .width = surfaceWidth,
        .height = static_cast<int>(std::lround(bottom - top)),
    }};
  }

} // namespace ii::bar
