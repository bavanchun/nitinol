#include "ii/kit/appearance.h"

#include "core/log.h"
#include "ii/kit/tokens.h"

#include <algorithm>
#include <cstdlib>
#include <cctype>
#include <exception>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>

namespace ii::kit {

  namespace {

    constexpr Logger kLog("ii-appearance");

    float clamp01(float value) { return std::clamp(value, 0.0F, 1.0F); }

    // Qt reads an 8-digit colour string as #AARRGGBB; the engine's parser reads #RRGGBBAA.
    bool parseQtColor(std::string_view text, Color& out) {
      while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
      while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
      if (text.empty() || text.front() != '#') return false;
      if (text.size() == 9) {
        std::string rotated = "#";
        rotated.append(text.substr(3));
        rotated.append(text.substr(1, 2));
        return tryParseHexColor(rotated, out);
      }
      return tryParseHexColor(text, out);
    }

    DerivedColors derive(const M3Colors& m3, const AppearanceOptions& options) {
      using color_utils::mix;
      using color_utils::solveOverlayColor;
      using color_utils::transparentize;

      const float contentTransparency = options.contentTransparency;
      const float backgroundTransparency = options.backgroundTransparency;
      const float overlay = 1.0F - contentTransparency;

      DerivedColors c;
      c.colSubtext = m3.outline;

      // Layer 0. colLayer0Hover and colLayer0Active call transparentize() without a percentage, as the QML
      // does, so they keep the mixed colour at alpha 0.
      c.colLayer0Base = mix(m3.background, m3.primary, options.extraBackgroundTint ? 0.99F : 1.0F);
      c.colLayer0 = transparentize(c.colLayer0Base, backgroundTransparency);
      c.colOnLayer0 = m3.onBackground;
      c.colLayer0Hover = transparentize(mix(c.colLayer0, c.colOnLayer0, 0.9F));
      c.colLayer0Active = transparentize(mix(c.colLayer0, c.colOnLayer0, 0.8F));
      c.colLayer0Border = mix(m3.outlineVariant, c.colLayer0, 0.4F);

      // Layer 1.
      c.colLayer1Base = m3.surfaceContainerLow;
      c.colLayer1 = solveOverlayColor(c.colLayer0Base, c.colLayer1Base, overlay);
      c.colOnLayer1 = m3.onSurfaceVariant;
      c.colOnLayer1Inactive = mix(c.colOnLayer1, c.colLayer1, 0.45F);
      c.colLayer1Hover = transparentize(mix(c.colLayer1, c.colOnLayer1, 0.92F), contentTransparency);
      c.colLayer1Active = transparentize(mix(c.colLayer1, c.colOnLayer1, 0.85F), contentTransparency);

      // Layer 2.
      c.colLayer2Base = m3.surfaceContainer;
      c.colOnLayer2 = m3.onSurface;
      c.colLayer2 = solveOverlayColor(c.colLayer1Base, c.colLayer2Base, overlay);
      c.colLayer2Hover = solveOverlayColor(c.colLayer1Base, mix(c.colLayer2Base, c.colOnLayer2, 0.90F), overlay);
      c.colLayer2Active = solveOverlayColor(c.colLayer1Base, mix(c.colLayer2Base, c.colOnLayer2, 0.80F), overlay);
      c.colLayer2Disabled = solveOverlayColor(c.colLayer1Base, mix(c.colLayer2Base, m3.background, 0.8F), overlay);
      c.colOnLayer2Disabled = mix(c.colOnLayer2, m3.background, 0.4F);

      // Layer 3.
      c.colLayer3Base = m3.surfaceContainerHigh;
      c.colOnLayer3 = m3.onSurface;
      c.colLayer3 = solveOverlayColor(c.colLayer2Base, c.colLayer3Base, overlay);
      c.colLayer3Hover = solveOverlayColor(c.colLayer2Base, mix(c.colLayer3Base, c.colOnLayer3, 0.90F), overlay);
      c.colLayer3Active = solveOverlayColor(c.colLayer2Base, mix(c.colLayer3Base, c.colOnLayer3, 0.80F), overlay);

      // Layer 4.
      c.colLayer4Base = m3.surfaceContainerHighest;
      c.colOnLayer4 = m3.onSurface;
      c.colLayer4 = solveOverlayColor(c.colLayer3Base, c.colLayer4Base, overlay);
      c.colLayer4Hover = solveOverlayColor(c.colLayer3Base, mix(c.colLayer4Base, c.colOnLayer4, 0.90F), overlay);
      c.colLayer4Active = solveOverlayColor(c.colLayer3Base, mix(c.colLayer4Base, c.colOnLayer4, 0.80F), overlay);

      // Primary.
      c.colPrimary = m3.primary;
      c.colOnPrimary = m3.onPrimary;
      c.colPrimaryHover = mix(c.colPrimary, c.colLayer1Hover, 0.87F);
      c.colPrimaryActive = mix(c.colPrimary, c.colLayer1Active, 0.7F);
      c.colPrimaryContainer = m3.primaryContainer;
      c.colOnPrimaryContainer = m3.onPrimaryContainer;
      c.colPrimaryContainerHover = mix(c.colPrimaryContainer, c.colOnPrimaryContainer, 0.9F);
      c.colPrimaryContainerActive = mix(c.colPrimaryContainer, c.colOnPrimaryContainer, 0.8F);

      // Secondary.
      c.colSecondary = m3.secondary;
      c.colSecondaryHover = mix(m3.secondary, c.colLayer1Hover, 0.85F);
      c.colSecondaryActive = mix(m3.secondary, c.colLayer1Active, 0.4F);
      c.colOnSecondary = m3.onSecondary;
      c.colSecondaryContainer = m3.secondaryContainer;
      c.colSecondaryContainerHover = mix(m3.secondaryContainer, m3.onSecondaryContainer, 0.90F);
      c.colSecondaryContainerActive = mix(m3.secondaryContainer, m3.onSecondaryContainer, 0.54F);
      c.colOnSecondaryContainer = m3.onSecondaryContainer;

      // Tertiary. The active container mixes with the layer 1 colour, not the on-container colour, in the QML.
      c.colTertiary = m3.tertiary;
      c.colTertiaryHover = mix(m3.tertiary, c.colLayer1Hover, 0.85F);
      c.colTertiaryActive = mix(m3.tertiary, c.colLayer1Active, 0.4F);
      c.colTertiaryContainer = m3.tertiaryContainer;
      c.colTertiaryContainerHover = mix(m3.tertiaryContainer, m3.onTertiaryContainer, 0.90F);
      c.colTertiaryContainerActive = mix(m3.tertiaryContainer, c.colLayer1Active, 0.54F);
      c.colOnTertiary = m3.onTertiary;
      c.colOnTertiaryContainer = m3.onTertiaryContainer;

      // Surface.
      c.colBackgroundSurfaceContainer = transparentize(m3.surfaceContainer, backgroundTransparency);
      c.colSurfaceContainerLow = solveOverlayColor(m3.background, m3.surfaceContainerLow, overlay);
      c.colSurfaceContainer = solveOverlayColor(m3.surfaceContainerLow, m3.surfaceContainer, overlay);
      c.colSurfaceContainerHigh = solveOverlayColor(m3.surfaceContainer, m3.surfaceContainerHigh, overlay);
      c.colSurfaceContainerHighest = solveOverlayColor(m3.surfaceContainerHigh, m3.surfaceContainerHighest, overlay);
      c.colSurfaceContainerHighestHover = mix(m3.surfaceContainerHighest, m3.onSurface, 0.95F);
      c.colSurfaceContainerHighestActive = mix(m3.surfaceContainerHighest, m3.onSurface, 0.85F);
      c.colOnSurface = m3.onSurface;
      c.colOnSurfaceVariant = m3.onSurfaceVariant;

      // Misc.
      c.colTooltip = m3.inverseSurface;
      c.colOnTooltip = m3.inverseOnSurface;
      c.colScrim = transparentize(m3.scrim, 0.5F);
      c.colShadow = transparentize(m3.shadow, 0.7F);
      c.colOutline = m3.outline;
      c.colOutlineVariant = m3.outlineVariant;
      c.colError = m3.error;
      c.colErrorHover = mix(m3.error, c.colLayer1Hover, 0.85F);
      c.colErrorActive = mix(m3.error, c.colLayer1Active, 0.7F);
      c.colOnError = m3.onError;
      c.colErrorContainer = m3.errorContainer;
      c.colErrorContainerHover = mix(m3.errorContainer, m3.onErrorContainer, 0.90F);
      c.colErrorContainerActive = mix(m3.errorContainer, m3.onErrorContainer, 0.70F);
      c.colOnErrorContainer = m3.onErrorContainer;
      return c;
    }

  } // namespace

