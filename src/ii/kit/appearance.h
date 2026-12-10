#pragma once

#include "render/core/color.h"

#include <string>
#include <string_view>

namespace ii::kit {

  // Ports of the functions in end-4's ColorUtils.qml that Appearance.qml and the kit use. Channels are floats in
  // [0, 1], as Qt's colour type holds them, so values match the QML up to float rounding.
  namespace color_utils {

    // percentage of `a` plus the rest of `b`, on every channel including alpha.
    [[nodiscard]] Color mix(const Color& a, const Color& b, float percentage = 0.5F);

    // The colour with its alpha multiplied by (1 - percentage). The default removes the alpha entirely, as the
    // QML default does.
    [[nodiscard]] Color transparentize(const Color& color, float percentage = 1.0F);

    // The overlay colour that, drawn over `base` with `overlayOpacity`, gives `target`; its alpha is the opacity.
    [[nodiscard]] Color solveOverlayColor(const Color& base, const Color& target, float overlayOpacity);

    // What a Qt ColorAnimation passes through: every channel, alpha included, interpolated on its own (not in
    // premultiplied alpha like lerpColor()).
    [[nodiscard]] Color lerp(const Color& from, const Color& to, float t);

  } // namespace color_utils

  // X(field, json key, default). The fields are Appearance.qml's `m3colors` without the "m3" prefix; the JSON
  // key is the snake_case name matugen writes (MaterialThemeLoader.qml maps it back by camel-casing it).
#define II_M3_COLORS(X) \
  X(background, "background", "#141313") \
  X(onBackground, "on_background", "#e6e1e1") \
  X(surface, "surface", "#141313") \
  X(surfaceDim, "surface_dim", "#141313") \
  X(surfaceBright, "surface_bright", "#3a3939") \
  X(surfaceContainerLowest, "surface_container_lowest", "#0f0e0e") \
  X(surfaceContainerLow, "surface_container_low", "#1c1b1c") \
  X(surfaceContainer, "surface_container", "#201f20") \
  X(surfaceContainerHigh, "surface_container_high", "#2b2a2a") \
  X(surfaceContainerHighest, "surface_container_highest", "#363435") \
  X(onSurface, "on_surface", "#e6e1e1") \
  X(surfaceVariant, "surface_variant", "#49464a") \
  X(onSurfaceVariant, "on_surface_variant", "#cbc5ca") \
  X(inverseSurface, "inverse_surface", "#e6e1e1") \
  X(inverseOnSurface, "inverse_on_surface", "#313030") \
  X(outline, "outline", "#948f94") \
  X(outlineVariant, "outline_variant", "#49464a") \
  X(shadow, "shadow", "#000000") \
  X(scrim, "scrim", "#000000") \
  X(surfaceTint, "surface_tint", "#cbc4cb") \
  X(primary, "primary", "#cbc4cb") \
  X(onPrimary, "on_primary", "#322f34") \
  X(primaryContainer, "primary_container", "#2d2a2f") \
  X(onPrimaryContainer, "on_primary_container", "#bcb6bc") \
  X(inversePrimary, "inverse_primary", "#615d63") \
  X(secondary, "secondary", "#cac5c8") \
  X(onSecondary, "on_secondary", "#323032") \
  X(secondaryContainer, "secondary_container", "#4d4b4d") \
  X(onSecondaryContainer, "on_secondary_container", "#ece6e9") \
  X(tertiary, "tertiary", "#d1c3c6") \
  X(onTertiary, "on_tertiary", "#372e30") \
  X(tertiaryContainer, "tertiary_container", "#31292b") \
  X(onTertiaryContainer, "on_tertiary_container", "#c1b4b7") \
  X(error, "error", "#ffb4ab") \
  X(onError, "on_error", "#690005") \
  X(errorContainer, "error_container", "#93000a") \
  X(onErrorContainer, "on_error_container", "#ffdad6") \
  X(primaryFixed, "primary_fixed", "#e7e0e7") \
  X(primaryFixedDim, "primary_fixed_dim", "#cbc4cb") \
  X(onPrimaryFixed, "on_primary_fixed", "#1d1b1f") \
  X(onPrimaryFixedVariant, "on_primary_fixed_variant", "#49454b") \
  X(secondaryFixed, "secondary_fixed", "#e6e1e4") \
  X(secondaryFixedDim, "secondary_fixed_dim", "#cac5c8") \
  X(onSecondaryFixed, "on_secondary_fixed", "#1d1b1d") \
  X(onSecondaryFixedVariant, "on_secondary_fixed_variant", "#484648") \
  X(tertiaryFixed, "tertiary_fixed", "#eddfe1") \
  X(tertiaryFixedDim, "tertiary_fixed_dim", "#d1c3c6") \
  X(onTertiaryFixed, "on_tertiary_fixed", "#211a1c") \
  X(onTertiaryFixedVariant, "on_tertiary_fixed_variant", "#4e4447") \
  X(success, "success", "#b5ccba") \
  X(onSuccess, "on_success", "#213528") \
  X(successContainer, "success_container", "#374b3e") \
  X(onSuccessContainer, "on_success_container", "#d1e9d6") \
  X(term0, "term0", "#ede4e4") \
  X(term1, "term1", "#b52755") \
  X(term2, "term2", "#a97363") \
  X(term3, "term3", "#af535d") \
  X(term4, "term4", "#a67f7c") \
  X(term5, "term5", "#b2416b") \
  X(term6, "term6", "#8d76ad") \
  X(term7, "term7", "#272022") \
  X(term8, "term8", "#0e0d0d") \
  X(term9, "term9", "#b52755") \
  X(term10, "term10", "#a97363") \
  X(term11, "term11", "#af535d") \
  X(term12, "term12", "#a67f7c") \
  X(term13, "term13", "#b2416b") \
  X(term14, "term14", "#8d76ad") \
  X(term15, "term15", "#221a1a")

