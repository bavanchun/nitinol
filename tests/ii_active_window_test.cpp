// ActiveWindow: the two lines, per output, elision, and following the compositor only while shown.

#include "ii/bar/active_window.h"
#include "ii/kit/appearance.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <memory>
#include <string>
#include <vector>

namespace {

  using namespace ii::bar;
  using ii::kit::Appearance;

  int idA = 1;
  int idB = 2;
  const OutputKey kA = &idA;
  const OutputKey kB = &idB;

  class FakeView final : public CompositorView {
  public:
    CompositorSnapshot state;
    [[nodiscard]] CompositorSnapshot snapshot() const override { return state; }
    void focusWorkspace(OutputKey, int) override {}
    void focusRelativeWorkspace(int) override {}
    void toggleSpecialWorkspace() override {}
  };

  void lines(gl_test::Harness& harness) {
    const Appearance appearance;
    FakeView view;
    view.state.focusedOutput = kA;
    view.state.outputs.emplace_back(kA, OutputState{.activeWorkspace = 2});
    view.state.outputs.emplace_back(kB, OutputState{.activeWorkspace = 5});
    view.state.clients = {
        {.workspace = 2, .appId = "kitty", .title = "~/code", .width = 800, .height = 600},
        {.workspace = 5,
         .appId = "firefox",
         .title = "A very long page title that cannot fit in the bar",
         .width = 900,
         .height = 700},
    };
    view.state.activeWindow = ActiveToplevelInfo{.appId = "kitty", .title = "~/code"};
    CompositorFeed feed(&view);

    Node left;
    left.setSize(200.0F, 40.0F);
    auto* a = static_cast<ActiveWindow*>(left.addChild(std::make_unique<ActiveWindow>(appearance, feed, kA)));
    Node leftB;
    leftB.setSize(200.0F, 40.0F);
    auto* b = static_cast<ActiveWindow*>(leftB.addChild(std::make_unique<ActiveWindow>(appearance, feed, kB)));
    auto renderer = ii_test::makeRenderer(harness);
    left.layout(renderer);
    leftB.layout(renderer);

    // The focused output shows the focused window, the other the biggest window on its workspace.
    TEST_CHECK(a->appText() == "kitty" && a->titleText() == "~/code");
    TEST_CHECK(b->appText() == "firefox" && b->titleText().starts_with("A very long"));

    // It sits between its margins and cuts the long title to fit.
    TEST_NEAR(b->x(), ActiveWindow::kLeftMargin, 0.01F);
    TEST_NEAR(b->width(), 200.0F - ActiveWindow::kLeftMargin - ActiveWindow::kRightMargin, 0.01F);
    const auto& lines = b->children();
    TEST_CHECK(lines.size() == 2);
    TEST_CHECK(lines[0]->width() <= b->width() + 0.01F && lines[1]->width() <= b->width() + 0.01F);
    TEST_NEAR(lines[1]->width(), b->width(), 0.5F);
    // Two lines, 4 px closer than their own height, centred in the bar.
    const float top = lines[0]->y();
    const float bottom = lines[1]->y() + lines[1]->height();
    TEST_NEAR(lines[1]->y(), top + lines[0]->height() + ActiveWindow::kLineSpacing, 0.01F);
    TEST_NEAR((top + bottom) / 2.0F, 20.0F, 0.6F);
    TEST_CHECK(lines[0]->height() < lines[1]->height());

    // The left margin moves it.
    b->setLeftMargin(30.0F);
    leftB.layout(renderer);
    TEST_NEAR(b->x(), 30.0F, 0.01F);

    // A focus change reaches the widgets that need it.
    view.state.focusedOutput = kB;
    feed.refresh();
    TimerManager::instance().tick();
    TEST_CHECK(a->appText() == "kitty"); // the biggest window of its workspace is the same
    view.state.clients[0].appId = "alacritty";
    feed.refresh();
    TimerManager::instance().tick();
    TEST_CHECK(a->appText() == "alacritty");

    // Nothing to show: "Desktop" and the workspace.
    view.state.clients.clear();
    view.state.activeWindow.reset();
    feed.refresh();
    TimerManager::instance().tick();
    TEST_CHECK(a->appText() == "Desktop" && a->titleText() == "Workspace 2");
    TEST_CHECK(b->appText() == "Desktop" && b->titleText() == "Workspace 5");

    // A hidden widget does not listen; shown again it catches up.
    a->setShown(false);
    b->setShown(false);
    TEST_CHECK(!feed.hasListeners() && !a->visible());
    view.state.clients = {{.workspace = 2, .appId = "kitty", .title = "back", .width = 10, .height = 10}};
    feed.refresh();
    TimerManager::instance().tick();
    TEST_CHECK(a->appText() == "Desktop");
    a->setShown(true);
    TEST_CHECK(a->visible() && feed.hasListeners());
    TEST_CHECK(a->appText() == "kitty" && a->titleText() == "back");

    // Pixels: something is drawn inside the margins and nothing outside.
    left.layout(renderer);
    const gl_test::Image image = harness.render(left, 200.0F, 40.0F, 1.0F);
    TEST_CHECK(ii_test::alphaSum(image) > 20.0F);
    TEST_NEAR(image.at(2, 20).a, 0.0F, 0.0F);
    TEST_NEAR(image.at(190, 20).a, 0.0F, 0.0F);
  }

} // namespace

int main() {
  gl_test::Harness harness;
  if (!harness.init()) {
    return 77;
  }
  lines(harness);
  return 0;
}
