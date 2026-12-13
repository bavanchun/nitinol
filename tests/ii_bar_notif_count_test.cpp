// NotifCount: the state mapping from the legacy bridge, the reveal and ping rules, and the bell with its ping.

#include "ii/bar/notif_count.h"
#include "ii/kit/appearance.h"
#include "ii/legacy_state.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <memory>
#include <nlohmann/json.hpp>
#include <string>

namespace {

  using ii::bar::NotifCount;
  using ii::bar::NotifCountOptions;
  using ii::bar::NotifState;
  using ii::kit::Appearance;

  void stateCase() {
    ii::LegacyState legacy;
    TEST_CHECK(ii::bar::notifStateFrom(legacy) == NotifState{});
    TEST_CHECK(legacy.set("notifUnread", "7").ok);
    TEST_CHECK(legacy.set("notifSilent", "true").ok);
    const NotifState state = ii::bar::notifStateFrom(legacy);
    TEST_CHECK(state.silent && state.unread == 7);

    // The indicator shows while silent or unread; the ping only when not silent and unread.
    using ii::bar::notifPingShown;
    using ii::bar::notifRevealed;
    TEST_CHECK(!notifRevealed({.silent = false, .unread = 0}));
    TEST_CHECK(notifRevealed({.silent = false, .unread = 1}));
    TEST_CHECK(notifRevealed({.silent = true, .unread = 0}));
    TEST_CHECK(notifRevealed({.silent = true, .unread = 5}));
    TEST_CHECK(!notifPingShown({.silent = false, .unread = 0}));
    TEST_CHECK(notifPingShown({.silent = false, .unread = 2}));
    TEST_CHECK(!notifPingShown({.silent = true, .unread = 2}));
    TEST_CHECK(std::string(ii::bar::notifIconName({.silent = true, .unread = 0})) == "notifications_paused");
    TEST_CHECK(std::string(ii::bar::notifIconName({.silent = false, .unread = 3})) == "notifications");

    TEST_CHECK(!NotifCountOptions{}.showUnreadCount);
    TEST_CHECK(
        NotifCountOptions::fromJson(
            nlohmann::json::parse(R"({"bar": {"indicators": {"notifications": {"showUnreadCount": true}}}})")
        )
            .showUnreadCount
    );
    TEST_CHECK(!NotifCountOptions::fromJson(nlohmann::json::object()).showUnreadCount);
  }

  void widgetCase() {
    const Appearance appearance;
    NotifState state;
    int reads = 0;
    NotifCount widget(appearance, NotifCountOptions{}, [&] {
      ++reads;
      return state;
    });
    TEST_CHECK(!widget.revealed() && !widget.pingShown());
    TEST_CHECK(widget.iconName() == "notifications");

    state = NotifState{.silent = false, .unread = 4};
    widget.refresh();
    TEST_CHECK(widget.revealed() && widget.pingShown());

    widget.clearDirty();
    widget.refresh();
    TEST_CHECK(!widget.layoutDirty());

    state.silent = true;
    widget.refresh();
    TEST_CHECK(widget.iconName() == "notifications_paused");
    TEST_CHECK(widget.revealed() && !widget.pingShown());

    widget.setOptions(NotifCountOptions{.showUnreadCount = true});
    state = NotifState{.silent = false, .unread = 12};
    widget.refresh();
    TEST_CHECK(widget.countText() == "12");
  }

  gl_test::Image draw(
      gl_test::Harness& harness, const Appearance& appearance, NotifState state, bool showCount, float scale,
      LayoutSize* outSize
  ) {
    Node root;
    root.setSize(40.0F, 40.0F);
    auto* widget = static_cast<NotifCount*>(root.addChild(
        std::make_unique<NotifCount>(appearance, NotifCountOptions{.showUnreadCount = showCount}, [state] {
          return state;
        })
    ));
    widget->setColor(rgba(0.0F, 0.0F, 1.0F, 1.0F));
    auto renderer = ii_test::makeRenderer(harness);
    const LayoutSize size = widget->measure(renderer, LayoutConstraints::unconstrained());
    widget->arrange(renderer, LayoutRect{.x = 10.0F, .y = 10.0F, .width = size.width, .height = size.height});
    *outSize = size;
    return harness.render(root, 40.0F, 40.0F, scale);
  }

  void pixelCase(gl_test::Harness& harness) {
    const Appearance appearance;
    const Color ping = appearance.colors().colOnLayer0;
    for (const float scale : {1.0F, 2.0F}) {
      LayoutSize size;
      const gl_test::Image dot = draw(harness, appearance, {.silent = false, .unread = 3}, false, scale, &size);
      // The bell is 19 px: about as wide as tall and nothing like the 8 px dot.
      TEST_CHECK(size.width > 12.0F && size.width < 26.0F);
      TEST_CHECK(size.height > 14.0F && size.height < 30.0F);
      const auto px = [&](const gl_test::Image& image, float x, float y) {
        return image.at(static_cast<std::uint32_t>(x * scale), static_cast<std::uint32_t>(y * scale));
      };
      // The dot's centre: 1 px in from the right edge, 3 px down, 8 px across.
      const float cx = 10.0F + size.width - 1.0F - 4.0F;
      const float cy = 10.0F + 3.0F + 4.0F;
      const gl_test::Pixel centre = px(dot, cx, cy);
      TEST_NEAR(centre.a, 1.0F, 0.05F);
      TEST_NEAR(centre.r, ping.r, 0.06F);
      TEST_NEAR(centre.g, ping.g, 0.06F);
      // Its corner square is empty: the dot is round.
      TEST_NEAR(px(dot, 10.0F + size.width - 1.0F - 0.3F, 10.0F + 3.0F + 0.3F).a, 0.0F, 0.05F);

      const float dotInk = ii_test::alphaSum(dot);
      const gl_test::Image none = draw(harness, appearance, {.silent = false, .unread = 0}, false, scale, &size);
      TEST_CHECK(dotInk > ii_test::alphaSum(none) + 10.0F * scale * scale);

      // With the number, the ping is a disc at the top-right corner, sized by its text, and carries the digit.
      const gl_test::Image counted = draw(harness, appearance, {.silent = false, .unread = 8}, true, scale, &size);
      const float countedInk = ii_test::alphaSum(counted);
      TEST_CHECK(countedInk > ii_test::alphaSum(none));
      TEST_NEAR(px(counted, 10.0F + size.width - 0.5F, 10.0F + 0.5F).a, 0.0F, 0.05F); // the corner of the disc's box
    }
  }

} // namespace

int main() {
  stateCase();
  widgetCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  pixelCase(harness);
  return 0;
}
