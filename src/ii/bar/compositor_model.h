#pragma once

#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ii::bar {

  // What the workspace and window widgets read from the compositor (Hyprland.*, HyprlandData.* and
  // ToplevelManager in the QML), as plain values so the widgets and their tests do not need a compositor.

  // An output is identified by its wl_output pointer; the models never dereference it.
  using OutputKey = const void*;

  // One entry of `hyprctl clients`: the window's class, title and size on a numbered workspace.
  struct ClientInfo {
    int workspace = 0;
    std::string appId;
    std::string title;
    int width = 0;
    int height = 0;
    bool operator==(const ClientInfo&) const = default;
  };

  // ToplevelManager.activeToplevel: the window that has the focus, on whichever output.
  struct ActiveToplevelInfo {
    std::string appId;
    std::string title;
    bool operator==(const ActiveToplevelInfo&) const = default;
  };

  // What one output shows: its active workspace and the special workspace covering it ("" for none, else the name
  // without its "special:" prefix).
  struct OutputState {
    int activeWorkspace = 1;
    std::string special;
    bool operator==(const OutputState&) const = default;
  };

  struct CompositorSnapshot {
    // Hyprland.workspaces: the numbered workspaces that exist, which a workspace is once it holds a window or is
    // shown on an output.
    std::vector<int> workspaceIds;
    std::vector<ClientInfo> clients;
    std::optional<ActiveToplevelInfo> activeWindow;
    // The output with the keyboard focus (HyprlandData.activeWorkspace.monitor).
    OutputKey focusedOutput = nullptr;
    std::vector<std::pair<OutputKey, OutputState>> outputs;

    [[nodiscard]] const OutputState* state(OutputKey output) const;
    bool operator==(const CompositorSnapshot&) const = default;
  };

  // HyprlandData.biggestWindowForWorkspace: the window of the workspace with the largest area. A window with no area
  // (size unknown) never wins; the first of equals does.
  [[nodiscard]] const ClientInfo* biggestClient(const std::vector<ClientInfo>& clients, int workspace);

  // `id` of a workspace key the compositor reports ("3"), or nullopt for a named or special workspace.
  [[nodiscard]] std::optional<int> workspaceNumber(std::string_view key);
  // The name of a special workspace key ("special:scratch" gives "scratch").
  [[nodiscard]] std::string specialName(std::string_view key);

  // The `bar.workspaces` keys.
  struct WorkspaceOptions {
    int shown = 10;
    bool showAppIcons = true;
    bool alwaysShowNumbers = false;
    bool monochromeIcons = true;
    bool useNerdFont = false;
    std::vector<std::string> numberMap{"1", "2"};

    [[nodiscard]] static WorkspaceOptions fromJson(const nlohmann::json& root);
    bool operator==(const WorkspaceOptions&) const = default;
  };

  // One shown workspace.
  struct WorkspaceCell {
    int id = 0;
    // The workspace exists and is not the active, empty one (WorkspaceModel.qml's "fake" workspace).
    bool occupied = false;
    // biggestWindow is set; `appId` is its class.
    bool hasWindow = false;
    std::string appId;
    bool operator==(const WorkspaceCell&) const = default;
  };

  // WorkspaceModel.qml for one output.
  struct WorkspaceModel {
    int activeWorkspace = 1;
    int shown = 10;
    // Index of the active workspace in its group of `shown`.
    int activeIndex = 0;
    std::vector<WorkspaceCell> cells;
    std::string special;

    [[nodiscard]] bool specialActive() const noexcept { return !special.empty(); }
    [[nodiscard]] int workspaceIdAt(int index) const;
    bool operator==(const WorkspaceModel&) const = default;
  };

  // `shown` is clamped to at least 1. An output the snapshot does not know shows workspace 1 and nothing else.
  [[nodiscard]] WorkspaceModel buildWorkspaceModel(const CompositorSnapshot& snapshot, OutputKey output, int shown);

  // Workspaces.qml's occupied-indicator pill for a cell, in cell widths: the thickness across the bar, the length
  // along it and the offset of its start from the cell's start. An empty cell collapses to a point at its centre; an
  // occupied one reaches half a cell into an occupied neighbour, so runs merge.
  struct PillTarget {
    float thickness = 0.0F;
    float length = 0.0F;
    float offset = 0.0F;
    bool operator==(const PillTarget&) const = default;
  };
  [[nodiscard]] PillTarget occupiedPill(const WorkspaceModel& model, int index, float cellSize);

  // The text of the number a cell shows: numberMap[id - 1] when it has one, else the id.
  [[nodiscard]] std::string workspaceLabel(int id, const std::vector<std::string>& numberMap);
  // Appearance.font.pixelSize.small, 2 px less for each character past the first (not for "10").
  [[nodiscard]] float workspaceNumberSize(const std::string& label);

  // NumberWorkspaceItem.showingNumbers (the screen is never locked while the bar exists).
  [[nodiscard]] bool showingNumbers(const WorkspaceOptions& options, bool superHeld, bool hasWindow);

  // The app icon of a cell (Workspaces.qml's AppIcon and its Colorizer): drawn while the option is on and the
  // workspace has a window; centred in the cell, or shrunk into the cell's corner while super is held.
  struct IconState {
    bool shown = false;
    float scale = 1.0F;
    // How far the icon sits from the cell's bottom-right corner; negative pushes it past the corner.
    float cornerMargin = 0.0F;
    bool operator==(const IconState&) const = default;
  };
  [[nodiscard]] IconState iconState(const WorkspaceOptions& options, bool superHeld, bool hasWindow, float cellSize);

  // ActiveWindow.qml's two lines for an output.
  struct ActiveWindowModel {
    // Unset where the QML falls back to "Desktop" / "Workspace N".
    std::optional<std::string> appId;
    std::optional<std::string> title;
    int workspace = 1;
    bool operator==(const ActiveWindowModel&) const = default;
  };
  [[nodiscard]] ActiveWindowModel buildActiveWindowModel(const CompositorSnapshot& snapshot, OutputKey output);

} // namespace ii::bar
