#include "render/text/cairo_text_renderer.h"
#include "tests/test_check.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fontconfig/fontconfig.h>
#include <print>
#include <string>
#include <string_view>
#include <vector>

namespace {

  bool sameMetrics(const CairoTextRenderer::TextMetrics& lhs, const CairoTextRenderer::TextMetrics& rhs) {
    constexpr float epsilon = 0.0001F;
    return std::abs(lhs.width - rhs.width) < epsilon
        && std::abs(lhs.top - rhs.top) < epsilon
        && std::abs(lhs.bottom - rhs.bottom) < epsilon
        && lhs.lineCount == rhs.lineCount;
  }

  // Wrapping-boundary cache correctness: a cached measurement at one width must
  // not reuse metrics computed for a different width.
  void wrappingBoundaryCase(CairoTextRenderer& renderer) {
    constexpr std::string_view text =
        "Error: Error while parsing table header: expected a comment or whitespace, saw 't'";
    constexpr float fontSize = 14.0F;
    const float naturalWidth = renderer.measure(1.0F, text, fontSize).width;
    constexpr std::array deltas{0.0005F, 0.001F, 0.002F, 0.003F, 0.004F, 0.006F};

    bool boundaryFound = false;
    for (const float delta : deltas) {
      renderer.notifyFontConfigChanged();
      const auto above = renderer.measure(1.0F, text, fontSize, {FontWeight::Normal}, naturalWidth + delta, 3);
      renderer.notifyFontConfigChanged();
      const auto expectedBelow = renderer.measure(1.0F, text, fontSize, {FontWeight::Normal}, naturalWidth - delta, 3);
      if (above.lineCount == expectedBelow.lineCount) {
        continue;
      }

      renderer.notifyFontConfigChanged();
      [[maybe_unused]] const auto cachedAbove =
          renderer.measure(1.0F, text, fontSize, {FontWeight::Normal}, naturalWidth + delta, 3);
      const auto cachedBelow = renderer.measure(1.0F, text, fontSize, {FontWeight::Normal}, naturalWidth - delta, 3);
      // The cached measurement below the boundary must not reuse metrics from above it.
      TEST_CHECK(cachedBelow.lineCount == expectedBelow.lineCount);
      boundaryFound = true;
      break;
    }

    TEST_CHECK(boundaryFound);
  }

  // The metrics cache is keyed by content scale: interleaving 1.0x and 1.25x
  // measurements of the same text must return per-scale-repeatable results, and
  // an intervening call at the other scale must not corrupt the cached result.
  void scaleKeyedCacheCase(CairoTextRenderer& renderer) {
    constexpr std::string_view text = "The quick brown fox";
    constexpr float fontSize = 16.0F;

    const auto oneA = renderer.measure(1.0F, text, fontSize);
    const auto hiA = renderer.measure(1.25F, text, fontSize);
    const auto oneB = renderer.measure(1.0F, text, fontSize); // cache hit at 1.0x
    const auto hiB = renderer.measure(1.25F, text, fontSize); // cache hit at 1.25x

    TEST_CHECK(sameMetrics(oneA, oneB));
    TEST_CHECK(sameMetrics(hiA, hiB));
  }

  void middleEllipsisSpacingCase(CairoTextRenderer& renderer) {
    const TextFont font{.family = "monospace"};
    for (const float scale : {1.0F, 1.25F, 1.5F, 2.0F}) {
      const auto retained = renderer.measure(scale, "MMM…MMM", 14.0F, font);
      const auto glyph = renderer.measure(scale, "M", 14.0F, font);
      const float budget = retained.width + glyph.width * 0.5F;
      const auto text = std::string(40, 'M');
      const auto compact =
          renderer.measure(scale, text, 14.0F, font, budget, 1, TextAlign::Start, TextEllipsize::Middle);
      TEST_CHECK(std::abs(compact.width - retained.width) < 0.01F);
      TEST_CHECK(compact.lineCount == 1);
      TEST_CHECK(sameMetrics(
          compact, renderer.measure(scale, text, 14.0F, font, budget, 1, TextAlign::Start, TextEllipsize::Middle)
      ));
      for (const auto mode : {TextEllipsize::Start, TextEllipsize::End}) {
        const auto normal = renderer.measure(scale, text, 14.0F, font, budget, 1, TextAlign::Start, mode);
        TEST_CHECK(std::abs(normal.width - budget) < 0.01F);
      }
      const auto spaces = renderer.measure(scale, "MMM MMM", 14.0F, font);
      const auto unchanged = renderer.measure(
          scale, "MMM MMM", 14.0F, font, spaces.width + 20.0F, 1, TextAlign::Start, TextEllipsize::Middle
      );
      TEST_CHECK(sameMetrics(spaces, unchanged));
    }
  }

