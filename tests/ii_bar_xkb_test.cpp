// XkbIndicator: the code lookup in base.lst, the abbreviation and the indicator's visibility.

#include "ii/bar/xkb.h"
#include "ii/kit/appearance.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unistd.h>

namespace {

  using ii::bar::XkbCodeResolver;
  using ii::bar::XkbIndicator;
  using ii::bar::XkbState;
  using ii::kit::Appearance;

  constexpr const char* kBaseLst = R"(! model
  pc104           Generic 104-key PC

! layout
  us              English (US)
  ru              Russian
  vn              Vietnamese

! variant
  intl            us: English (US, intl., with dead keys)
  dvorak          us: English (US, Dvorak)
  phonetic        ru: Russian (phonetic)

! option
  grp             Switching to another layout
)";

  void resolverCase() {
    const XkbCodeResolver resolver = XkbCodeResolver::fromText(kBaseLst);
    TEST_CHECK(resolver.codeFor("English (US)") == "us");
    TEST_CHECK(resolver.codeFor("Russian") == "ru");
    TEST_CHECK(resolver.codeFor("Vietnamese") == "vn");
    // A variant is its layout and the variant, so the indicator can show both.
    TEST_CHECK(resolver.codeFor("English (US, Dvorak)") == "us:dvorak");
    TEST_CHECK(resolver.codeFor("Russian (phonetic)") == "ru:phonetic");
    // Unknown names and comment sections resolve to nothing.
    TEST_CHECK(resolver.codeFor("Klingon").empty());
    TEST_CHECK(resolver.codeFor("").empty());
    TEST_CHECK(resolver.codeFor("model").empty());

    // A missing file resolves nothing and does not fail.
    const XkbCodeResolver missing(std::filesystem::path("/nonexistent/base.lst"));
    TEST_CHECK(missing.codeFor("English (US)").empty());
    const auto path = std::filesystem::temp_directory_path() / ("nitinol-xkb-" + std::to_string(getpid()));
    std::filesystem::remove(path);
    const XkbCodeResolver retry(path);
    TEST_CHECK(retry.codeFor("English (US)").empty());
    {
      std::ofstream file(path);
      file << kBaseLst;
    }
    TEST_CHECK(retry.codeFor("English (US)") == "us");
    std::filesystem::remove(path);
    // The first line that names a description wins.
    const XkbCodeResolver doubled = XkbCodeResolver::fromText("! layout\n  aa  Same\n  bb  Same\n");
    TEST_CHECK(doubled.codeFor("Same") == "aa");
  }

  void adapterCase() {
    std::vector<std::string> names{"English (US)"};
    std::string current = "English (US)";
    ii::bar::CompositorXkbSource source(
        [&] { return names; }, [&] { return current; }, XkbCodeResolver::fromText(kBaseLst)
    );
    TEST_CHECK(!source.read().active);
    names.push_back("Russian");
    TEST_CHECK(source.read().code == "us");
    current = "Russian";
    TEST_CHECK(source.read().code == "ru");
    current = "Custom layout";
    TEST_CHECK(source.read().code == "custom");
  }

  void abbreviationCase() {
    using ii::bar::abbreviateLayoutCode;
    TEST_CHECK(abbreviateLayoutCode("us") == "us");
    TEST_CHECK(abbreviateLayoutCode("us:dvorak") == "us\ndvor");
    TEST_CHECK(abbreviateLayoutCode("ru:phonetic") == "ru\nphon");
    TEST_CHECK(abbreviateLayoutCode("de-nodeadkeys") == "de");
    TEST_CHECK(abbreviateLayoutCode("english") == "engl");
    TEST_CHECK(abbreviateLayoutCode("").empty());
    TEST_CHECK(abbreviateLayoutCode("us:") == "us\n");
  }

  void widgetCase() {
    const Appearance appearance;
    XkbState state;
    int reads = 0;
    XkbIndicator indicator(appearance, [&] {
      ++reads;
      return state;
    });
    // One layout: nothing to tell apart, nothing shown.
    TEST_CHECK(!indicator.shown() && !indicator.visible());

    state = XkbState{.active = true, .code = "us"};
    indicator.refresh();
    TEST_CHECK(indicator.shown() && indicator.visible());
    TEST_CHECK(indicator.text() == "us");

    // The same state again costs nothing.
    indicator.clearDirty();
    indicator.refresh();
    TEST_CHECK(!indicator.layoutDirty());

    state.code = "us:dvorak";
    indicator.refresh();
    TEST_CHECK(indicator.text() == "us\ndvor");
    state.active = false;
    indicator.refresh();
    TEST_CHECK(!indicator.visible());
  }

  void layoutCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);
    XkbState state{.active = true, .code = "us"};
    XkbIndicator indicator(appearance, [&] { return state; });

    const LayoutSize one = indicator.measure(renderer, LayoutConstraints::unconstrained());
    TEST_CHECK(one.width > 4.0F && one.height > 8.0F);
    // Two lines are taller, in the smaller font.
    state.code = "us:dvorak";
    indicator.refresh();
    const LayoutSize two = indicator.measure(renderer, LayoutConstraints::unconstrained());
    TEST_CHECK(two.height > one.height);

    state.active = false;
    indicator.refresh();
    const LayoutSize none = indicator.measure(renderer, LayoutConstraints::unconstrained());
    TEST_NEAR(none.width, 0.0F, 0.0F);
    TEST_NEAR(none.height, 0.0F, 0.0F);
  }

  void pixelCase(gl_test::Harness& harness) {
    const Appearance appearance;
    for (const float scale : {1.0F, 2.0F}) {
      for (const bool active : {true, false}) {
        Node root;
        root.setSize(40.0F, 40.0F);
        XkbState state{.active = active, .code = "us"};
        auto* indicator = static_cast<XkbIndicator*>(root.addChild(std::make_unique<XkbIndicator>(appearance, [&] {
          return state;
        })));
        indicator->setColor(rgba(1.0F, 0.0F, 0.0F, 1.0F));
        auto renderer = ii_test::makeRenderer(harness);
        const LayoutSize size = indicator->measure(renderer, LayoutConstraints::unconstrained());
        indicator->arrange(renderer, LayoutRect{.x = 5.0F, .y = 5.0F, .width = size.width, .height = size.height});
        const gl_test::Image image = harness.render(root, 40.0F, 40.0F, scale);
        const float ink = ii_test::alphaSum(image);
        if (active) {
          TEST_CHECK(ink > 3.0F * scale);
          // The colour is the one that was set.
          gl_test::Pixel best;
          for (std::uint32_t y = 0; y < image.height; ++y) {
            for (std::uint32_t x = 0; x < image.width; ++x) {
              best = image.at(x, y).a > best.a ? image.at(x, y) : best;
            }
          }
          TEST_CHECK(best.r > 0.5F && best.g < 0.2F && best.b < 0.2F);
        } else {
          TEST_NEAR(ink, 0.0F, 0.0F);
        }
      }
    }
  }

} // namespace

int main() {
  resolverCase();
  adapterCase();
  abbreviationCase();
  widgetCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  layoutCase(harness);
  pixelCase(harness);
  return 0;
}
