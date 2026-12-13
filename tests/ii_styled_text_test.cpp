// StyledText: font selection by content, translation of source text, and measured size.

#include "ii/kit/appearance.h"
#include "ii/kit/styled_text.h"
#include "ii/kit/translation.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <type_traits>
#include <unistd.h>

namespace {

  using ii::kit::Appearance;
  using ii::kit::AppearanceOptions;
  using ii::kit::M3Colors;
  using ii::kit::StyledText;
  static_assert(!std::is_constructible_v<StyledText, Appearance&&>);
  static_assert(!std::is_constructible_v<StyledText, const Appearance&&>);

  float axis(const StyledText& text, const char* tag) {
    for (const auto& variation : text.font().variations) {
      if (variation.tag == tag) {
        return variation.value;
      }
    }
    return -1.0F;
  }

  void fontCase() {
    AppearanceOptions options;
    options.fonts.main = "Main Family";
    options.fonts.numbers = "Numbers Family";
    const Appearance appearance(M3Colors{}, options);

    StyledText text(appearance);
    TEST_NEAR(text.fontSize(), 15.0F, 0.0F);
    TEST_CHECK(text.color() == appearance.m3colors().onBackground);

    text.setText("Hello");
    TEST_CHECK(text.font().family == "Main Family");
    TEST_NEAR(axis(text, "wght"), 450.0F, 0.0F);
    TEST_NEAR(axis(text, "wdth"), 100.0F, 0.0F);
    // Qt leaves a variable font's optical size at its default; so does StyledText.
    TEST_CHECK(!text.font().opticalSizing);
    TEST_CHECK(text.baselineMode() == LabelBaselineMode::LineBox);

    // Digits only: the numbers family, no axes.
    text.setText("2026");
    TEST_CHECK(text.font().family == "Numbers Family");
    TEST_CHECK(text.font().variations.empty());

    // Digits with anything else, or nothing at all, are ordinary text.
    text.setText("20:26");
    TEST_CHECK(text.font().family == "Main Family");
    text.setText("");
    TEST_CHECK(text.font().family == "Main Family");
    TEST_CHECK(StyledText::isNumberText("007"));
    TEST_CHECK(!StyledText::isNumberText("1.5"));
    TEST_CHECK(!StyledText::isNumberText(""));
    text.setFontFamily("Custom Family");
    text.setText("123");
    TEST_CHECK(text.font().family == "Custom Family");
  }

  void translationCase() {
    const auto directory = std::filesystem::temp_directory_path() / ("nitinol-styled-text-test-" + std::to_string(::getpid()));
    std::filesystem::create_directories(directory);
    std::ofstream(directory / "en_US.json") << R"({"Battery": "Battery"})";
    std::ofstream(directory / "vi_VN.json") << R"({"Battery": "Pin"})";
    ii::kit::Translation::instance().init("vi_VN", {directory});

    const Appearance appearance;
    StyledText text(appearance);
    text.setSourceText("Battery");
    TEST_CHECK(text.text() == "Pin");
    text.setSourceText("Not translated");
    TEST_CHECK(text.text() == "Not translated");
    text.setText("Battery"); // final text is not looked up
    TEST_CHECK(text.text() == "Battery");

    ii::kit::Translation::instance().init("en_US", {directory});
    std::filesystem::remove_all(directory);
  }

  void layoutCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);

    StyledText wide(appearance);
    wide.setText("Wide enough text");
    StyledText narrow(appearance);
    narrow.setText("Hi");
    const LayoutSize wideSize = wide.measure(renderer, LayoutConstraints::unconstrained());
    const LayoutSize narrowSize = narrow.measure(renderer, LayoutConstraints::unconstrained());
    TEST_CHECK(narrowSize.width > 0.0F);
    TEST_CHECK(wideSize.width > narrowSize.width);
    // The box is the font's line height whatever the text, so labels of one size line up.
    TEST_CHECK(narrowSize.height > 10.0F && narrowSize.height < 30.0F);
    TEST_NEAR(wideSize.height, narrowSize.height, 0.5F);

    narrow.setPixelSize(30.0F);
    const LayoutSize big = narrow.measure(renderer, LayoutConstraints::unconstrained());
    TEST_CHECK(big.height > narrowSize.height * 1.5F);
  }

  // The sizes Qt 6 gives end-4's StyledText in Google Sans Flex (implicitWidth/implicitHeight of the QML Text, measured
  // with the same font): the line box is the ascender plus descender rounded up, never the taller clipping extents,
  // and the glyphs keep the default optical size. Widths allow for Pango's whole-pixel advances.
  void qtSizeCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);
    struct Expected {
      const char* text;
      float pixelSize;
      bool demiBold;
      float width;
      float height;
    };
    for (const Expected& expected : {
             Expected{"Sunday, December 13, 2026", 16.0F, true, 199.25F, 21.0F},
             Expected{"System uptime:", 15.0F, false, 106.14F, 19.0F},
             Expected{"No pending tasks", 15.0F, false, 118.75F, 19.0F},
             Expected{"Sun, 13/12", 13.0F, false, 55.97F, 17.0F},
         }) {
      StyledText text(appearance);
      text.setText(expected.text);
      text.setPixelSize(expected.pixelSize);
      if (expected.demiBold) {
        text.setFontWeight(FontWeight::SemiBold);
      }
      const LayoutSize size = text.measure(renderer, LayoutConstraints::unconstrained());
      TEST_NEAR(size.height, expected.height, 0.0F);
      TEST_NEAR(size.width, expected.width, 3.0F);
      // The baseline is one ascender (0.966 em in this font) below the top.
      TEST_NEAR(text.baselineOffset(), 0.966F * expected.pixelSize, 0.05F);
    }

    // Two lines are two line heights, rounded up once: 2 x 18.77 at 15 px.
    StyledText lines(appearance);
    lines.setText("  1. Write tests\n  2. Review");
    const LayoutSize twoLines = lines.measure(renderer, LayoutConstraints::unconstrained());
    TEST_NEAR(twoLines.height, 38.0F, 0.0F);
    // An empty text still has one line, as a QML Text does.
    StyledText empty(appearance);
    TEST_NEAR(empty.measure(renderer, LayoutConstraints::unconstrained()).height, 19.0F, 0.0F);
  }

} // namespace

int main() {
  fontCase();
  translationCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return 77;
  }
  layoutCase(harness);
  if (ii_test::fontInstalled(Appearance().fonts().main)) {
    qtSizeCase(harness);
  } else {
    std::fprintf(stderr, "skipping Qt size checks: %s is not installed\n", Appearance().fonts().main.c_str());
  }
  return 0;
}
