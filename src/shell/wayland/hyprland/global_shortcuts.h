#pragma once

#include "shell/wayland/hyprland/global_shortcut_registry.h"
#include "wayland/wayland_extension.h"

#include <cstdint>
#include <expected>
#include <string_view>

class WaylandConnection;
struct hyprland_global_shortcuts_manager_v1;
struct hyprland_global_shortcut_v1;

// Wrapper around hyprland_global_shortcuts_manager_v1. Shortcuts are declared by name only; Hyprland decides the key
// binding (a `global` dispatcher bind) and reports presses and releases.
//
// Callers must ensure no other running client registers the same app id and name. A compositor can report
// duplicates as fatal Wayland protocol errors, which disconnect the entire client.
//
// registerShortcut() works before the manager is known: the shortcut is remembered and created on the compositor as
// soon as the manager appears, and again if the manager goes away and returns. On compositors without the protocol
// the shortcuts stay inert (logged once).
class GlobalShortcuts final : public WaylandExtension {
public:
  explicit GlobalShortcuts(WaylandConnection& connection);

  void onGlobal(wl_registry* registry, std::uint32_t name, std::string_view interface, std::uint32_t version) override;
  void onGlobalRemove(std::uint32_t name) override;
  void releaseGlobals() override;

  bool available() const noexcept { return m_manager != nullptr; }

  [[nodiscard]] std::expected<void, ShortcutError>
  registerShortcut(ShortcutSpec spec, ShortcutRegistry::Callback callback);
  // Destroys the shortcut on the compositor and forgets it; false when it was not registered.
  bool unregisterShortcut(std::string_view appId, std::string_view name);

  // What is registered. Each entry is the user data handed to its proxy's listener, so tests without a compositor
  // can deliver events through handlePressed/handleReleased.
  [[nodiscard]] const ShortcutRegistry& registry() const noexcept { return m_registry; }

  // Public so the C-callback bridge can dispatch.
  static void handlePressed(
      void* data, hyprland_global_shortcut_v1* shortcut, std::uint32_t secondsHigh, std::uint32_t secondsLow,
      std::uint32_t nanoseconds
  );
  static void handleReleased(
      void* data, hyprland_global_shortcut_v1* shortcut, std::uint32_t secondsHigh, std::uint32_t secondsLow,
      std::uint32_t nanoseconds
  );

private:
  void createProxy(ShortcutRegistry::Entry& entry);
  void destroyProxies();

  ShortcutRegistry m_registry;
  hyprland_global_shortcuts_manager_v1* m_manager = nullptr;
  std::uint32_t m_managerName = 0;
  bool m_loggedUnavailable = false;
};
