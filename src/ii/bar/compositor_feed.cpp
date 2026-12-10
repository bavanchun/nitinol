#include "ii/bar/compositor_feed.h"

#include "compositors/compositor_platform.h"

#include <string>
#include <utility>

namespace ii::bar {

  CompositorSnapshot PlatformCompositorView::snapshot() const {
    CompositorSnapshot snapshot;

    for (const Workspace& workspace : m_platform.workspaces()) {
      if (const auto number = workspaceNumber(workspace.id); number.has_value()) {
        snapshot.workspaceIds.push_back(*number);
      }
    }

    for (const WorkspaceWindowAssignment& window : m_platform.workspaceWindowAssignments(nullptr)) {
      const auto number = workspaceNumber(window.workspaceKey);
      if (!number.has_value()) {
        continue;
      }
      snapshot.clients.push_back(
          ClientInfo{
              .workspace = *number,
              .appId = window.appId,
              .title = window.title,
              .width = window.width,
              .height = window.height,
          }
      );
    }

    if (const auto active = m_platform.activeToplevel(); active.has_value()) {
      snapshot.activeWindow = ActiveToplevelInfo{.appId = active->appId, .title = active->title};
    }
    snapshot.focusedOutput = m_platform.focusedInteractiveOutput();

    for (const WaylandOutput& output : m_platform.outputs()) {
      if (!output.done || output.output == nullptr) {
        continue;
      }
      OutputState state;
      for (const Workspace& workspace : m_platform.workspaces(output.output)) {
        if (!workspace.active) {
          continue;
        }
        if (const auto number = workspaceNumber(workspace.id); number.has_value()) {
          state.activeWorkspace = *number;
          break;
        }
      }
      for (const std::string& key : m_platform.openOverlayWorkspaceKeys(output.output)) {
        if (!key.empty()) {
          state.special = specialName(key);
          break;
        }
      }
      snapshot.outputs.emplace_back(output.output, std::move(state));
    }
    return snapshot;
  }

  void PlatformCompositorView::focusWorkspace(OutputKey output, int id) {
    // The backend names the workspace by its selector and uses the Lua dispatcher when the configuration is Lua.
    m_platform.activateWorkspace(const_cast<wl_output*>(static_cast<const wl_output*>(output)), std::to_string(id));
  }

  void PlatformCompositorView::focusRelativeWorkspace(int delta) {
    const char* target = delta < 0 ? "r-1" : "r+1";
    const std::string lua = std::string("hl.dsp.focus({workspace = \"") + target + "\"})";
    (void)m_platform.dispatchHyprland(lua, std::string("workspace ") + target);
  }

  void PlatformCompositorView::toggleSpecialWorkspace() {
    (void)m_platform.dispatchHyprland("hl.dsp.workspace.toggle_special(\"special\")", "togglespecialworkspace special");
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
    CompositorSnapshot snapshot = m_view->snapshot();
    if (snapshot != m_feed.current()) {
      m_feed.publish(std::move(snapshot));
    }
  }

} // namespace ii::bar