  namespace color_utils {

    Color mix(const Color& a, const Color& b, float percentage) {
      const float rest = 1.0F - percentage;
      return Color{
          .r = clamp01(percentage * a.r + rest * b.r),
          .g = clamp01(percentage * a.g + rest * b.g),
          .b = clamp01(percentage * a.b + rest * b.b),
          .a = clamp01(percentage * a.a + rest * b.a),
      };
    }

    Color transparentize(const Color& color, float percentage) {
      return Color{.r = clamp01(color.r), .g = clamp01(color.g), .b = clamp01(color.b), .a = clamp01(color.a * (1.0F - percentage))};
    }

    Color solveOverlayColor(const Color& base, const Color& target, float overlayOpacity) {
      if (overlayOpacity <= 0.0F) {
        // Nothing can be seen through an overlay that is not there; the QML divides by zero here.
        return Color{.r = clamp01(target.r), .g = clamp01(target.g), .b = clamp01(target.b), .a = 0.0F};
      }
      const float rest = 1.0F - overlayOpacity;
      return Color{
          .r = clamp01((target.r - base.r * rest) / overlayOpacity),
          .g = clamp01((target.g - base.g * rest) / overlayOpacity),
          .b = clamp01((target.b - base.b * rest) / overlayOpacity),
          .a = clamp01(overlayOpacity),
      };
    }

