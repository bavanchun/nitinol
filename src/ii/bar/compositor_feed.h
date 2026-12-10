#pragma once

#include "compositors/workspace_backend.h"
#include "core/timer_manager.h"
#include "ii/bar/compositor_model.h"
#include "ii/bar/feed.h"

class CompositorPlatform;

namespace ii::bar {

  // What the bar's workspace and window widgets ask of the compositor: a snapshot of its state, and the three actions
  // Workspaces.qml takes. The Hyprland-backed implementation is PlatformCompositorView.
  class CompositorView {
  public:
    virtual ~CompositorView() = default;

    [[nodiscard]] virtual CompositorSnapshot snapshot() const = 0;
    // Hyprland.dispatch(`hl.dsp.focus({workspace = id})`) for the output the click came from.
    virtual void focusWorkspace(OutputKey output, int id) = 0;
    // `hl.dsp.focus({workspace = "r+1"})` (delta 1) and "r-1" (delta -1).
    virtual void focusRelativeWorkspace(int delta) = 0;
    // `hl.dsp.workspace.toggle_special("special")`.
    virtual void toggleSpecialWorkspace() = 0;
  };

  struct HyprlandDispatch {
    std::string lua;
    std::string legacy;
  };

  [[nodiscard]] HyprlandDispatch relativeWorkspaceDispatch(int delta);
  [[nodiscard]] HyprlandDispatch specialWorkspaceDispatch();

  struct SnapshotOutputInput {
    OutputKey output = nullptr;
    std::vector<Workspace> workspaces;
    std::vector<std::string> overlays;
  };

  [[nodiscard]] CompositorSnapshot mapCompositorSnapshot(
      const std::vector<Workspace>& workspaces, const std::vector<WorkspaceWindowAssignment>& windows,
      std::optional<ActiveToplevelInfo> active, OutputKey focused, const std::vector<SnapshotOutputInput>& outputs
  );

  // The compositor state as the shell's own services report it. HyprlandData.qml polls `hyprctl` on every event; the
  // snapshot reads what the Hyprland backend already keeps.
  class PlatformCompositorView final : public CompositorView {
  public:
    explicit PlatformCompositorView(CompositorPlatform& platform) : m_platform(platform) {}

    [[nodiscard]] CompositorSnapshot snapshot() const override;
    void focusWorkspace(OutputKey output, int id) override;
    void focusRelativeWorkspace(int delta) override;
    void toggleSpecialWorkspace() override;

  private:
    CompositorPlatform& m_platform;
  };

  // Publishes the snapshot to the widgets, but only while some widget listens and only when it changed, so a closed
  // bar does not read the compositor and an unrelated event does not touch a scene.
  class CompositorFeed {
  public:
    // `view` may be null (no compositor); the snapshot then stays empty and actions do nothing.
    explicit CompositorFeed(CompositorView* view) : m_view(view) {}

    // The first subscriber primes the snapshot. Read snapshot() for the value to start from.
    [[nodiscard]] Feed<CompositorSnapshot>::Subscription subscribe(Feed<CompositorSnapshot>::Listener listener);
    [[nodiscard]] const CompositorSnapshot& snapshot() const noexcept { return m_feed.current(); }
    [[nodiscard]] bool hasListeners() const noexcept { return m_feed.listeners() != 0; }

    // The compositor reported a change in its workspaces or windows.
    void refresh();

    [[nodiscard]] CompositorView* view() const noexcept { return m_view; }

  private:
    CompositorView* m_view;
    Feed<CompositorSnapshot> m_feed;
    Timer m_refreshTimer;
  };

} // namespace ii::bar
