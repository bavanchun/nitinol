// Feed subscriptions and the compositor feed that publishes snapshots to the bar's widgets.

#include "ii/bar/compositor_feed.h"
#include "ii/bar/feed.h"
#include "tests/test_check.h"

#include <memory>
#include <vector>

namespace {

  using namespace ii::bar;

  void subscriptions() {
    Feed<int> feed;
    std::vector<int> a;
    std::vector<int> b;
    auto first = feed.subscribe([&a](const int& value) { a.push_back(value); });
    auto second = feed.subscribe([&b](const int& value) { b.push_back(value); });
    TEST_CHECK(feed.listeners() == 2);
    feed.publish(1);
    feed.publish(2);
    TEST_CHECK((a == std::vector<int>{1, 2}) && (b == std::vector<int>{1, 2}));
    TEST_CHECK(feed.current() == 2);

    first.reset();
    TEST_CHECK(feed.listeners() == 1 && !first.active());
    feed.publish(3);
    TEST_CHECK((a == std::vector<int>{1, 2}) && (b == std::vector<int>{1, 2, 3}));

    // Moving keeps the subscription, and the moved-from one is inert.
    auto moved = std::move(second);
    TEST_CHECK(moved.active() && !second.active());
    feed.publish(4);
    TEST_CHECK(b.back() == 4);

    // Destroying a subscription unsubscribes; a late joiner is not told old values.
    {
      auto temporary = feed.subscribe([](const int&) {});
    }
    TEST_CHECK(feed.listeners() == 1);
  }

  void outlivingTheFeed() {
    Feed<int>::Subscription survivor;
    {
      Feed<int> feed;
      survivor = feed.subscribe([](const int&) {});
      TEST_CHECK(survivor.active());
    }
    TEST_CHECK(!survivor.active());
    survivor.reset(); // must not touch the dead registry
  }

  void unsubscribeWhilePublishing() {
    Feed<int> feed;
    std::vector<int> calls;
    Feed<int>::Subscription late;
    Feed<int>::Subscription early;
    early = feed.subscribe([&](const int&) {
      calls.push_back(1);
      late.reset(); // the later listener goes before its turn
    });
    late = feed.subscribe([&](const int&) { calls.push_back(2); });
    feed.publish(0);
    TEST_CHECK((calls == std::vector<int>{1}));
    TEST_CHECK(feed.listeners() == 1);
  }

  class FakeView final : public CompositorView {
  public:
    CompositorSnapshot state;
    mutable int reads = 0;
    std::vector<int> focused;

    [[nodiscard]] CompositorSnapshot snapshot() const override {
      ++reads;
      return state;
    }
    void focusWorkspace(OutputKey, int id) override { focused.push_back(id); }
    void focusRelativeWorkspace(int) override {}
    void toggleSpecialWorkspace() override {}
  };

  void compositorFeed() {
    FakeView view;
    view.state.workspaceIds = {1, 2};
    CompositorFeed feed(&view);

    // Nobody listens: a change in the compositor costs nothing.
    feed.refresh();
    TEST_CHECK(view.reads == 0);

    std::vector<CompositorSnapshot> seen;
    auto subscription = feed.subscribe([&seen](const CompositorSnapshot& s) { seen.push_back(s); });
    // The first listener primes the snapshot.
    TEST_CHECK(view.reads == 1);
    TEST_CHECK(feed.snapshot().workspaceIds == (std::vector<int>{1, 2}));
    TEST_CHECK(seen.size() == 1);

    // An unchanged snapshot is not published.
    feed.refresh();
    feed.refresh();
    TimerManager::instance().tick();
    TEST_CHECK(view.reads == 2 && seen.size() == 1);
    view.state.workspaceIds = {1, 2, 3};
    feed.refresh();
    TimerManager::instance().tick();
    TEST_CHECK(seen.size() == 2 && seen.back().workspaceIds.size() == 3);

    // A second listener does not read again, and leaving stops the reading.
    auto other = feed.subscribe([](const CompositorSnapshot&) {});
    TEST_CHECK(view.reads == 3);
    subscription.reset();
    other.reset();
    feed.refresh();
    TEST_CHECK(view.reads == 3);
  }

  void dispatchStrings() {
    const auto next = relativeWorkspaceDispatch(1);
    const auto previous = relativeWorkspaceDispatch(-1);
    const auto special = specialWorkspaceDispatch();
    TEST_CHECK(next.lua == "hl.dsp.focus({workspace = \"r+1\"})" && next.legacy == "workspace r+1");
    TEST_CHECK(previous.lua == "hl.dsp.focus({workspace = \"r-1\"})" && previous.legacy == "workspace r-1");
    TEST_CHECK(
        special.lua == "hl.dsp.workspace.toggle_special(\"special\")"
        && special.legacy == "togglespecialworkspace special"
    );
  }

  void snapshotMapping() {
    int first = 0, second = 0;
    const auto mapped = mapCompositorSnapshot(
        {{.id = "1"}, {.id = "named"}, {.id = "12"}},
        {{.workspaceKey = "1", .appId = "app", .title = "title", .width = 80, .height = 60},
         {.workspaceKey = "special:scratch", .appId = "ignored"}},
        ActiveToplevelInfo{.appId = "focused", .title = "focused title"}, &second,
        {{.output = &first, .workspaces = {{.id = "1", .active = true}}, .overlays = {"special:scratch"}},
         {.output = &second, .workspaces = {{.id = "12", .active = true}}}}
    );
    TEST_CHECK((mapped.workspaceIds == std::vector<int>{1, 12}));
    TEST_CHECK(mapped.clients.size() == 1 && mapped.clients[0].width == 80 && mapped.clients[0].title == "title");
    TEST_CHECK(mapped.activeWindow->appId == "focused" && mapped.focusedOutput == &second);
    TEST_CHECK(mapped.state(&first)->activeWorkspace == 1 && mapped.state(&first)->special == "scratch");
    TEST_CHECK(mapped.state(&second)->activeWorkspace == 12 && mapped.state(&second)->special.empty());
  }

  void withoutACompositor() {
    CompositorFeed feed(nullptr);
    int calls = 0;
    auto subscription = feed.subscribe([&calls](const CompositorSnapshot&) { ++calls; });
    feed.refresh();
    TEST_CHECK(calls == 0);
    TEST_CHECK(feed.snapshot().workspaceIds.empty());
    TEST_CHECK(feed.view() == nullptr);
  }

} // namespace

int main() {
  subscriptions();
  outlivingTheFeed();
  unsubscribeWhilePublishing();
  compositorFeed();
  dispatchStrings();
  snapshotMapping();
  withoutACompositor();
  return 0;
}