  // Families fontconfig reports as variable fonts (FC_VARIABLE), in fontconfig order.
  std::vector<std::string> variableFontFamilies() {
    std::vector<std::string> families;
    FcPattern* pattern = FcPatternCreate();
    FcPatternAddBool(pattern, FC_VARIABLE, FcTrue);
    FcObjectSet* objects = FcObjectSetBuild(FC_FAMILY, nullptr);
    FcFontSet* set = FcFontList(nullptr, pattern, objects);
    if (set != nullptr) {
      for (int i = 0; i < set->nfont; ++i) {
        FcChar8* family = nullptr;
        if (FcPatternGetString(set->fonts[i], FC_FAMILY, 0, &family) == FcResultMatch && family != nullptr) {
          std::string name(reinterpret_cast<const char*>(family));
          if (std::ranges::find(families, name) == families.end()) {
            families.push_back(std::move(name));
          }
        }
      }
      FcFontSetDestroy(set);
    }
    FcObjectSetDestroy(objects);
    FcPatternDestroy(pattern);
    return families;
  }

  bool sameExtents(const CairoTextRenderer::TextMetrics& lhs, const CairoTextRenderer::TextMetrics& rhs) {
    constexpr float epsilon = 0.0001F;
    return sameMetrics(lhs, rhs)
        && std::abs(lhs.inkLeft - rhs.inkLeft) < epsilon
        && std::abs(lhs.inkRight - rhs.inkRight) < epsilon
        && std::abs(lhs.inkTop - rhs.inkTop) < epsilon
        && std::abs(lhs.inkBottom - rhs.inkBottom) < epsilon;
  }

  TextFont withVariations(std::string family, std::vector<FontVariation> variations) {
    return TextFont{.family = std::move(family), .variations = std::move(variations)};
  }

  void variationQuantizationCase() {
    TEST_NEAR(quantizeFontVariation(450.0F), 450.0F, 0.0F);
    TEST_NEAR(quantizeFontVariation(-25.0F), -25.0F, 0.0F);
    TEST_NEAR(quantizeFontVariation(0.5F), 0.5F, 0.0F);
    TEST_NEAR(quantizeFontVariation(0.51F), 0.5F, 0.0F);
    TEST_NEAR(quantizeFontVariation(0.99F), 1.0F, 0.0F);
    TEST_NEAR(quantizeFontVariation(0.01F), 0.0F, 0.0F);
    // A FILL sweep 0..1 at any frame rate yields at most 1/step + 1 distinct values.
    std::vector<float> distinct;
    for (int i = 0; i <= 1000; ++i) {
      const float q = quantizeFontVariation(static_cast<float>(i) / 1000.0F);
      if (std::ranges::find(distinct, q) == distinct.end()) {
        distinct.push_back(q);
      }
    }
    TEST_CHECK(distinct.size() == static_cast<std::size_t>(1.0F / kFontVariationStep) + 1);
  }

  // Measuring one string at two `wght` values of an installed variable font must give different
  // extents, and cached results must stay distinct per axis value. Skipped when fontconfig lists
  // no variable font.
  void variableFontWeightCase(CairoTextRenderer& renderer) {
    const auto families = variableFontFamilies();
    if (families.empty()) {
      std::println("SKIP variableFontWeightCase: no variable font installed (fontconfig FC_VARIABLE)");
      return;
    }

    constexpr std::string_view text = "Hamburgefonstiv 0123";
    constexpr float fontSize = 20.0F;
    bool anyDiffers = false;
    for (const auto& family : families) {
      const auto light = renderer.measure(1.0F, text, fontSize, withVariations(family, {{"wght", 300.0F}}));
      const auto heavy = renderer.measure(1.0F, text, fontSize, withVariations(family, {{"wght", 800.0F}}));
      // Cache round trip: re-measuring each must return its own entry, not the other's.
      const auto lightAgain = renderer.measure(1.0F, text, fontSize, withVariations(family, {{"wght", 300.0F}}));
      const auto heavyAgain = renderer.measure(1.0F, text, fontSize, withVariations(family, {{"wght", 800.0F}}));
      TEST_CHECK(sameExtents(light, lightAgain));
      TEST_CHECK(sameExtents(heavy, heavyAgain));
      // A sub-step difference lands on the same quantized value and the same metrics.
      const auto lightJitter = renderer.measure(1.0F, text, fontSize, withVariations(family, {{"wght", 300.004F}}));
      TEST_CHECK(sameExtents(light, lightJitter));

      const bool differs = !sameExtents(light, heavy);
      std::println(
          "variable font '{}': wght 300 width {:.3f} ink {:.3f}..{:.3f}; wght 800 width {:.3f} ink {:.3f}..{:.3f}{}",
          family, light.width, light.inkLeft, light.inkRight, heavy.width, heavy.inkLeft, heavy.inkRight,
          differs ? "" : " (no difference)"
      );
      anyDiffers = anyDiffers || differs;
    }
    TEST_CHECK(anyDiffers);
  }