    Color lerp(const Color& from, const Color& to, float t) {
      return Color{
          .r = from.r + (to.r - from.r) * t,
          .g = from.g + (to.g - from.g) * t,
          .b = from.b + (to.b - from.b) * t,
          .a = from.a + (to.a - from.a) * t,
      };
    }

  } // namespace color_utils

  Appearance::Appearance() : Appearance(M3Colors{}) {}

  Appearance::Appearance(const M3Colors& palette, const AppearanceOptions& options)
      : m_palette(palette), m_options(options), m_colors(derive(palette, options)) {}

  bool Appearance::paletteFromJson(std::string_view json, M3Colors& palette) {
    const auto parsed = nlohmann::json::parse(json, nullptr, false);
    if (!parsed.is_object()) {
      return false;
    }
    M3Colors result = palette;
    const auto read = [&](const char* key, Color& out) {
      const auto it = parsed.find(key);
      if (it == parsed.end()) {
        return;
      }
      Color color;
      if (it->is_string() && parseQtColor(it->get<std::string>(), color)) {
        out = color;
      } else {
        kLog.warn("palette entry '{}' is not a colour; keeping the previous value", key);
      }
    };
#define II_M3_READ(field, key, value) read(key, result.field);
    II_M3_COLORS(II_M3_READ)
#undef II_M3_READ
    float hue = 0.0F;
    float saturation = 0.0F;
    float lightness = 0.0F;
    rgbToHsl(result.background, hue, saturation, lightness);
    result.darkmode = lightness < 0.5F;
    palette = result;
    return true;
  }

  Appearance Appearance::fromJson(std::string_view json, const AppearanceOptions& options) {
    M3Colors palette;
    if (!paletteFromJson(json, palette)) {
      kLog.warn("palette JSON is not an object; using the built-in palette");
    }
    return Appearance(palette, options);
  }

  Appearance Appearance::load(const AppearanceOptions& options) {
    const char* path = std::getenv("NITINOL_II_COLORS_JSON");
    if (path == nullptr || path[0] == '\0') {
      return Appearance(M3Colors{}, options);
    }
    std::ifstream file(path);
    if (!file) {
      kLog.warn("cannot read the palette file named by NITINOL_II_COLORS_JSON; using the built-in palette");
      return Appearance(M3Colors{}, options);
    }
    const std::string content{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    return fromJson(content, options);
  }

  float Appearance::barHeight(int cornerStyle) noexcept {
    return cornerStyle == 1 ? tokens::sizes::baseBarHeight + tokens::sizes::hyprlandGapsOut * 2.0F
                            : tokens::sizes::baseBarHeight;
  }

  float Appearance::verticalBarWidth(int cornerStyle) noexcept {
    return cornerStyle == 1 ? tokens::sizes::baseVerticalBarWidth + tokens::sizes::hyprlandGapsOut * 2.0F
                            : tokens::sizes::baseVerticalBarWidth;
  }

} // namespace ii::kit
