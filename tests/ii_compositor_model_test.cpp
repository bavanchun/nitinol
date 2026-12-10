// The workspace and active-window models: what the bar's widgets derive from the compositor's state.

#include "ii/bar/compositor_model.h"
#include "tests/test_check.h"

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace {

  using namespace ii::bar;

  int outputA = 1;
  int outputB = 2;
  OutputKey keyA = &outputA;
  OutputKey keyB = &outputB;

  CompositorSnapshot snapshotWith(std::vector<int> workspaces, std::vector<ClientInfo> clients, int active) {
    CompositorSnapshot snapshot;
    snapshot.workspaceIds = std::move(workspaces);
    snapshot.clients = std::move(clients);
    snapshot.outputs.emplace_back(keyA, OutputState{.activeWorkspace = active});
    return snapshot;
  }

  void biggestWindow() {
    const std::vector<ClientInfo> clients{
        {.workspace = 1, .appId = "small", .title = "s", .width = 100, .height = 100},
        {.workspace = 1, .appId = "big", .title = "b", .width = 800, .height = 600},
        {.workspace = 1, .appId = "tie", .title = "t", .width = 800, .height = 600},
        {.workspace = 2, .appId = "other", .title = "o", .width = 1, .height = 1},
        {.workspace = 3, .appId = "nosize", .title = "n", .width = 0, .height = 0},
    };
    TEST_CHECK(biggestClient(clients, 1) != nullptr);
    TEST_CHECK(biggestClient(clients, 1)->appId == "big"); // the first of equals
    TEST_CHECK(biggestClient(clients, 2)->appId == "other");
    // A window of unknown size never counts, as in HyprlandData.biggestWindowForWorkspace.
    TEST_CHECK(biggestClient(clients, 3) == nullptr);
    TEST_CHECK(biggestClient(clients, 4) == nullptr);
    TEST_CHECK(biggestClient({}, 1) == nullptr);
  }

  void keys() {
    TEST_CHECK(workspaceNumber("3") == 3);
    TEST_CHECK(workspaceNumber("12") == 12);
    TEST_CHECK(!workspaceNumber("").has_value());
    TEST_CHECK(!workspaceNumber("name:web").has_value());
    TEST_CHECK(!workspaceNumber("special:scratch").has_value());
    TEST_CHECK(!workspaceNumber("3x").has_value());
    TEST_CHECK(specialName("special:scratch") == "scratch");
    TEST_CHECK(specialName("special") == "special");
    TEST_CHECK(specialName("") == "");
  }

  void options() {
    const WorkspaceOptions defaults = WorkspaceOptions::fromJson(nlohmann::json::object());
    TEST_CHECK(defaults == WorkspaceOptions{});
    TEST_CHECK(defaults.shown == 10 && defaults.showAppIcons && !defaults.alwaysShowNumbers);
    TEST_CHECK(defaults.monochromeIcons && !defaults.useNerdFont);
    TEST_CHECK((defaults.numberMap == std::vector<std::string>{"1", "2"}));

    const auto custom = nlohmann::json::parse(R"({"bar":{"workspaces":{
        "shown": 5, "showAppIcons": false, "alwaysShowNumbers": true, "monochromeIcons": false,
        "useNerdFont": true, "numberMap": ["I", "II", 3, "IV"]}}})");
    const WorkspaceOptions read = WorkspaceOptions::fromJson(custom);
    TEST_CHECK(read.shown == 5 && !read.showAppIcons && read.alwaysShowNumbers);
    TEST_CHECK(!read.monochromeIcons && read.useNerdFont);
    TEST_CHECK((read.numberMap == std::vector<std::string>{"I", "II", "IV"})); // non-strings are dropped

    // Wrong types and out-of-range counts keep the defaults.
    const auto bad = nlohmann::json::parse(R"({"bar":{"workspaces":{"shown": 0, "showAppIcons": "yes"}}})");
    TEST_CHECK(WorkspaceOptions::fromJson(bad).shown == 10);
    TEST_CHECK(WorkspaceOptions::fromJson(bad).showAppIcons);
    TEST_CHECK(
        WorkspaceOptions::fromJson(nlohmann::json::parse(R"({"bar":{"workspaces":{"shown": 1000}}})")).shown == 10
    );
    // An empty map is a map.
    TEST_CHECK(
        WorkspaceOptions::fromJson(nlohmann::json::parse(R"({"bar":{"workspaces":{"numberMap": []}}})"))
            .numberMap.empty()
    );
  }

  void groups() {
    // The group is floor((active - 1) / shown); cells count from its first workspace.
    const auto model = [](int active, int shown) {
      return buildWorkspaceModel(snapshotWith({}, {}, active), keyA, shown);
    };
    TEST_CHECK(model(1, 10).cells.front().id == 1 && model(1, 10).activeIndex == 0);
    TEST_CHECK(model(10, 10).cells.back().id == 10 && model(10, 10).activeIndex == 9);
    TEST_CHECK(model(11, 10).cells.front().id == 11 && model(11, 10).activeIndex == 0);
    TEST_CHECK(model(15, 10).cells.size() == 10 && model(15, 10).activeIndex == 4);
    TEST_CHECK(model(7, 5).cells.front().id == 6 && model(7, 5).activeIndex == 1);
    TEST_CHECK(model(3, 5).workspaceIdAt(4) == 5);
    // A count below 1 and an active workspace below 1 are repaired rather than divided by.
    TEST_CHECK(model(1, 0).cells.size() == 1);
    TEST_CHECK(model(0, 10).activeWorkspace == 1);
    TEST_CHECK(model(-1337, 10).activeWorkspace == 1);
    TEST_CHECK(model(101, 10).cells.front().id == 101);
    CompositorSnapshot twoOutputs = snapshotWith({}, {}, 2);
    twoOutputs.outputs.emplace_back(keyB, OutputState{.activeWorkspace = 23});
    TEST_CHECK(buildWorkspaceModel(twoOutputs, keyA, 10).cells.front().id == 1);
    TEST_CHECK(buildWorkspaceModel(twoOutputs, keyB, 10).cells.front().id == 21);
    // An output the snapshot does not know shows workspace 1.
    const WorkspaceModel unknown = buildWorkspaceModel(snapshotWith({}, {}, 4), keyB, 10);
    TEST_CHECK(unknown.activeWorkspace == 1 && unknown.cells.front().id == 1);
  }

  void occupancy() {
    CompositorSnapshot snapshot = snapshotWith(
        {1, 2, 4},
        {
            {.workspace = 1, .appId = "kitty", .title = "t", .width = 10, .height = 10},
            {.workspace = 4, .appId = "firefox", .title = "f", .width = 10, .height = 10},
        },
        1
    );
    // With no window focused, the active workspace is the empty "fake" one: it exists but is not occupied.
    WorkspaceModel model = buildWorkspaceModel(snapshot, keyA, 5);
    TEST_CHECK(!model.cells[0].occupied);
    TEST_CHECK(model.cells[1].occupied);
    TEST_CHECK(!model.cells[2].occupied); // does not exist
    TEST_CHECK(model.cells[3].occupied);
    TEST_CHECK(model.cells[0].hasWindow && model.cells[0].appId == "kitty");
    TEST_CHECK(!model.cells[1].hasWindow && model.cells[1].appId.empty());
    TEST_CHECK(model.cells[3].hasWindow && model.cells[3].appId == "firefox");

    // With a window focused the active workspace counts.
    snapshot.activeWindow = ActiveToplevelInfo{.appId = "kitty", .title = "t"};
    model = buildWorkspaceModel(snapshot, keyA, 5);
    TEST_CHECK(model.cells[0].occupied);

    // A special workspace is carried through.
    snapshot.outputs[0].second.special = "scratch";
    model = buildWorkspaceModel(snapshot, keyA, 5);
    TEST_CHECK(model.specialActive() && model.special == "scratch");
  }

  void pills() {
    CompositorSnapshot snapshot = snapshotWith({1, 2, 3, 5}, {}, 4);
    snapshot.activeWindow = ActiveToplevelInfo{.appId = "x", .title = "y"};
    const WorkspaceModel model = buildWorkspaceModel(snapshot, keyA, 6);
    // Cells 0..2 form a run, 3 (workspace 4) is empty, 4 (workspace 5) stands alone, 5 is empty.
    const auto first = occupiedPill(model, 0, 26.0F);
    TEST_NEAR(first.thickness, 26.0F, 0.0F);
    TEST_NEAR(first.length, 39.0F, 0.0F); // reaches half a cell into its right neighbour
    TEST_NEAR(first.offset, 0.0F, 0.0F);
    const auto middle = occupiedPill(model, 1, 26.0F);
    TEST_NEAR(middle.length, 52.0F, 0.0F); // both neighbours
    TEST_NEAR(middle.offset, -13.0F, 0.0F);
    const auto last = occupiedPill(model, 2, 26.0F);
    TEST_NEAR(last.length, 39.0F, 0.0F);
    TEST_NEAR(last.offset, -13.0F, 0.0F);
    const auto empty = occupiedPill(model, 3, 26.0F);
    TEST_NEAR(empty.thickness, 0.0F, 0.0F);
    TEST_NEAR(empty.length, 0.0F, 0.0F);
    TEST_NEAR(empty.offset, 13.0F, 0.0F); // a point at the cell's centre
    const auto alone = occupiedPill(model, 4, 26.0F);
    TEST_NEAR(alone.length, 26.0F, 0.0F);
    TEST_NEAR(alone.offset, 0.0F, 0.0F);
    // Out of range counts as empty.
    TEST_NEAR(occupiedPill(model, 9, 26.0F).thickness, 0.0F, 0.0F);
  }

  void labels() {
    const std::vector<std::string> map{"I", "", "III"};
    TEST_CHECK(workspaceLabel(1, map) == "I");
    TEST_CHECK(workspaceLabel(2, map) == "2"); // an empty entry falls back to the number
    TEST_CHECK(workspaceLabel(3, map) == "III");
    TEST_CHECK(workspaceLabel(4, map) == "4");
    TEST_CHECK(workspaceLabel(10, {}) == "10");
    TEST_NEAR(workspaceNumberSize("7"), 15.0F, 0.0F);
    TEST_NEAR(workspaceNumberSize("10"), 15.0F, 0.0F);
    TEST_NEAR(workspaceNumberSize("11"), 13.0F, 0.0F);
    TEST_NEAR(workspaceNumberSize("III"), 11.0F, 0.0F);
  }

  void numbersAndIcons() {
    WorkspaceOptions options;
    // Super held always shows numbers.
    TEST_CHECK(showingNumbers(options, true, true));
    TEST_CHECK(!showingNumbers(options, false, false));
    options.alwaysShowNumbers = true;
    // Always-on numbers give way to an icon the cell has, but only while icons are on.
    TEST_CHECK(showingNumbers(options, false, false));
    TEST_CHECK(!showingNumbers(options, false, true));
    options.showAppIcons = false;
    TEST_CHECK(showingNumbers(options, false, true));

    options = WorkspaceOptions{};
    const IconState normal = iconState(options, false, true, 26.0F);
    TEST_CHECK(normal.shown);
    TEST_NEAR(normal.scale, 1.0F, 0.0001F);
    TEST_NEAR(normal.cornerMargin, 4.03F, 0.01F); // (26 - 17.94) / 2: centred
    const IconState held = iconState(options, true, true, 26.0F);
    TEST_CHECK(held.shown);
    TEST_NEAR(held.scale, 0.55F / 0.69F, 0.0001F);
    TEST_NEAR(held.cornerMargin, -4.0F, 0.0F);
    TEST_CHECK(!iconState(options, false, false, 26.0F).shown);
    options.showAppIcons = false;
    TEST_CHECK(!iconState(options, false, true, 26.0F).shown);
    TEST_NEAR(iconState(options, false, true, 26.0F).scale, 0.55F / 0.69F, 0.0001F);
  }

  void activeWindow() {
    CompositorSnapshot snapshot = snapshotWith(
        {1}, {{.workspace = 1, .appId = "biggest", .title = "Biggest title", .width = 500, .height = 400}}, 1
    );
    snapshot.outputs.emplace_back(keyB, OutputState{.activeWorkspace = 6});
    snapshot.activeWindow = ActiveToplevelInfo{.appId = "focused", .title = "Focused title"};
    snapshot.focusedOutput = keyA;

    // The focused output shows the window that has the focus.
    ActiveWindowModel model = buildActiveWindowModel(snapshot, keyA);
    TEST_CHECK(model.appId == "focused" && model.title == "Focused title");
    // Another output shows the biggest window of its own workspace, or the fallbacks.
    model = buildActiveWindowModel(snapshot, keyB);
    TEST_CHECK(!model.appId.has_value() && !model.title.has_value() && model.workspace == 6);

    snapshot.focusedOutput = keyB;
    model = buildActiveWindowModel(snapshot, keyA);
    TEST_CHECK(model.appId == "biggest" && model.title == "Biggest title");

    // Focus on the output but no window: the biggest window again.
    snapshot.focusedOutput = keyA;
    snapshot.activeWindow.reset();
    model = buildActiveWindowModel(snapshot, keyA);
    TEST_CHECK(model.appId == "biggest");

    // A focused window remains visible while its size is unknown.
    snapshot.clients.clear();
    snapshot.activeWindow = ActiveToplevelInfo{.appId = "focused", .title = "Focused title"};
    model = buildActiveWindowModel(snapshot, keyA);
    TEST_CHECK(model.appId == "focused" && model.title == "Focused title");

    // Unknown output.
    TEST_CHECK(buildActiveWindowModel(snapshot, nullptr).workspace == 1);
  }

  void equality() {
    const CompositorSnapshot a = snapshotWith({1, 2}, {{.workspace = 1, .appId = "x"}}, 1);
    CompositorSnapshot b = a;
    TEST_CHECK(a == b);
    b.clients[0].width = 5;
    TEST_CHECK(!(a == b));
    b = a;
    b.outputs[0].second.special = "s";
    TEST_CHECK(!(a == b));
    TEST_CHECK(a.state(keyA) != nullptr && a.state(keyB) == nullptr);
  }

} // namespace

int main() {
  biggestWindow();
  keys();
  options();
  groups();
  occupancy();
  pills();
  labels();
  numbersAndIcons();
  activeWindow();
  equality();
  return 0;
}
