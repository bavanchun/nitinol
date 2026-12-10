// StyledText: font selection by content, translation of source text, and measured size.

#include "ii/kit/appearance.h"
#include "ii/kit/styled_text.h"
#include "ii/kit/translation.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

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

} // namespace

int main() {
  fontCase();
  translationCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return 77;
  }
  layoutCase(harness);
  return 0;
}
