// MaterialSymbol: axis bookkeeping, and the ink of the rendered glyph against Qt's. The pixel part needs a
// surfaceless GLES context and the Material Symbols Rounded font; without them it is skipped.

#include "ii/kit/material_symbol.h"
#include "render/scene/node.h"
#include "tests/gl_test_harness.h"
#include "tests/test_check.h"

#include <algorithm>
#include <cstdio>
#include <fontconfig/fontconfig.h>
#include <memory>
#include <string>

namespace {

  using gl_test::Harness;
  using gl_test::Image;
  using ii::kit::MaterialSymbol;

  float axis(const MaterialSymbol& symbol, const char* tag) {
    for (const auto& variation : symbol.fontVariations()) {
      if (variation.tag == tag) {
        return variation.value;
      }
    }
    return -1.0F;
  }

  void axesCase() {
    MaterialSymbol symbol("memory", 16.0F, 0.0F);
    TEST_NEAR(axis(symbol, "FILL"), 0.0F, 0.0F);
    TEST_NEAR(axis(symbol, "opsz"), 16.0F, 0.0F);
    // Qt paints the QML icons at wght 500; see the class comment.
    TEST_NEAR(axis(symbol, "wght"), 500.0F, 0.0F);

    // One decimal, as MaterialSymbol.qml's truncatedFill.
    symbol.setFill(0.34F);
    TEST_NEAR(axis(symbol, "FILL"), 0.3F, 1e-6F);
    symbol.setFill(0.96F);
    TEST_NEAR(axis(symbol, "FILL"), 1.0F, 1e-6F);
    TEST_NEAR(symbol.fill(), 1.0F, 1e-6F);

    symbol.setIconSize(24.0F);
    TEST_NEAR(axis(symbol, "opsz"), 24.0F, 0.0F);
    TEST_NEAR(symbol.fontSize(), 24.0F, 0.0F);
    TEST_NEAR(axis(symbol, "wght"), 500.0F, 0.0F);
  }

  bool fontInstalled() {
    FcPattern* pattern = FcPatternCreate();
    FcPatternAddString(pattern, FC_FAMILY, reinterpret_cast<const FcChar8*>(MaterialSymbol::kDefaultFamily));
    FcConfigSubstitute(nullptr, pattern, FcMatchPattern);
    FcDefaultSubstitute(pattern);
    FcResult result = FcResultNoMatch;
    FcPattern* match = FcFontMatch(nullptr, pattern, &result);
    bool found = false;
    if (match != nullptr) {
      FcChar8* family = nullptr;
      found = FcPatternGetString(match, FC_FAMILY, 0, &family) == FcResultMatch
          && std::string(reinterpret_cast<const char*>(family)) == MaterialSymbol::kDefaultFamily;
      FcPatternDestroy(match);
    }
    FcPatternDestroy(pattern);
    return found;
  }

  // Sum of the alpha coverage of "memory" drawn white at the given size and fill.
  float inkArea(Harness& h, float size, float fill, float weightOverride = 0.0F) {
    // A text node paints from its line box, and the icon fonts' glyphs sit well above it, so the glyph is placed
    // low in a large canvas; the ink must stay clear of the canvas border for the sum to be the whole glyph.
    constexpr float kCanvas = 240.0F;
    Node root;
    root.setSize(kCanvas, kCanvas);
    auto symbol = std::make_unique<MaterialSymbol>("memory", size, fill);
    symbol->setColor(rgba(1.0F, 1.0F, 1.0F, 1.0F));
    symbol->setPosition(100.0F, 150.0F);
    if (weightOverride > 0.0F) {
      auto axes = symbol->fontVariations();
      for (auto& variation : axes) {
        if (variation.tag == "wght") {
          variation.value = weightOverride;
        }
      }
      symbol->setFontVariations(axes);
    }
    root.addChild(std::move(symbol));
    const Image img = h.render(root, kCanvas, kCanvas, 1.0F);
    float sum = 0.0F;
    for (std::uint32_t y = 0; y < img.height; ++y) {
      for (std::uint32_t x = 0; x < img.width; ++x) {
        const float alpha = img.at(x, y).a;
        sum += alpha;
        if (alpha > 0.0F) {
          TEST_CHECK(x > 0 && y > 0 && x + 1 < img.width && y + 1 < img.height);
        }
      }
    }
    return sum;
  }

  // Ink areas of the same glyph painted by Qt 6.12 (QML Text with variableAxes {FILL, opsz}, no wght, white on
  // black, Material Symbols Rounded 4.0): the numbers the knockout icons of the bar have to match.
  struct QtInk {
    float size;
    float fill;
    float area;
  };
  constexpr QtInk kQtInk[] = {
      {16.0F, 0.0F, 60.4F}, {16.0F, 1.0F, 61.0F}, {20.0F, 1.0F, 94.9F}, {40.0F, 0.0F, 392.9F}, {40.0F, 1.0F, 404.9F},
  };

  void inkCase(Harness& h) {
    bool withinBand = true;
    for (const auto& reference : kQtInk) {
      const float ours = inkArea(h, reference.size, reference.fill);
      const float ratio = ours / reference.area;
      std::printf(
          "memory %.0f px fill %.1f: ink %.1f against Qt %.1f (ratio %.3f)\n", reference.size, reference.fill, ours,
          reference.area, ratio
      );
      withinBand = withinBand && ratio > 0.94F && ratio < 1.06F;
    }
    for (const float weight : {400.0F, 500.0F, 600.0F}) {
      std::printf("memory 40 px fill 1.0 wght %.0f: ink %.1f\n", weight, inkArea(h, 40.0F, 1.0F, weight));
    }
    TEST_CHECK(withinBand);
    // The weight axis really moves the ink: the 600 the QML formula suggests is far outside that band.
    const float heavy = inkArea(h, 40.0F, 1.0F, 600.0F);
    TEST_CHECK(heavy / 404.9F > 1.06F);
  }

} // namespace

int main() {
  axesCase();
  FcInit();
  if (!fontInstalled()) {
    std::fprintf(
        stderr, "%s: %s is not installed\n", gl_test::requireGl() ? "font required" : "skipping ink check",
        MaterialSymbol::kDefaultFamily
    );
    return gl_test::unavailable();
  }
  Harness h;
  if (!h.init()) {
    return 77;
  }
  inkCase(h);
  return 0;
}
