// ii::Appearance: ColorUtils ports, the derived roles against values computed from Appearance.qml's formulas
// (evaluated outside the code under test), the palette JSON reader and the bar size helpers.

#include "ii/kit/appearance.h"
#include "tests/test_check.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

  using ii::kit::Appearance;
  using ii::kit::AppearanceOptions;
  using ii::kit::DerivedColors;
  using ii::kit::M3Colors;
  namespace cu = ii::kit::color_utils;

  bool close(const Color& a, const Color& b, float tolerance = 2e-5F) {
    return std::abs(a.r - b.r) <= tolerance
        && std::abs(a.g - b.g) <= tolerance
        && std::abs(a.b - b.b) <= tolerance
        && std::abs(a.a - b.a) <= tolerance;
  }

  void printColor(const char* name, const Color& c) {
    std::fprintf(stderr, "%s: %.6f %.6f %.6f %.6f\n", name, c.r, c.g, c.b, c.a);
  }

  struct Expected {
    Color DerivedColors::* role;
    Color value;
  };

  void utilsCase() {
    const Color red = rgba(1.0F, 0.0F, 0.0F, 1.0F);
    const Color blue = rgba(0.0F, 0.0F, 1.0F, 0.5F);

    // mix: percentage of the first colour, alpha included.
    TEST_CHECK(close(cu::mix(red, blue, 0.25F), rgba(0.25F, 0.0F, 0.75F, 0.625F)));
    TEST_CHECK(close(cu::mix(red, blue), rgba(0.5F, 0.0F, 0.5F, 0.75F)));
    TEST_CHECK(close(cu::mix(red, blue, 1.0F), red));
    TEST_CHECK(close(cu::mix(red, blue, 0.0F), blue));

    // transparentize: alpha times (1 - percentage); the default removes it.
    TEST_CHECK(close(cu::transparentize(blue, 0.5F), rgba(0.0F, 0.0F, 1.0F, 0.25F)));
    TEST_CHECK(close(cu::transparentize(blue), rgba(0.0F, 0.0F, 1.0F, 0.0F)));
    TEST_CHECK(close(cu::transparentize(red, 0.0F), red));

    // solveOverlayColor: composited over the base at the opacity, the overlay gives the target.
    const Color base = rgba(0.2F, 0.4F, 0.6F);
    const Color target = rgba(0.3F, 0.35F, 0.7F);
    const Color overlay = cu::solveOverlayColor(base, target, 0.25F);
    TEST_NEAR(overlay.a, 0.25F, 0.0F);
    TEST_NEAR(overlay.r * 0.25F + base.r * 0.75F, target.r, 1e-5F);
    TEST_NEAR(overlay.g * 0.25F + base.g * 0.75F, target.g, 1e-5F);
    TEST_NEAR(overlay.b * 0.25F + base.b * 0.75F, target.b, 1e-5F);
    // A target no overlay at this opacity can reach clamps to the colour range, as clamp01 does.
    const Color clamped = cu::solveOverlayColor(rgba(0.0F, 0.0F, 0.0F), rgba(1.0F, 0.5F, 0.0F), 0.1F);
    TEST_NEAR(clamped.r, 1.0F, 0.0F);
    TEST_NEAR(clamped.g, 1.0F, 0.0F);
    TEST_NEAR(clamped.b, 0.0F, 0.0F);
    // Nothing to solve for without an overlay; no NaN comes out.
    const Color none = cu::solveOverlayColor(base, target, 0.0F);
    TEST_CHECK(std::isfinite(none.r) && none.a == 0.0F);

    // lerp goes channel by channel, alpha too.
    TEST_CHECK(close(cu::lerp(red, blue, 0.5F), rgba(0.5F, 0.0F, 0.5F, 0.75F)));
    TEST_CHECK(close(cu::lerp(red, blue, 0.0F), red));
    TEST_CHECK(close(cu::lerp(red, blue, 1.0F), blue));
  }

  void checkRoles(const Appearance& appearance, const std::vector<Expected>& expected, const char* label) {
    for (const Expected& entry : expected) {
      const Color& actual = appearance.colors().*entry.role;
      if (!close(actual, entry.value)) {
        std::fprintf(stderr, "%s: a derived role differs from the QML formula\n", label);
        printColor("  got     ", actual);
        printColor("  expected", entry.value);
      }
      TEST_CHECK(close(actual, entry.value));
    }
  }

  void derivedCase() {
  const std::vector<Expected> kDefaults = {
      {&DerivedColors::colLayer0Base, {0.085608f, 0.081451f, 0.081725f, 1.000000f}},
      {&DerivedColors::colLayer0, {0.085608f, 0.081451f, 0.081725f, 1.000000f}},
      {&DerivedColors::colLayer0Hover, {0.167243f, 0.161541f, 0.161788f, 0.000000f}},
      {&DerivedColors::colLayer0Border, {0.165875f, 0.158675f, 0.165114f, 1.000000f}},
      {&DerivedColors::colLayer1, {0.327569f, 0.325765f, 0.362510f, 0.100000f}},
      {&DerivedColors::colOnLayer1Inactive, {0.538398f, 0.526818f, 0.555851f, 0.505000f}},
      {&DerivedColors::colLayer1Hover, {0.365049f, 0.361507f, 0.396882f, 0.017200f}},
      {&DerivedColors::colLayer1Active, {0.397845f, 0.392782f, 0.426957f, 0.023500f}},
      {&DerivedColors::colLayer2, {0.266667f, 0.262745f, 0.266667f, 0.100000f}},
      {&DerivedColors::colLayer2Hover, {1.000000f, 1.000000f, 1.000000f, 0.100000f}},
      {&DerivedColors::colLayer3, {0.556863f, 0.552941f, 0.517647f, 0.100000f}},
      {&DerivedColors::colLayer4Active, {1.000000f, 1.000000f, 1.000000f, 0.100000f}},
      {&DerivedColors::colPrimaryHover, {0.740045f, 0.715702f, 0.744183f, 0.872236f}},
      {&DerivedColors::colSecondaryActive, {0.555570f, 0.544689f, 0.569900f, 0.414100f}},
      {&DerivedColors::colTertiaryContainerActive, {0.286773f, 0.267503f, 0.287459f, 0.550810f}},
      {&DerivedColors::colSurfaceContainerLow, {0.392157f, 0.388235f, 0.427451f, 0.100000f}},
      {&DerivedColors::colSurfaceContainerHighest, {0.600000f, 0.556863f, 0.596078f, 0.100000f}},
      {&DerivedColors::colBackgroundSurfaceContainer, {0.125490f, 0.121569f, 0.125490f, 1.000000f}},
      {&DerivedColors::colScrim, {0.000000f, 0.000000f, 0.000000f, 0.500000f}},
      {&DerivedColors::colShadow, {0.000000f, 0.000000f, 0.000000f, 0.300000f}},
      {&DerivedColors::colErrorHover, {0.904757f, 0.654226f, 0.629532f, 0.852580f}},
  };
  const std::vector<Expected> kTransparent = {
      {&DerivedColors::colLayer0Base, {0.078431f, 0.074510f, 0.074510f, 1.000000f}},
      {&DerivedColors::colLayer0, {0.078431f, 0.074510f, 0.074510f, 0.890000f}},
      {&DerivedColors::colLayer0Hover, {0.160784f, 0.155294f, 0.155294f, 0.000000f}},
      {&DerivedColors::colLayer0Border, {0.161569f, 0.154510f, 0.160784f, 0.934000f}},
      {&DerivedColors::colLayer1, {0.151391f, 0.147469f, 0.156589f, 0.430000f}},
      {&DerivedColors::colOnLayer1Inactive, {0.441500f, 0.428755f, 0.442595f, 0.686500f}},
      {&DerivedColors::colLayer1Hover, {0.202966f, 0.197476f, 0.207435f, 0.204508f}},
      {&DerivedColors::colLayer1Active, {0.248094f, 0.241231f, 0.251924f, 0.221665f}},
      {&DerivedColors::colLayer2, {0.146284f, 0.142362f, 0.146284f, 0.430000f}},
      {&DerivedColors::colLayer2Hover, {0.326858f, 0.319289f, 0.322298f, 0.430000f}},
      {&DerivedColors::colLayer3, {0.225809f, 0.221888f, 0.216689f, 0.430000f}},
      {&DerivedColors::colLayer4Active, {0.589968f, 0.571455f, 0.578751f, 0.430000f}},
      {&DerivedColors::colPrimaryHover, {0.718974f, 0.694378f, 0.719555f, 0.896586f}},
      {&DerivedColors::colSecondaryActive, {0.465719f, 0.453758f, 0.464880f, 0.532999f}},
      {&DerivedColors::colTertiaryContainerActive, {0.217888f, 0.197790f, 0.206944f, 0.641966f}},
      {&DerivedColors::colSurfaceContainerLow, {0.151391f, 0.147469f, 0.156589f, 0.430000f}},
      {&DerivedColors::colSurfaceContainerHighest, {0.268947f, 0.255905f, 0.265025f, 0.430000f}},
      {&DerivedColors::colBackgroundSurfaceContainer, {0.125490f, 0.121569f, 0.125490f, 0.890000f}},
      {&DerivedColors::colScrim, {0.000000f, 0.000000f, 0.000000f, 0.500000f}},
      {&DerivedColors::colShadow, {0.000000f, 0.000000f, 0.000000f, 0.300000f}},
      {&DerivedColors::colErrorHover, {0.880445f, 0.629621f, 0.601115f, 0.880676f}},
  };

    // Transparency off and automatic, extra tint on: what a stock config.json gives.
    checkRoles(Appearance(), kDefaults, "defaults");

    // Transparency on (background 0.11, content 0.57) and the tint off.
    AppearanceOptions options;
    options.extraBackgroundTint = false;
    options.backgroundTransparency = 0.11F;
    options.contentTransparency = 0.57F;
    checkRoles(Appearance(M3Colors{}, options), kTransparent, "transparent");

    // Plain pass-through roles.
    const Appearance defaults;
    TEST_CHECK(close(defaults.colors().colPrimary, hex("#cbc4cb")));
    TEST_CHECK(close(defaults.colors().colOnLayer1, hex("#cbc5ca")));
    TEST_CHECK(close(defaults.colors().colTooltip, hex("#e6e1e1")));
    TEST_CHECK(close(defaults.colors().colOnTooltip, hex("#313030")));
    TEST_CHECK(close(defaults.m3colors().term7, hex("#272022")));
    TEST_CHECK(defaults.m3colors().darkmode);
  }

  void jsonCase() {
    // A partial palette over the built-in one; the keys are matugen's snake_case names.
    const std::string json = R"({
      "background": "#fdf8fd", "on_background": "#1c1b1d", "primary": "#665a7f",
      "surface_container_low": "#f7f2f7", "on_primary_fixed_variant": "#4d4565",
      "error": "not a colour", "unknown_key": "#000000", "surface": 12
    })";
    const Appearance appearance = Appearance::fromJson(json);
    const M3Colors& m3 = appearance.m3colors();
    TEST_CHECK(close(m3.background, hex("#fdf8fd")));
    TEST_CHECK(close(m3.onBackground, hex("#1c1b1d")));
    TEST_CHECK(close(m3.onPrimaryFixedVariant, hex("#4d4565")));
    TEST_CHECK(close(m3.error, hex("#ffb4ab")));   // not a colour: the built-in value stays
    TEST_CHECK(close(m3.surface, hex("#141313"))); // not a string either
    TEST_CHECK(close(m3.onSurface, hex("#e6e1e1")));
    TEST_CHECK(!m3.darkmode); // a light background
    // The roles follow the palette.
    TEST_CHECK(close(appearance.colors().colPrimary, hex("#665a7f")));
    TEST_CHECK(close(appearance.colors().colLayer0Base, ii::kit::color_utils::mix(hex("#fdf8fd"), hex("#665a7f"), 0.99F)));

    // Qt reads 8 digits as #AARRGGBB.
    M3Colors palette;
    TEST_CHECK(Appearance::paletteFromJson(R"({"shadow": "#80ff0000"})", palette));
    TEST_NEAR(palette.shadow.r, 1.0F, 1e-6F);
    TEST_NEAR(palette.shadow.a, 128.0F / 255.0F, 1e-6F);

    // Something that is not an object leaves the palette alone.
    palette = M3Colors{};
    TEST_CHECK(!Appearance::paletteFromJson("[1, 2]", palette));
    TEST_CHECK(!Appearance::paletteFromJson("{ broken", palette));
    TEST_CHECK(close(palette.background, hex("#141313")));
    const Appearance fallback = Appearance::fromJson("garbage");
    TEST_CHECK(close(fallback.m3colors().background, hex("#141313")));
  }

  void loadCase() {
    const std::string path = (std::filesystem::temp_directory_path() / ("nitinol-ii-appearance-test-" + std::to_string(::getpid()) + ".json")).string();
    {
      std::ofstream file(path);
      file << R"({"primary": "#123456"})";
    }
    ::setenv("NITINOL_II_COLORS_JSON", path.c_str(), 1);
    TEST_CHECK(close(Appearance::load().m3colors().primary, hex("#123456")));
    std::remove(path.c_str());
    // A file that is gone falls back to the built-in palette.
    TEST_CHECK(close(Appearance::load().m3colors().primary, hex("#cbc4cb")));
    ::unsetenv("NITINOL_II_COLORS_JSON");
    TEST_CHECK(close(Appearance::load().m3colors().primary, hex("#cbc4cb")));
  }

  void sizesCase() {
    TEST_NEAR(Appearance::barHeight(0), 40.0F, 0.0F);
    TEST_NEAR(Appearance::barHeight(1), 50.0F, 0.0F); // floating bar: plus the gaps on both sides
    TEST_NEAR(Appearance::verticalBarWidth(0), 46.0F, 0.0F);
    TEST_NEAR(Appearance::verticalBarWidth(1), 56.0F, 0.0F);
    const Appearance appearance;
    TEST_CHECK(appearance.fonts().main == "Google Sans Flex");
    TEST_CHECK(appearance.fonts().iconMaterial == "Material Symbols Rounded");
  }

} // namespace

int main() {
  utilsCase();
  derivedCase();
  jsonCase();
  loadCase();
  sizesCase();
  return 0;
}
