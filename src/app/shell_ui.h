#pragma once

#include "shell/wayland/layer_surface.h"

#include <cstdint>
#include <initializer_list>
#include <vector>

class IpcService;
struct PointerEvent;
struct wl_output;
struct wl_surface;

// The data a shell UI shows. Application reports which topic changed; each UI
// decides which of its widgets that affects.
enum class ShellTopic : std::uint8_t {
  Audio,
  Bluetooth,
  Brightness,
  Clipboard,
  CornerRadius,
  IdleInhibit,
  KeyboardLayout,
  Location,
  LockKeys,
  Modem,
  Mpris,
  Network,
  NightLight,
  Notifications,
  Power,
  PowerProfile,
  Privacy,
  SystemMonitor,
  Theme,
  Toplevels,
  Tray,
  Weather,
  WorkspaceAlerts,
  Workspaces,
};

// What Application needs from a shell UI that owns the always-on chrome (the
// bar today). Initialization stays on each implementation, because each one
// consumes different services.
class ShellUi {
public:
  virtual ~ShellUi() = default;

  virtual void registerIpc(IpcService& ipc) = 0;
  // Destroys every surface before the Wayland connection goes away.
  virtual void shutdown() = 0;

  virtual void onOutputsChanged() = 0;
  virtual void onTopicChanged(ShellTopic topic) = 0;
  // Font family, text scale or icon theme changed: widgets must be rebuilt.
  virtual void onAppearanceChanged() = 0;
  virtual void requestLayout() = 0;
  virtual void requestRedraw() = 0;
  virtual void onSecondTick() = 0;
  [[nodiscard]] virtual bool wantsSecondTicks() const = 0;
  // True when the event was consumed.
  virtual bool onPointerEvent(const PointerEvent& event) = 0;

  [[nodiscard]] virtual bool isVisible() const = 0;
  // Highest resting layer of this UI's chrome on the output; Top when it has none.
  [[nodiscard]] virtual LayerShellLayer highestLayerForOutput(wl_output* output) const noexcept = 0;
  // Surfaces an idle inhibitor may attach to.
  [[nodiscard]] virtual std::vector<wl_surface*> idleInhibitAnchorSurfaces() const = 0;
};

// Forwards every call to each member in order. Queries combine the answers:
// any visible UI makes the group visible, the highest layer wins, and anchor
// surfaces are concatenated. A pointer event stops at the first UI that takes it.
class ShellUiGroup final : public ShellUi {
public:
  ShellUiGroup(std::initializer_list<ShellUi*> members);
  ShellUiGroup(const ShellUiGroup&) = delete;
  ShellUiGroup& operator=(const ShellUiGroup&) = delete;

  void registerIpc(IpcService& ipc) override;
  void shutdown() override;
  void onOutputsChanged() override;
  void onTopicChanged(ShellTopic topic) override;
  void onAppearanceChanged() override;
  void requestLayout() override;
  void requestRedraw() override;
  void onSecondTick() override;
  [[nodiscard]] bool wantsSecondTicks() const override;
  bool onPointerEvent(const PointerEvent& event) override;
  [[nodiscard]] bool isVisible() const override;
  [[nodiscard]] LayerShellLayer highestLayerForOutput(wl_output* output) const noexcept override;
  [[nodiscard]] std::vector<wl_surface*> idleInhibitAnchorSurfaces() const override;

private:
  std::vector<ShellUi*> m_members;
};
