// Workspaces: geometry of the pills and the active indicator, number and icon state, input, and pixels.

#include "ii/bar/compositor_feed.h"
#include "ii/bar/workspaces.h"
#include "ii/kit/appearance.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <cstdint>
#include <linux/input-event-codes.h>
#include <memory>
#include <string>
#include <vector>

namespace {

  using namespace ii::bar;
  using ii::kit::Appearance;

  int outputId = 1;
  const OutputKey kOutput = &outputId;

  class FakeView final : public CompositorView {
  public:
    CompositorSnapshot state;
    std::vector<int> focused;
    std::vector<int> relative;
    int specialToggles = 0;

    [[nodiscard]] CompositorSnapshot snapshot() const override { return state; }
    void focusWorkspace(OutputKey output, int id) override {
      TEST_CHECK(output == kOutput);
      focused.push_back(id);
    }
    void focusRelativeWorkspace(int delta) override { relative.push_back(delta); }
    void toggleSpecialWorkspace() override { ++specialToggles; }
  };

  void fill(FakeView& view, int active, std::vector<int> existing, std::vector<ClientInfo> clients, bool focus) {
    view.state = CompositorSnapshot{};
    view.state.workspaceIds = std::move(existing);
    view.state.clients = std::move(clients);
    view.state.outputs.emplace_back(kOutput, OutputState{.activeWorkspace = active});
    view.state.focusedOutput = kOutput;
    if (focus) {
      view.state.activeWindow = ActiveToplevelInfo{.appId = "kitty", .title = "t"};
    }
  }

  struct Fixture {
    ii_test::MotionGuard motion{false};
    Appearance appearance;
    FakeView view;
    CompositorFeed feed{&view};
    std::vector<std::pair<std::string, int>> iconRequests;
    Node root;
    Workspaces* workspaces = nullptr;

    Fixture(
        WorkspaceOptions options, int active, std::vector<int> existing, std::vector<ClientInfo> clients, bool focus
    ) {
      fill(view, active, std::move(existing), std::move(clients), focus);
      root.setSize(300.0F, 40.0F);
      workspaces = static_cast<Workspaces*>(root.addChild(
          std::make_unique<Workspaces>(appearance, feed, kOutput, options, [this](const std::string& appId, int size) {
            iconRequests.emplace_back(appId, size);
            return std::string();
          })
      ));
    }

    void layout(gl_test::Harness& harness) {
      auto renderer = ii_test::makeRenderer(harness);
      workspaces->measure(renderer, LayoutConstraints::unconstrained());
      workspaces->arrange(renderer, LayoutRect{.x = 0.0F, .y = 7.0F, .width = 260.0F, .height = 26.0F});
      root.layout(renderer);
    }

    void change(int active, std::vector<int> existing, std::vector<ClientInfo> clients, bool focus) {
      fill(view, active, std::move(existing), std::move(clients), focus);
      feed.refresh();
      TimerManager::instance().tick();
    }
  };

  const std::vector<ClientInfo> kTwoWindows{
      {.workspace = 1, .appId = "kitty", .title = "t", .width = 100, .height = 100},
      {.workspace = 4, .appId = "firefox", .title = "f", .width = 100, .height = 100},
  };

  void geometry(gl_test::Harness& harness) {
    Fixture f({}, 3, {1, 3, 4}, kTwoWindows, true);
    f.layout(harness);
    auto renderer = ii_test::makeRenderer(harness);
    const LayoutSize size = f.workspaces->measure(renderer, LayoutConstraints::unconstrained());
    TEST_NEAR(size.width, 260.0F, 0.01F);
    TEST_NEAR(size.height, 40.0F, 0.01F);

    // The active indicator is a 22 px pill 2 px inside its cell.
    const auto active = f.workspaces->activeIndicatorRect();
    TEST_NEAR(active.x, 2.0F * 26.0F + 2.0F, 0.5F);
    TEST_NEAR(active.width, 22.0F, 0.5F);
    TEST_NEAR(active.height, 22.0F, 0.5F);

    // Occupied pills: workspace 1 stands alone; 3 (active, focused window) and 4 run together.
    TEST_NEAR(f.workspaces->occupiedPillRect(0).width, 26.0F, 0.5F);
    TEST_NEAR(f.workspaces->occupiedPillRect(1).width, 0.0F, 0.5F);
    TEST_NEAR(f.workspaces->occupiedPillRect(2).width, 39.0F, 0.5F);
    TEST_NEAR(f.workspaces->occupiedPillRect(3).width, 39.0F, 0.5F);
    TEST_NEAR(f.workspaces->occupiedPillRect(3).x, 3.0F * 26.0F - 13.0F, 0.5F);

    // Moving the active workspace moves the indicator.
    f.change(8, {1, 4, 8}, kTwoWindows, false);
    f.layout(harness);
    TEST_CHECK(f.workspaces->model().activeIndex == 7);
    TEST_NEAR(f.workspaces->activeIndicatorRect().x, 7.0F * 26.0F + 2.0F, 0.5F);
    // The second group of ten.
    f.change(12, {12}, {}, false);
    f.layout(harness);
    TEST_CHECK(f.workspaces->model().cells.front().id == 11);
    TEST_NEAR(f.workspaces->activeIndicatorRect().x, 1.0F * 26.0F + 2.0F, 0.5F);

    // A smaller count narrows the widget.
    WorkspaceOptions five;
    five.shown = 5;
    f.workspaces->setOptions(five);
    f.layout(harness);
    TEST_NEAR(f.workspaces->measure(renderer, LayoutConstraints::unconstrained()).width, 130.0F, 0.01F);
    TEST_CHECK(f.workspaces->model().cells.size() == 5);
  }

