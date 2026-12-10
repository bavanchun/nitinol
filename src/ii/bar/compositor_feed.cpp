#include "ii/bar/compositor_feed.h"

#include "compositors/compositor_platform.h"

#include <string>
#include <utility>

namespace ii::bar {

  CompositorSnapshot mapCompositorSnapshot(
      const std::vector<Workspace>& workspaces, const std::vector<WorkspaceWindowAssignment>& windows,
      std::optional<ActiveToplevelInfo> active, OutputKey focused, const std::vector<SnapshotOutputInput>& outputs
  ) {
    CompositorSnapshot snapshot;
    for (const Workspace& workspace : workspaces) {
      if (const auto number = workspaceNumber(workspace.id); number.has_value()) {
        snapshot.workspaceIds.push_back(*number);
      }
    }
    for (const WorkspaceWindowAssignment& window : windows) {
      if (const auto number = workspaceNumber(window.workspaceKey); number.has_value()) {
        snapshot.clients.push_back(
            ClientInfo{
                .workspace = *number,
                .appId = window.appId,
                .title = window.title,
                .width = window.width,
                .height = window.height
            }
        );
      }
    }
    snapshot.activeWindow = std::move(active);
    snapshot.focusedOutput = focused;
    for (const auto& output : outputs) {
      OutputState state;
      for (const Workspace& workspace : output.workspaces) {
        if (workspace.active) {
          if (const auto number = workspaceNumber(workspace.id); number.has_value()) {
            state.activeWorkspace = *number;
            break;
          }
        }
      }
      for (const std::string& key : output.overlays) {
        if (!key.empty()) {
          state.special = specialName(key);
          break;
        }
      }
      snapshot.outputs.emplace_back(output.output, std::move(state));
    }
    return snapshot;
  }

  CompositorSnapshot PlatformCompositorView::snapshot() const {
    std::optional<ActiveToplevelInfo> active;
    if (const auto window = m_platform.activeToplevel(); window.has_value()) {
      active = ActiveToplevelInfo{.appId = window->appId, .title = window->title};
    }
    std::vector<SnapshotOutputInput> outputs;
    for (const WaylandOutput& output : m_platform.outputs()) {
      if (output.done && output.output != nullptr) {
        outputs.push_back(
            {.output = output.output,
             .workspaces = m_platform.workspaces(output.output),
             .overlays = m_platform.openOverlayWorkspaceKeys(output.output)}
        );
      }
    }
    return mapCompositorSnapshot(
        m_platform.workspaces(), m_platform.workspaceWindowAssignments(nullptr), std::move(active),
        m_platform.compositorFocusedOutput(), outputs
    );
  }

  void PlatformCompositorView::focusWorkspace(OutputKey output, int id) {
    // Hyprland ignores the output; the selector and configuration choose the dispatch.
    m_platform.activateWorkspace(const_cast<wl_output*>(static_cast<const wl_output*>(output)), std::to_string(id));
  }

  HyprlandDispatch relativeWorkspaceDispatch(int delta) {
    const char* target = delta < 0 ? "r-1" : "r+1";
    return {
        .lua = std::string("hl.dsp.focus({workspace = \"") + target + "\"})",
        .legacy = std::string("workspace ") + target
    };
  }

  HyprlandDispatch specialWorkspaceDispatch() {
    return {.lua = "hl.dsp.workspace.toggle_special(\"special\")", .legacy = "togglespecialworkspace special"};
  }

  void PlatformCompositorView::focusRelativeWorkspace(int delta) {
    const auto dispatch = relativeWorkspaceDispatch(delta);
    (void)m_platform.dispatchHyprland(dispatch.lua, dispatch.legacy);
  }

  void PlatformCompositorView::toggleSpecialWorkspace() {
    const auto dispatch = specialWorkspaceDispatch();
    (void)m_platform.dispatchHyprland(dispatch.lua, dispatch.legacy);
  }

  Feed<CompositorSnapshot>::Subscription CompositorFeed::subscribe(Feed<CompositorSnapshot>::Listener listener) {
    const bool first = !hasListeners();
    auto subscription = m_feed.subscribe(std::move(listener));
    if (first && m_view != nullptr) {
      CompositorSnapshot snapshot = m_view->snapshot();
      if (snapshot != m_feed.current()) {
        m_feed.publish(std::move(snapshot));
      }
    }
    return subscription;
  }

  void CompositorFeed::refresh() {
    if (m_view == nullptr || !hasListeners()) {
      return;
    }
    if (m_refreshTimer.active()) {
      return;
    }
    m_refreshTimer.start(std::chrono::milliseconds(0), [this] {
      if (m_view == nullptr || !hasListeners()) {
        return;
      }
      CompositorSnapshot snapshot = m_view->snapshot();
      if (snapshot != m_feed.current()) {
        m_feed.publish(std::move(snapshot));
      }
    });
  }

} // namespace ii::bar
