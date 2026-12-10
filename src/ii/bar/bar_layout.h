#pragma once

#include <cstdint>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <vector>

namespace ii::bar {

  // bar.cornerStyle in end-4's Config.qml.
  inline constexpr int kCornerStyleHug = 0;
  inline constexpr int kCornerStylePlain = 2;
  inline constexpr int kCornerStyleFloat = 1;

  // The `bar.*` keys of config.json (and interactions.deadPixelWorkaround) that shape the horizontal bar, with the
  // defaults of reference/end4/defaults/config.json.
  struct BarOptions {
    struct AutoHide {
      bool enable = false;
      int hoverRegionWidth = 2;
      bool pushWindows = false;
      bool showWhenPressingSuper = true;
      int superDelayMs = 140;
      bool operator==(const AutoHide&) const = default;
    };

    bool bottom = false;
    int cornerStyle = kCornerStyleHug;
    bool showBackground = true;
    bool borderless = false;
    bool floatStyleShadow = true;
    bool verbose = true;
    // Phase 2 draws the vertical bar; the horizontal one is not loaded while this is set.
    bool vertical = false;
    bool deadPixelWorkaround = false;
    AutoHide autoHide;
    // Output (connector) names the bar appears on; every output when empty.
    std::vector<std::string> screenList;

    [[nodiscard]] bool floating() const noexcept { return cornerStyle == kCornerStyleFloat; }
    [[nodiscard]] bool hugging() const noexcept { return cornerStyle == kCornerStyleHug; }
    // True when the bar shows on the output with this connector name.
    [[nodiscard]] bool showsOn(const std::string& connector) const;

    // Reads the options out of a config.json document. A key that is missing or of the wrong type keeps its default,
    // as does anything out of range.
    [[nodiscard]] static BarOptions fromJson(const nlohmann::json& root);

    bool operator==(const BarOptions&) const = default;
  };

  // BarContent.qml's useShortenedForm: 0 on a wide screen, 1 up to 1200 px, 2 up to 1000 px.
  enum class ShortenedForm : std::uint8_t { None = 0, Shortened = 1, HellaShortened = 2 };

  [[nodiscard]] ShortenedForm shortenedFormFor(float screenWidth) noexcept;
  // The width of the two groups beside the workspaces (BarContent.qml's centerSideModuleWidth).
  [[nodiscard]] float centerSideModuleWidth(ShortenedForm form, bool verbose) noexcept;

  struct BarRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool operator==(const BarRect&) const = default;
  };

  // What the layer surface of Bar.qml asks the compositor for.
  struct SurfaceSpec {
    std::uint32_t anchor = 0; // LayerShellAnchor bits
    std::uint32_t height = 0;
    std::int32_t exclusiveZone = 0;
    std::int32_t marginRight = 0;
    std::int32_t marginBottom = 0;
    bool operator==(const SurfaceSpec&) const = default;
  };

  // `mustShow`: the pointer is over the bar or the super key is held (Bar.qml's mustShow).
  [[nodiscard]] SurfaceSpec surfaceSpec(const BarOptions& options, bool mustShow);

  // Vertical placement inside the surface. The surface is the bar plus one screen-rounding strip for the corner
  // decorators, whether or not they are drawn.
  struct BarMetrics {
    float barHeight = 0.0F;       // Appearance.sizes.barHeight
    float surfaceHeight = 0.0F;   // barHeight + screenRounding
    float contentY = 0.0F;        // top of BarContent when shown
    float decoratorY = 0.0F;      // top of the corner decorators when shown
    float backgroundInset = 0.0F; // gap between BarContent and its background (floating bar)
    float hiddenOffset = 0.0F;    // how far BarContent slides to hide: up for a top bar, down for a bottom one
  };

  [[nodiscard]] BarMetrics metricsFor(const BarOptions& options) noexcept;

  // Input region of the surface (Bar.qml's mask): BarContent widened by hoverRegionWidth above and below, clipped to
  // the surface. A hidden bar keeps only the strip along the screen edge, which is what reveals it.
  [[nodiscard]] std::vector<BarRect> inputRegion(const BarOptions& options, int surfaceWidth, bool hidden);

  [[nodiscard]] inline bool isHidden(const BarOptions& options, bool mustShow) noexcept {
    return options.autoHide.enable && !mustShow;
  }

} // namespace ii::bar