  void numbersAndIcons(gl_test::Harness& harness) {
    Fixture f({}, 1, {1, 4}, kTwoWindows, true);
    f.layout(harness);
    // Icons on, numbers off: the cells with a window show their icon, and the icon is asked for by class.
    TEST_CHECK(f.workspaces->iconVisible(0) && f.workspaces->iconVisible(3));
    TEST_CHECK(!f.workspaces->iconVisible(1));
    TEST_CHECK(f.workspaces->iconAppId(0) == "kitty" && f.workspaces->iconAppId(3) == "firefox");
    TEST_CHECK(!f.workspaces->showsNumber(0) && !f.workspaces->showsNumber(1));
    TEST_CHECK(!f.iconRequests.empty());
    for (const auto& [appId, size] : f.iconRequests) {
      TEST_CHECK(!appId.empty() && size >= 18);
    }

    // Holding super shows every number and tucks the icons into the corners.
    f.workspaces->setSuperHeld(true);
    f.layout(harness);
    TEST_CHECK(f.workspaces->superHeld());
    TEST_CHECK(f.workspaces->showsNumber(0) && f.workspaces->showsNumber(1) && f.workspaces->showsNumber(9));
    TEST_CHECK(f.workspaces->iconVisible(0));
    f.workspaces->setSuperHeld(false);
    TEST_CHECK(!f.workspaces->showsNumber(0));

    // Icons off with numbers always on: numbers everywhere.
    WorkspaceOptions numbers;
    numbers.showAppIcons = false;
    numbers.alwaysShowNumbers = true;
    f.workspaces->setOptions(numbers);
    f.layout(harness);
    TEST_CHECK(f.workspaces->showsNumber(0) && f.workspaces->showsNumber(5));
    TEST_CHECK(!f.workspaces->iconVisible(0));

    // Always-on numbers give way to an icon.
    WorkspaceOptions mixed;
    mixed.alwaysShowNumbers = true;
    f.workspaces->setOptions(mixed);
    f.layout(harness);
    TEST_CHECK(!f.workspaces->showsNumber(0) && f.workspaces->showsNumber(1));
  }

  void input(gl_test::Harness& harness) {
    Fixture f({}, 2, {2}, {}, false);
    f.layout(harness);
    int overview = 0;
    f.workspaces->setOnToggleOverview([&overview] { ++overview; });
    // Cells are 26 px wide, from the widget's left edge.
    f.workspaces->dispatchEnter(5.0F * 26.0F + 3.0F, 13.0F);
    f.workspaces->dispatchPress(5.0F * 26.0F + 3.0F, 13.0F, BTN_LEFT, true);
    f.workspaces->dispatchPress(5.0F * 26.0F + 3.0F, 13.0F, BTN_LEFT, false);
    TEST_CHECK((f.view.focused == std::vector<int>{6}));
    TEST_CHECK(f.workspaces->hoverIndex() == 5);

    f.workspaces->dispatchPress(3.0F, 13.0F, BTN_LEFT, true);
    TEST_CHECK(f.view.focused.back() == 1);
    f.workspaces->dispatchPress(3.0F, 13.0F, BTN_LEFT, false);

    // The pointer past the last cell still hits the last one.
    f.workspaces->dispatchPress(259.0F, 13.0F, BTN_LEFT, true);
    TEST_CHECK(f.view.focused.back() == 10);
    f.workspaces->dispatchPress(259.0F, 13.0F, BTN_LEFT, false);

    f.workspaces->dispatchPress(10.0F, 13.0F, BTN_RIGHT, true);
    TEST_CHECK(overview == 1);
    f.workspaces->dispatchPress(10.0F, 13.0F, BTN_RIGHT, false);
    f.workspaces->dispatchPress(10.0F, 13.0F, BTN_BACK, true);
    f.workspaces->dispatchPress(10.0F, 13.0F, BTN_BACK, false);
    TEST_CHECK(f.view.specialToggles == 1);
    TEST_CHECK(f.view.focused.size() == 3);

    // One wheel notch down goes to the next workspace, one up to the previous.
    TEST_CHECK(f.workspaces->dispatchAxis(50.0F, 13.0F, 0, 0, 15.0, 0, 120, 1.0F, 1));
    TEST_CHECK((f.view.relative == std::vector<int>{1}));
    TEST_CHECK(f.workspaces->dispatchAxis(50.0F, 13.0F, 0, 0, -15.0, 0, -120, -1.0F, 2));
    TEST_CHECK((f.view.relative == std::vector<int>{1, -1}));

    TEST_CHECK(!f.workspaces->dispatchAxis(50.0F, 13.0F, 1, 0, 15.0, 0, 120, 1.0F, 3));
    TEST_CHECK((f.view.relative == std::vector<int>{1, -1}));

    // Without a compositor the clicks do nothing and do not crash.
    CompositorFeed nobody(nullptr);
    Workspaces idle(f.appearance, nobody, kOutput, WorkspaceOptions{}, [](const std::string&, int) {
      return std::string();
    });
    idle.setSize(260.0F, 26.0F);
    idle.dispatchPress(3.0F, 3.0F, BTN_LEFT, true);
    idle.dispatchPress(3.0F, 3.0F, BTN_LEFT, false);
    TEST_CHECK(idle.dispatchAxis(50.0F, 13.0F, 0, 0, 15.0, 0, 120, 1.0F, 1));
  }

