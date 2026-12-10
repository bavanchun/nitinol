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

    TEST_NEAR(cu::transparentize(red, -0.12F).a, 1.0F, 0.0F);
    TEST_CHECK(close(cu::mix(red, blue, 2.0F), rgba(1.0F, 0.0F, 0.0F, 1.0F)));
    TEST_NEAR(cu::solveOverlayColor(base, target, 2.0F).a, 1.0F, 0.0F);
    AppearanceOptions light;
    light.backgroundTransparency = -0.12F;
    TEST_NEAR(Appearance(M3Colors{}, light).colors().colLayer0.a, 1.0F, 0.0F);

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
      {&DerivedColors::colSubtext, {0.58039216f, 0.56078431f, 0.58039216f, 1.00000000f}},
      {&DerivedColors::colLayer0Base, {0.08560784f, 0.08145098f, 0.08172549f, 1.00000000f}},
      {&DerivedColors::colLayer0, {0.08560784f, 0.08145098f, 0.08172549f, 1.00000000f}},
      {&DerivedColors::colOnLayer0, {0.90196078f, 0.88235294f, 0.88235294f, 1.00000000f}},
      {&DerivedColors::colLayer0Hover, {0.16724314f, 0.16154118f, 0.16178824f, 0.00000000f}},
      {&DerivedColors::colLayer0Active, {0.24887843f, 0.24163137f, 0.24185098f, 0.00000000f}},
      {&DerivedColors::colLayer0Border, {0.16587451f, 0.15867451f, 0.16511373f, 1.00000000f}},
      {&DerivedColors::colLayer1Base, {0.10980392f, 0.10588235f, 0.10980392f, 1.00000000f}},
      {&DerivedColors::colLayer1, {0.32756863f, 0.32576471f, 0.36250980f, 0.10000000f}},
      {&DerivedColors::colOnLayer1, {0.79607843f, 0.77254902f, 0.79215686f, 1.00000000f}},
      {&DerivedColors::colOnLayer1Inactive, {0.53839804f, 0.52681765f, 0.55585098f, 0.50500000f}},
      {&DerivedColors::colLayer1Hover, {0.36504941f, 0.36150745f, 0.39688157f, 0.01720000f}},
      {&DerivedColors::colLayer1Active, {0.39784510f, 0.39278235f, 0.42695686f, 0.02350000f}},
      {&DerivedColors::colLayer2Base, {0.12549020f, 0.12156863f, 0.12549020f, 1.00000000f}},
      {&DerivedColors::colLayer2, {0.26666667f, 0.26274510f, 0.26666667f, 0.10000000f}},
      {&DerivedColors::colLayer2Hover, {1.00000000f, 1.00000000f, 1.00000000f, 0.10000000f}},
      {&DerivedColors::colLayer2Active, {1.00000000f, 1.00000000f, 1.00000000f, 0.10000000f}},
      {&DerivedColors::colLayer2Disabled, {0.17254902f, 0.16862745f, 0.16470588f, 0.10000000f}},
      {&DerivedColors::colOnLayer2, {0.90196078f, 0.88235294f, 0.88235294f, 1.00000000f}},
      {&DerivedColors::colOnLayer2Disabled, {0.40784314f, 0.39764706f, 0.39764706f, 1.00000000f}},
      {&DerivedColors::colLayer3Base, {0.16862745f, 0.16470588f, 0.16470588f, 1.00000000f}},
      {&DerivedColors::colLayer3, {0.55686275f, 0.55294118f, 0.51764706f, 0.10000000f}},
      {&DerivedColors::colLayer3Hover, {1.00000000f, 1.00000000f, 1.00000000f, 0.10000000f}},
      {&DerivedColors::colLayer3Active, {1.00000000f, 1.00000000f, 1.00000000f, 0.10000000f}},
      {&DerivedColors::colOnLayer3, {0.90196078f, 0.88235294f, 0.88235294f, 1.00000000f}},
      {&DerivedColors::colLayer4Base, {0.21176471f, 0.20392157f, 0.20784314f, 1.00000000f}},
      {&DerivedColors::colLayer4, {0.60000000f, 0.55686275f, 0.59607843f, 0.10000000f}},
      {&DerivedColors::colLayer4Hover, {1.00000000f, 1.00000000f, 1.00000000f, 0.10000000f}},
      {&DerivedColors::colLayer4Active, {1.00000000f, 1.00000000f, 1.00000000f, 0.10000000f}},
      {&DerivedColors::colOnLayer4, {0.90196078f, 0.88235294f, 0.88235294f, 1.00000000f}},
      {&DerivedColors::colPrimary, {0.79607843f, 0.76862745f, 0.79607843f, 1.00000000f}},
      {&DerivedColors::colOnPrimary, {0.19607843f, 0.18431373f, 0.20392157f, 1.00000000f}},
      {&DerivedColors::colPrimaryHover, {0.74004466f, 0.71570185f, 0.74418284f, 0.87223600f}},
      {&DerivedColors::colPrimaryActive, {0.67660843f, 0.65587392f, 0.68534196f, 0.70705000f}},
      {&DerivedColors::colPrimaryContainer, {0.17647059f, 0.16470588f, 0.18431373f, 1.00000000f}},
      {&DerivedColors::colPrimaryContainerHover, {0.23254902f, 0.21960784f, 0.23960784f, 1.00000000f}},
      {&DerivedColors::colPrimaryContainerActive, {0.28862745f, 0.27450980f, 0.29490196f, 1.00000000f}},
      {&DerivedColors::colOnPrimaryContainer, {0.73725490f, 0.71372549f, 0.73725490f, 1.00000000f}},
      {&DerivedColors::colSecondary, {0.79215686f, 0.77254902f, 0.78431373f, 1.00000000f}},
      {&DerivedColors::colSecondaryHover, {0.72809075f, 0.71089278f, 0.72619890f, 0.85258000f}},
      {&DerivedColors::colSecondaryActive, {0.55556980f, 0.54468902f, 0.56989961f, 0.41410000f}},
      {&DerivedColors::colOnSecondary, {0.19607843f, 0.18823529f, 0.19607843f, 1.00000000f}},
      {&DerivedColors::colSecondaryContainer, {0.30196078f, 0.29411765f, 0.30196078f, 1.00000000f}},
      {&DerivedColors::colSecondaryContainerHover, {0.36431373f, 0.35490196f, 0.36313725f, 1.00000000f}},
      {&DerivedColors::colSecondaryContainerActive, {0.58878431f, 0.57372549f, 0.58337255f, 1.00000000f}},
      {&DerivedColors::colOnSecondaryContainer, {0.92549020f, 0.90196078f, 0.91372549f, 1.00000000f}},
      {&DerivedColors::colTertiary, {0.81960784f, 0.76470588f, 0.77647059f, 1.00000000f}},
      {&DerivedColors::colTertiaryHover, {0.75142408f, 0.70422612f, 0.71953224f, 0.85258000f}},
      {&DerivedColors::colTertiaryActive, {0.56655020f, 0.54155176f, 0.56676235f, 0.41410000f}},
      {&DerivedColors::colTertiaryContainer, {0.19215686f, 0.16078431f, 0.16862745f, 1.00000000f}},
      {&DerivedColors::colTertiaryContainerHover, {0.24862745f, 0.21529412f, 0.22352941f, 1.00000000f}},
      {&DerivedColors::colTertiaryContainerActive, {0.28677345f, 0.26750341f, 0.28745898f, 0.55081000f}},
      {&DerivedColors::colOnTertiary, {0.21568627f, 0.18039216f, 0.18823529f, 1.00000000f}},
      {&DerivedColors::colOnTertiaryContainer, {0.75686275f, 0.70588235f, 0.71764706f, 1.00000000f}},
      {&DerivedColors::colBackgroundSurfaceContainer, {0.12549020f, 0.12156863f, 0.12549020f, 1.00000000f}},
      {&DerivedColors::colSurfaceContainerLow, {0.39215686f, 0.38823529f, 0.42745098f, 0.10000000f}},
      {&DerivedColors::colSurfaceContainer, {0.26666667f, 0.26274510f, 0.26666667f, 0.10000000f}},
      {&DerivedColors::colSurfaceContainerHigh, {0.55686275f, 0.55294118f, 0.51764706f, 0.10000000f}},
      {&DerivedColors::colSurfaceContainerHighest, {0.60000000f, 0.55686275f, 0.59607843f, 0.10000000f}},
      {&DerivedColors::colSurfaceContainerHighestHover, {0.24627451f, 0.23784314f, 0.24156863f, 1.00000000f}},
      {&DerivedColors::colSurfaceContainerHighestActive, {0.31529412f, 0.30568627f, 0.30901961f, 1.00000000f}},
      {&DerivedColors::colOnSurface, {0.90196078f, 0.88235294f, 0.88235294f, 1.00000000f}},
      {&DerivedColors::colOnSurfaceVariant, {0.79607843f, 0.77254902f, 0.79215686f, 1.00000000f}},
      {&DerivedColors::colTooltip, {0.90196078f, 0.88235294f, 0.88235294f, 1.00000000f}},
      {&DerivedColors::colOnTooltip, {0.19215686f, 0.18823529f, 0.18823529f, 1.00000000f}},
      {&DerivedColors::colScrim, {0.00000000f, 0.00000000f, 0.00000000f, 0.50000000f}},
      {&DerivedColors::colShadow, {0.00000000f, 0.00000000f, 0.00000000f, 0.30000000f}},
      {&DerivedColors::colOutline, {0.58039216f, 0.56078431f, 0.58039216f, 1.00000000f}},
      {&DerivedColors::colOutlineVariant, {0.28627451f, 0.27450980f, 0.29019608f, 1.00000000f}},
      {&DerivedColors::colError, {1.00000000f, 0.70588235f, 0.67058824f, 1.00000000f}},
      {&DerivedColors::colErrorHover, {0.90475741f, 0.65422612f, 0.62953224f, 0.85258000f}},
      {&DerivedColors::colErrorActive, {0.81935353f, 0.61195235f, 0.59749882f, 0.70705000f}},
      {&DerivedColors::colOnError, {0.41176471f, 0.00000000f, 0.01960784f, 1.00000000f}},
      {&DerivedColors::colErrorContainer, {0.57647059f, 0.00000000f, 0.03921569f, 1.00000000f}},
      {&DerivedColors::colErrorContainerHover, {0.61882353f, 0.08549020f, 0.11921569f, 1.00000000f}},
      {&DerivedColors::colErrorContainerActive, {0.70352941f, 0.25647059f, 0.27921569f, 1.00000000f}},
      {&DerivedColors::colOnErrorContainer, {1.00000000f, 0.85490196f, 0.83921569f, 1.00000000f}},
  };
  const std::vector<Expected> kTransparent = {
      {&DerivedColors::colSubtext, {0.58039216f, 0.56078431f, 0.58039216f, 1.00000000f}},
      {&DerivedColors::colLayer0Base, {0.07843137f, 0.07450980f, 0.07450980f, 1.00000000f}},
      {&DerivedColors::colLayer0, {0.07843137f, 0.07450980f, 0.07450980f, 0.89000000f}},
      {&DerivedColors::colOnLayer0, {0.90196078f, 0.88235294f, 0.88235294f, 1.00000000f}},
      {&DerivedColors::colLayer0Hover, {0.16078431f, 0.15529412f, 0.15529412f, 0.00000000f}},
      {&DerivedColors::colLayer0Active, {0.24313725f, 0.23607843f, 0.23607843f, 0.00000000f}},
      {&DerivedColors::colLayer0Border, {0.16156863f, 0.15450980f, 0.16078431f, 0.93400000f}},
      {&DerivedColors::colLayer1Base, {0.10980392f, 0.10588235f, 0.10980392f, 1.00000000f}},
      {&DerivedColors::colLayer1, {0.15139079f, 0.14746922f, 0.15658915f, 0.43000000f}},
      {&DerivedColors::colOnLayer1, {0.79607843f, 0.77254902f, 0.79215686f, 1.00000000f}},
      {&DerivedColors::colOnLayer1Inactive, {0.44150023f, 0.42875513f, 0.44259462f, 0.68650000f}},
      {&DerivedColors::colLayer1Hover, {0.20296580f, 0.19747560f, 0.20743456f, 0.20450800f}},
      {&DerivedColors::colLayer1Active, {0.24809394f, 0.24123119f, 0.25192430f, 0.22166500f}},
      {&DerivedColors::colLayer2Base, {0.12549020f, 0.12156863f, 0.12549020f, 1.00000000f}},
      {&DerivedColors::colLayer2, {0.14628363f, 0.14236206f, 0.14628363f, 0.43000000f}},
      {&DerivedColors::colLayer2Hover, {0.32685819f, 0.31928865f, 0.32229822f, 0.43000000f}},
      {&DerivedColors::colLayer2Active, {0.50743274f, 0.49621523f, 0.49831281f, 0.43000000f}},
      {&DerivedColors::colLayer2Disabled, {0.12439580f, 0.12047424f, 0.12257182f, 0.43000000f}},
      {&DerivedColors::colOnLayer2, {0.90196078f, 0.88235294f, 0.88235294f, 1.00000000f}},
      {&DerivedColors::colOnLayer2Disabled, {0.40784314f, 0.39764706f, 0.39764706f, 1.00000000f}},
      {&DerivedColors::colLayer3Base, {0.16862745f, 0.16470588f, 0.16470588f, 1.00000000f}},
      {&DerivedColors::colLayer3, {0.22580939f, 0.22188782f, 0.21668947f, 0.43000000f}},
      {&DerivedColors::colLayer3Hover, {0.39635203f, 0.38878249f, 0.38358413f, 0.43000000f}},
      {&DerivedColors::colLayer3Active, {0.56689466f, 0.55567715f, 0.55047880f, 0.43000000f}},
      {&DerivedColors::colOnLayer3, {0.90196078f, 0.88235294f, 0.88235294f, 1.00000000f}},
      {&DerivedColors::colLayer4Base, {0.21176471f, 0.20392157f, 0.20784314f, 1.00000000f}},
      {&DerivedColors::colLayer4, {0.26894665f, 0.25590515f, 0.26502508f, 0.43000000f}},
      {&DerivedColors::colLayer4Hover, {0.42945736f, 0.41367989f, 0.42188782f, 0.43000000f}},
      {&DerivedColors::colLayer4Active, {0.58996808f, 0.57145463f, 0.57875057f, 0.43000000f}},
      {&DerivedColors::colOnLayer4, {0.90196078f, 0.88235294f, 0.88235294f, 1.00000000f}},
      {&DerivedColors::colPrimary, {0.79607843f, 0.76862745f, 0.79607843f, 1.00000000f}},
      {&DerivedColors::colOnPrimary, {0.19607843f, 0.18431373f, 0.20392157f, 1.00000000f}},
      {&DerivedColors::colPrimaryHover, {0.71897379f, 0.69437771f, 0.71955473f, 0.89658604f}},
      {&DerivedColors::colPrimaryActive, {0.63168308f, 0.61040857f, 0.63283219f, 0.76649950f}},
      {&DerivedColors::colPrimaryContainer, {0.17647059f, 0.16470588f, 0.18431373f, 1.00000000f}},
      {&DerivedColors::colPrimaryContainerHover, {0.23254902f, 0.21960784f, 0.23960784f, 1.00000000f}},
      {&DerivedColors::colPrimaryContainerActive, {0.28862745f, 0.27450980f, 0.29490196f, 1.00000000f}},
      {&DerivedColors::colOnPrimaryContainer, {0.73725490f, 0.71372549f, 0.73725490f, 1.00000000f}},
      {&DerivedColors::colSecondary, {0.79215686f, 0.77254902f, 0.78431373f, 1.00000000f}},
      {&DerivedColors::colSecondaryHover, {0.70377820f, 0.68628801f, 0.69778185f, 0.88067620f}},
      {&DerivedColors::colSecondaryActive, {0.46571911f, 0.45375832f, 0.46488007f, 0.53299900f}},
      {&DerivedColors::colOnSecondary, {0.19607843f, 0.18823529f, 0.19607843f, 1.00000000f}},
      {&DerivedColors::colSecondaryContainer, {0.30196078f, 0.29411765f, 0.30196078f, 1.00000000f}},
      {&DerivedColors::colSecondaryContainerHover, {0.36431373f, 0.35490196f, 0.36313725f, 1.00000000f}},
      {&DerivedColors::colSecondaryContainerActive, {0.58878431f, 0.57372549f, 0.58337255f, 1.00000000f}},
      {&DerivedColors::colOnSecondaryContainer, {0.92549020f, 0.90196078f, 0.91372549f, 1.00000000f}},
      {&DerivedColors::colTertiary, {0.81960784f, 0.76470588f, 0.77647059f, 1.00000000f}},
      {&DerivedColors::colTertiaryHover, {0.72711154f, 0.67962134f, 0.69111518f, 0.88067620f}},
      {&DerivedColors::colTertiaryActive, {0.47669950f, 0.45062107f, 0.46174282f, 0.53299900f}},
      {&DerivedColors::colTertiaryContainer, {0.19215686f, 0.16078431f, 0.16862745f, 1.00000000f}},
      {&DerivedColors::colTertiaryContainerHover, {0.24862745f, 0.21529412f, 0.22352941f, 1.00000000f}},
      {&DerivedColors::colTertiaryContainerActive, {0.21788792f, 0.19778988f, 0.20694400f, 0.64196590f}},
      {&DerivedColors::colOnTertiary, {0.21568627f, 0.18039216f, 0.18823529f, 1.00000000f}},
      {&DerivedColors::colOnTertiaryContainer, {0.75686275f, 0.70588235f, 0.71764706f, 1.00000000f}},
      {&DerivedColors::colBackgroundSurfaceContainer, {0.12549020f, 0.12156863f, 0.12549020f, 0.89000000f}},
      {&DerivedColors::colSurfaceContainerLow, {0.15139079f, 0.14746922f, 0.15658915f, 0.43000000f}},
      {&DerivedColors::colSurfaceContainer, {0.14628363f, 0.14236206f, 0.14628363f, 0.43000000f}},
      {&DerivedColors::colSurfaceContainerHigh, {0.22580939f, 0.22188782f, 0.21668947f, 0.43000000f}},
      {&DerivedColors::colSurfaceContainerHighest, {0.26894665f, 0.25590515f, 0.26502508f, 0.43000000f}},
      {&DerivedColors::colSurfaceContainerHighestHover, {0.24627451f, 0.23784314f, 0.24156863f, 1.00000000f}},
      {&DerivedColors::colSurfaceContainerHighestActive, {0.31529412f, 0.30568627f, 0.30901961f, 1.00000000f}},
      {&DerivedColors::colOnSurface, {0.90196078f, 0.88235294f, 0.88235294f, 1.00000000f}},
      {&DerivedColors::colOnSurfaceVariant, {0.79607843f, 0.77254902f, 0.79215686f, 1.00000000f}},
      {&DerivedColors::colTooltip, {0.90196078f, 0.88235294f, 0.88235294f, 1.00000000f}},
      {&DerivedColors::colOnTooltip, {0.19215686f, 0.18823529f, 0.18823529f, 1.00000000f}},
      {&DerivedColors::colScrim, {0.00000000f, 0.00000000f, 0.00000000f, 0.50000000f}},
      {&DerivedColors::colShadow, {0.00000000f, 0.00000000f, 0.00000000f, 0.30000000f}},
      {&DerivedColors::colOutline, {0.58039216f, 0.56078431f, 0.58039216f, 1.00000000f}},
      {&DerivedColors::colOutlineVariant, {0.28627451f, 0.27450980f, 0.29019608f, 1.00000000f}},
      {&DerivedColors::colError, {1.00000000f, 0.70588235f, 0.67058824f, 1.00000000f}},
      {&DerivedColors::colErrorHover, {0.88044487f, 0.62962134f, 0.60111518f, 0.88067620f}},
      {&DerivedColors::colErrorActive, {0.77442818f, 0.56648700f, 0.54498906f, 0.76649950f}},
      {&DerivedColors::colOnError, {0.41176471f, 0.00000000f, 0.01960784f, 1.00000000f}},
      {&DerivedColors::colErrorContainer, {0.57647059f, 0.00000000f, 0.03921569f, 1.00000000f}},
      {&DerivedColors::colErrorContainerHover, {0.61882353f, 0.08549020f, 0.11921569f, 1.00000000f}},
      {&DerivedColors::colErrorContainerActive, {0.70352941f, 0.25647059f, 0.27921569f, 1.00000000f}},
      {&DerivedColors::colOnErrorContainer, {1.00000000f, 0.85490196f, 0.83921569f, 1.00000000f}},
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

    TEST_CHECK(Appearance::paletteFromJson(R"({"shadow": "  #80ff0000  ", "primary": "abcdef"})", palette));
    TEST_NEAR(palette.shadow.a, 128.0F / 255.0F, 1e-6F);
    TEST_CHECK(close(palette.primary, hex("#cbc4cb")));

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