  // Material Symbols Rounded resolves "memory" to a single ligature glyph through the normal text
  // path: the whole word is about one em wide. Skipped when the font is not installed.
  void materialSymbolsLigatureCase(CairoTextRenderer& renderer) {
    const std::string family = "Material Symbols Rounded";
    const auto families = variableFontFamilies();
    if (std::ranges::find(families, family) == families.end()) {
      std::println("SKIP materialSymbolsLigatureCase: '{}' not installed", family);
      return;
    }
    constexpr float fontSize = 24.0F;
    const std::vector<FontVariation> axes{{"FILL", 0.0F}, {"opsz", 24.0F}, {"wght", 400.0F}, {"GRAD", 0.0F}};
    const auto icon = renderer.measure(1.0F, "memory", fontSize, withVariations(family, axes));
    const auto plain = renderer.measure(1.0F, "memory", fontSize, TextFont{.family = "sans-serif"});
    std::println(
        "'{}' \"memory\": width {:.3f}, ink {:.3f} x {:.3f}; sans-serif \"memory\" width {:.3f}", family, icon.width,
        icon.inkRight - icon.inkLeft, icon.inkBottom - icon.inkTop, plain.width
    );
    // One icon glyph: a one-em advance, with ink no wider than the em box.
    TEST_NEAR(icon.width, fontSize, 0.5F);
    TEST_CHECK(icon.inkRight - icon.inkLeft > fontSize * 0.5F);
    TEST_CHECK(icon.inkRight - icon.inkLeft <= fontSize + 0.5F);
    TEST_CHECK(plain.width > icon.width * 2.0F);

    // FILL changes outlines, not the advance, so the filled variant measures the same width.
    std::vector<FontVariation> filled = axes;
    filled[0].value = 1.0F;
    const auto filledIcon = renderer.measure(1.0F, "memory", fontSize, withVariations(family, filled));
    TEST_NEAR(filledIcon.width, icon.width, 0.5F);
  }

  // TextFont::opticalSizing = false pins a variable font's opsz axis at its default (Qt's behaviour) instead of the
  // size in points fontconfig picks, and measureFont() reports the ascender/descender line extent. Uses Google Sans
  // Flex (opsz 6..144, default 18; ascender 0.966 em, descender 0.286 em); skipped when it is not installed.
  void opticalSizingCase(CairoTextRenderer& renderer) {
    // A font without an opsz axis is unaffected.
    TextFont plain{.family = "sans-serif"};
    TextFont pinnedPlain = plain;
    pinnedPlain.opticalSizing = false;
    TEST_NEAR(
        renderer.measure(1.0F, "Optical size", 16.0F, pinnedPlain).width,
        renderer.measure(1.0F, "Optical size", 16.0F, plain).width, 0.0001F
    );

    const std::string family = "Google Sans Flex";
    const auto families = variableFontFamilies();
    if (std::ranges::find(families, family) == families.end()) {
      std::println("SKIP opticalSizingCase: '{}' not installed", family);
      return;
    }
    constexpr std::string_view text = "Sunday, December 13, 2026";
    constexpr float fontSize = 16.0F;
    TextFont automatic = withVariations(family, {{"wght", 450.0F}});
    TextFont pinned = automatic;
    pinned.opticalSizing = false;
    TextFont explicitDefault = withVariations(family, {{"wght", 450.0F}, {"opsz", 18.0F}});
    TextFont explicitSmall = explicitDefault;
    explicitSmall.variations[1].value = 12.0F;
    explicitSmall.opticalSizing = false;

    const float automaticWidth = renderer.measure(1.0F, text, fontSize, automatic).width;
    const float pinnedWidth = renderer.measure(1.0F, text, fontSize, pinned).width;
    std::println(
        "'{}' 16 px: automatic opsz width {:.2f}, default opsz width {:.2f}", family, automaticWidth, pinnedWidth
    );
    // 16 px is 12 pt, a smaller optical size with wider letters.
    TEST_CHECK(automaticWidth > pinnedWidth + 5.0F);
    TEST_NEAR(pinnedWidth, renderer.measure(1.0F, text, fontSize, explicitDefault).width, 0.0001F);
    // An explicit opsz wins over the pinned default.
    TEST_NEAR(renderer.measure(1.0F, text, fontSize, explicitSmall).width, automaticWidth, 0.0001F);

    const auto line = renderer.measureFont(1.0F, fontSize, pinned);
    TEST_NEAR(line.lineAscent, 0.966F * fontSize, 0.01F);
    TEST_NEAR(line.lineDescent, 0.286F * fontSize, 0.01F);
    // The clipping extents stay in top/bottom and are taller.
    TEST_CHECK(line.bottom - line.top > line.lineAscent + line.lineDescent + 3.0F);
  }

} // namespace

int main() {
  CairoTextRenderer renderer;
  renderer.initialize(nullptr, nullptr);

  scaleKeyedCacheCase(renderer);
  wrappingBoundaryCase(renderer);
  middleEllipsisSpacingCase(renderer);
  variationQuantizationCase();
  variableFontWeightCase(renderer);
  materialSymbolsLigatureCase(renderer);
  opticalSizingCase(renderer);
  return 0;
}
