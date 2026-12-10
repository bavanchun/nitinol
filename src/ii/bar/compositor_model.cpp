#include "ii/bar/compositor_model.h"

#include "ii/bar/json_read.h"
#include "ii/kit/tokens.h"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace ii::bar {

  namespace {

    // Workspaces.qml sizes, in cell widths.
    constexpr float kIconSizeRatio = 0.69F;
    constexpr float kIconSizeShrunkRatio = 0.55F;
    constexpr float kIconShrunkMargin = -4.0F;

    constexpr int kMaxShown = 100;

    std::size_t codePoints(const std::string& text) {
      return static_cast<std::size_t>(std::ranges::count_if(text, [](unsigned char c) {
        return (c & 0xC0U) != 0x80U;
      }));
    }

  } // namespace

  const OutputState* CompositorSnapshot::state(OutputKey output) const {
    for (const auto& entry : outputs) {
      if (entry.first == output) {
        return &entry.second;
      }
    }
    return nullptr;
  }

  const ClientInfo* biggestClient(const std::vector<ClientInfo>& clients, int workspace) {
    const ClientInfo* best = nullptr;
    long long bestArea = 0;
    for (const auto& client : clients) {
      if (client.workspace != workspace) {
        continue;
      }
      const long long area = static_cast<long long>(client.width) * static_cast<long long>(client.height);
      if (area > bestArea) {
        best = &client;
        bestArea = area;
      }
    }
    return best;
  }

  std::optional<int> workspaceNumber(std::string_view key) {
    int value = 0;
    const auto [end, error] = std::from_chars(key.data(), key.data() + key.size(), value);
    if (key.empty() || error != std::errc{} || end != key.data() + key.size()) {
      return std::nullopt;
    }
    return value;
  }

  std::string specialName(std::string_view key) {
    constexpr std::string_view kPrefix = "special:";
    if (key.starts_with(kPrefix)) {
      key.remove_prefix(kPrefix.size());
    }
    return std::string(key);
  }

  WorkspaceOptions WorkspaceOptions::fromJson(const nlohmann::json& root) {
    WorkspaceOptions options;
    options.shown = json_read::readInt(root, "/bar/workspaces/shown", options.shown, 1, kMaxShown);
    options.showAppIcons = json_read::readBool(root, "/bar/workspaces/showAppIcons", options.showAppIcons);
    options.alwaysShowNumbers =
        json_read::readBool(root, "/bar/workspaces/alwaysShowNumbers", options.alwaysShowNumbers);
    options.monochromeIcons = json_read::readBool(root, "/bar/workspaces/monochromeIcons", options.monochromeIcons);
    options.useNerdFont = json_read::readBool(root, "/bar/workspaces/useNerdFont", options.useNerdFont);
    if (json_read::find(root, "/bar/workspaces/numberMap") != nullptr) {
      options.numberMap = json_read::readStrings(root, "/bar/workspaces/numberMap");
    }
    return options;
  }

  int WorkspaceModel::workspaceIdAt(int index) const {
    const int group = (activeWorkspace - 1) / std::max(shown, 1);
    return group * shown + index + 1;
  }

  WorkspaceModel buildWorkspaceModel(const CompositorSnapshot& snapshot, OutputKey output, int shown) {
    WorkspaceModel model;
    model.shown = std::max(shown, 1);
    if (const OutputState* state = snapshot.state(output); state != nullptr) {
      model.activeWorkspace = std::max(state->activeWorkspace, 1);
      model.special = state->special;
    }
    model.activeIndex = (model.activeWorkspace - 1) % model.shown;

    // The active workspace counts as occupied only while a window has the focus; an empty one is "fake".
    const int fake = snapshot.activeWindow.has_value() ? -9999 : model.activeWorkspace;

    model.cells.reserve(static_cast<std::size_t>(model.shown));
    for (int index = 0; index < model.shown; ++index) {
      WorkspaceCell cell;
      cell.id = model.workspaceIdAt(index);
      const bool exists = std::ranges::find(snapshot.workspaceIds, cell.id) != snapshot.workspaceIds.end();
      cell.occupied = exists && cell.id != fake;
      if (const ClientInfo* biggest = biggestClient(snapshot.clients, cell.id); biggest != nullptr) {
        cell.hasWindow = true;
        cell.appId = biggest->appId;
      }
      model.cells.push_back(std::move(cell));
    }
    return model;
  }

  PillTarget occupiedPill(const WorkspaceModel& model, int index, float cellSize) {
    const auto occupiedAt = [&model](int at) {
      return at >= 0 && at < static_cast<int>(model.cells.size()) && model.cells[static_cast<std::size_t>(at)].occupied;
    };
    const bool current = occupiedAt(index);
    const bool previous = occupiedAt(index - 1);
    const bool next = occupiedAt(index + 1);
    PillTarget pill;
    if (current) {
      pill.thickness = cellSize;
      pill.length = cellSize * (1.0F + (previous ? 0.5F : 0.0F) + (next ? 0.5F : 0.0F));
      pill.offset = previous ? -0.5F * cellSize : 0.0F;
    } else {
      pill.offset = 0.5F * cellSize;
    }
    return pill;
  }

  std::string workspaceLabel(int id, const std::vector<std::string>& numberMap) {
    if (id >= 1
        && static_cast<std::size_t>(id) <= numberMap.size()
        && !numberMap[static_cast<std::size_t>(id - 1)].empty()) {
      return numberMap[static_cast<std::size_t>(id - 1)];
    }
    return std::to_string(id);
  }

  float workspaceNumberSize(const std::string& label) {
    const auto length = static_cast<float>(codePoints(label));
    const float shrink = label == "10" ? 0.0F : (length - 1.0F) * 2.0F;
    return static_cast<float>(tokens::font_px::small) - std::max(shrink, 0.0F);
  }

  bool showingNumbers(const WorkspaceOptions& options, bool superHeld, bool hasWindow) {
    if (superHeld) {
      return true;
    }
    return options.alwaysShowNumbers && (!options.showAppIcons || !hasWindow);
  }

  IconState iconState(const WorkspaceOptions& options, bool superHeld, bool hasWindow, float cellSize) {
    IconState state;
    state.shown = options.showAppIcons && hasWindow;
    const float full = cellSize * kIconSizeRatio;
    const bool normal = !superHeld && options.showAppIcons;
    state.scale = (normal ? full : cellSize * kIconSizeShrunkRatio) / full;
    state.cornerMargin = (normal && hasWindow) ? (cellSize - full) / 2.0F : kIconShrunkMargin;
    return state;
  }

  ActiveWindowModel buildActiveWindowModel(const CompositorSnapshot& snapshot, OutputKey output) {
    ActiveWindowModel model;
    const OutputState* state = snapshot.state(output);
    model.workspace = state != nullptr ? std::max(state->activeWorkspace, 1) : 1;
    const ClientInfo* biggest = state != nullptr ? biggestClient(snapshot.clients, state->activeWorkspace) : nullptr;
    const bool focusing = output != nullptr && snapshot.focusedOutput == output;
    if (focusing && snapshot.activeWindow.has_value() && biggest != nullptr) {
      model.appId = snapshot.activeWindow->appId;
      model.title = snapshot.activeWindow->title;
    } else if (biggest != nullptr) {
      model.appId = biggest->appId;
      model.title = biggest->title;
    }
    return model;
  }

} // namespace ii::bar