  struct M3Colors {
#define II_M3_FIELD(field, key, value) Color field = hex(value);
    II_M3_COLORS(II_M3_FIELD)
#undef II_M3_FIELD
    bool darkmode = true;
  };

  // The settings that change how Appearance.qml derives colours and picks fonts; in end-4 they come from
  // config.json (appearance.*). The defaults are the config defaults with transparency off.
  struct AppearanceOptions {
    struct Fonts {
      std::string main = "Google Sans Flex";
      std::string numbers = "Google Sans Flex";
      std::string title = "Google Sans Flex";
      std::string iconMaterial = "Material Symbols Rounded";
      std::string iconNerd = "JetBrains Mono NF";
      std::string monospace = "JetBrains Mono NF";
      std::string reading = "Readex Pro";
      std::string expressive = "Space Grotesk";
    };

    // appearance.extraBackgroundTint: layer 0 is the background mixed 99:1 with the primary colour.
    bool extraBackgroundTint = true;
    // Appearance.backgroundTransparency / contentTransparency as the QML resolves them: 0 and 0.9 when
    // transparency is off and automatic.
    float backgroundTransparency = 0.0F;
    float contentTransparency = 0.9F;
    Fonts fonts;
  };

  // The roles Appearance.qml derives from the palette (its `colors` object).
  struct DerivedColors {
    Color colSubtext;
    Color colLayer0Base, colLayer0, colOnLayer0, colLayer0Hover, colLayer0Active, colLayer0Border;
    Color colLayer1Base, colLayer1, colOnLayer1, colOnLayer1Inactive, colLayer1Hover, colLayer1Active;
    Color colLayer2Base, colLayer2, colLayer2Hover, colLayer2Active, colLayer2Disabled, colOnLayer2, colOnLayer2Disabled;
    Color colLayer3Base, colLayer3, colLayer3Hover, colLayer3Active, colOnLayer3;
    Color colLayer4Base, colLayer4, colLayer4Hover, colLayer4Active, colOnLayer4;
    Color colPrimary, colOnPrimary, colPrimaryHover, colPrimaryActive, colPrimaryContainer, colPrimaryContainerHover,
        colPrimaryContainerActive, colOnPrimaryContainer;
    Color colSecondary, colSecondaryHover, colSecondaryActive, colOnSecondary, colSecondaryContainer,
        colSecondaryContainerHover, colSecondaryContainerActive, colOnSecondaryContainer;
    Color colTertiary, colTertiaryHover, colTertiaryActive, colTertiaryContainer, colTertiaryContainerHover,
        colTertiaryContainerActive, colOnTertiary, colOnTertiaryContainer;
    Color colBackgroundSurfaceContainer, colSurfaceContainerLow, colSurfaceContainer, colSurfaceContainerHigh,
        colSurfaceContainerHighest, colSurfaceContainerHighestHover, colSurfaceContainerHighestActive, colOnSurface,
        colOnSurfaceVariant;
    Color colTooltip, colOnTooltip, colScrim, colShadow, colOutline, colOutlineVariant;
    Color colError, colErrorHover, colErrorActive, colOnError, colErrorContainer, colErrorContainerHover,
        colErrorContainerActive, colOnErrorContainer;
  };

  // end-4's Appearance singleton as a value: the palette, the colours derived from it and the options that
  // shaped them. Rounding, font sizes, curves, durations and fixed sizes are compile-time values in
  // ii/kit/tokens.h. Widgets take a const Appearance& and never change it; a theme change builds a new one with
  // resolve() and hands it over, which is the seam the theme store feeds.
  class Appearance {
  public:
    // The palette of Appearance.qml with the default options.
    Appearance();
    // Derives every role from `palette`.
    explicit Appearance(const M3Colors& palette, const AppearanceOptions& options = {});

    // Reads a matugen-style colors JSON ({"background": "#141313", "on_surface": "#e6e1e1", ...}). Keys the
    // palette does not know are ignored and a key that is not a hex colour keeps `base`'s value (logged), so a
    // partial file works. `darkmode` follows the background's lightness, as MaterialThemeLoader.qml sets it.
    // Returns false, leaving `palette` untouched, when the text is not a JSON object.
    static bool paletteFromJson(std::string_view json, M3Colors& palette);

    // Palette from `json` over the built-in one; the built-in palette when `json` is not usable.
    static Appearance fromJson(std::string_view json, const AppearanceOptions& options = {});

    // The palette in the file named by NITINOL_II_COLORS_JSON, else the built-in one.
    static Appearance load(const AppearanceOptions& options = {});

    [[nodiscard]] const M3Colors& m3colors() const noexcept { return m_palette; }
    [[nodiscard]] const DerivedColors& colors() const noexcept { return m_colors; }
    [[nodiscard]] const AppearanceOptions& options() const noexcept { return m_options; }
    [[nodiscard]] const AppearanceOptions::Fonts& fonts() const noexcept { return m_options.fonts; }

    // Appearance.sizes.barHeight / verticalBarWidth: the bar grows by the gaps on both sides when floating
    // (bar.cornerStyle 1).
    [[nodiscard]] static float barHeight(int cornerStyle) noexcept;
    [[nodiscard]] static float verticalBarWidth(int cornerStyle) noexcept;

  private:
    M3Colors m_palette;
    AppearanceOptions m_options;
    DerivedColors m_colors;
  };

} // namespace ii::kit