  void special(gl_test::Harness& harness) {
    Fixture f({}, 1, {1}, kTwoWindows, true);
    f.layout(harness);
    TEST_NEAR(f.workspaces->specialBlur(), 0.0F, 0.0F);
    f.view.state.outputs[0].second.special = "scratch";
    f.feed.refresh();
    TimerManager::instance().tick();
    f.layout(harness);
    TEST_CHECK(f.workspaces->model().specialActive());
    TEST_CHECK(f.workspaces->specialText() == "scratch");
    TEST_CHECK(f.workspaces->specialBlur() > 0.0F);
    f.view.state.outputs[0].second.special.clear();
    f.feed.refresh();
    TimerManager::instance().tick();
    TEST_NEAR(f.workspaces->specialBlur(), 0.0F, 0.0F);
  }

  void updates(gl_test::Harness& harness) {
    Fixture f({}, 1, {1}, kTwoWindows, true);
    f.layout(harness);
    TEST_CHECK(f.feed.hasListeners());
    const std::size_t requests = f.iconRequests.size();
    // An event that changes nothing leaves the widget alone.
    f.feed.refresh();
    TimerManager::instance().tick();
    f.layout(harness);
    TEST_CHECK(f.iconRequests.size() == requests);
    // Dropping the widget stops its listening.
    (void)f.root.removeChild(f.workspaces);
    TEST_CHECK(!f.feed.hasListeners());
  }

  void pixels(gl_test::Harness& harness) {
    for (const float scale : {1.0F, 2.0F}) {
      Fixture empty({}, 1, {1}, {}, false);
      empty.layout(harness);
      const gl_test::Image idle = harness.render(empty.root, 300.0F, 40.0F, scale);
      const auto at = [&](const gl_test::Image& image, float x, float y) {
        return image.at(static_cast<std::uint32_t>(x * scale), static_cast<std::uint32_t>(y * scale));
      };
      // The active pill (cell 1, 13 px wide from 2 to 24, y 9 to 31) is opaque; far cells show only a small dot.
      TEST_NEAR(at(idle, 6.0F, 20.0F).a, 1.0F, 0.05F);
      TEST_NEAR(at(idle, 100.0F, 5.0F).a, 0.0F, 0.0F);
      TEST_NEAR(at(idle, 280.0F, 20.0F).a, 0.0F, 0.0F);
      const float idleInk = ii_test::alphaSum(idle);
      TEST_CHECK(idleInk > 100.0F * scale * scale);

      // With a window in an inactive cell a pill appears there.
      Fixture busy({}, 1, {1, 4}, kTwoWindows, true);
      busy.layout(harness);
      const gl_test::Image full = harness.render(busy.root, 300.0F, 40.0F, scale);
      TEST_CHECK(at(full, 3.0F * 26.0F + 3.0F, 20.0F).a > 0.5F);
      TEST_CHECK(ii_test::alphaSum(full) > idleInk);
    }
  }

} // namespace

int main() {
  gl_test::Harness harness;
  if (!harness.init()) {
    return 77;
  }
  geometry(harness);
  numbersAndIcons(harness);
  input(harness);
  special(harness);
  updates(harness);
  pixels(harness);
  return 0;
}
