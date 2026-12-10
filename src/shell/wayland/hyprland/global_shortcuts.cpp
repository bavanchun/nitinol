#include "shell/wayland/hyprland/global_shortcuts.h"

#include "core/log.h"
#include "hyprland-global-shortcuts-v1-client-protocol.h"

#include <algorithm>
#include <utility>

namespace {

  constexpr Logger kLog("global-shortcuts");
  constexpr std::uint32_t kManagerVersion = 1;

  const hyprland_global_shortcut_v1_listener kShortcutListener = {
      .pressed = &GlobalShortcuts::handlePressed,
      .released = &GlobalShortcuts::handleReleased,
  };

} // namespace

GlobalShortcuts::GlobalShortcuts(WaylandConnection& /*connection*/) {}

void GlobalShortcuts::onGlobal(
    wl_registry* registry, std::uint32_t name, std::string_view interface, std::uint32_t version
) {
  if (interface != hyprland_global_shortcuts_manager_v1_interface.name || m_manager != nullptr) {
    return;
  }
  m_manager = static_cast<hyprland_global_shortcuts_manager_v1*>(wl_registry_bind(
      registry, name, &hyprland_global_shortcuts_manager_v1_interface, std::min(version, kManagerVersion)
  ));
  m_managerName = name;
  for (const auto& entry : m_registry.entries()) {
    createProxy(*entry);
  }
}

void GlobalShortcuts::onGlobalRemove(std::uint32_t name) {
  if (m_manager == nullptr || name != m_managerName) {
    return;
  }
  destroyProxies();
  hyprland_global_shortcuts_manager_v1_destroy(m_manager);
  m_manager = nullptr;
  m_managerName = 0;
  kLog.info("global shortcuts manager went away; shortcuts will re-register if it returns");
}

void GlobalShortcuts::releaseGlobals() {
  destroyProxies();
  if (m_manager != nullptr) {
    hyprland_global_shortcuts_manager_v1_destroy(m_manager);
    m_manager = nullptr;
    m_managerName = 0;
  }
}

std::expected<void, ShortcutError>
GlobalShortcuts::registerShortcut(ShortcutSpec spec, ShortcutRegistry::Callback callback) {
  auto added = m_registry.add(std::move(spec), std::move(callback));
  if (!added) {
    kLog.warn("cannot register shortcut: {}", shortcutErrorMessage(added.error()));
    return std::unexpected(added.error());
  }
  if (m_manager != nullptr) {
    createProxy(**added);
  } else if (!std::exchange(m_loggedUnavailable, true)) {
    kLog.info("compositor does not offer hyprland-global-shortcuts-v1; global shortcuts are inactive");
  }
  return {};
}

bool GlobalShortcuts::unregisterShortcut(std::string_view appId, std::string_view name) {
  hyprland_global_shortcut_v1* proxy = nullptr;
  if (!m_registry.remove(appId, name, &proxy)) {
    return false;
  }
  if (proxy != nullptr) {
    hyprland_global_shortcut_v1_destroy(proxy);
  }
  return true;
}

void GlobalShortcuts::createProxy(ShortcutRegistry::Entry& entry) {
  const auto& spec = entry.spec;
  auto* proxy = hyprland_global_shortcuts_manager_v1_register_shortcut(
      m_manager, spec.name.c_str(), spec.appId.c_str(), spec.description.c_str(), spec.triggerDescription.c_str()
  );
  if (proxy == nullptr) {
    kLog.warn("register_shortcut failed for {}:{}", spec.appId, spec.name);
    return;
  }
  entry.proxy = proxy;
  hyprland_global_shortcut_v1_add_listener(proxy, &kShortcutListener, &entry);
}

void GlobalShortcuts::destroyProxies() {
  for (const auto& entry : m_registry.entries()) {
    if (entry->proxy != nullptr) {
      hyprland_global_shortcut_v1_destroy(entry->proxy);
      entry->proxy = nullptr;
    }
  }
}

void GlobalShortcuts::handlePressed(
    void* data, hyprland_global_shortcut_v1* /*shortcut*/, std::uint32_t secondsHigh, std::uint32_t secondsLow,
    std::uint32_t nanoseconds
) {
  if (const auto* entry = static_cast<const ShortcutRegistry::Entry*>(data); entry != nullptr) {
    ShortcutRegistry::dispatch(
        *entry, makeShortcutEvent(ShortcutAction::Pressed, secondsHigh, secondsLow, nanoseconds)
    );
  }
}

void GlobalShortcuts::handleReleased(
    void* data, hyprland_global_shortcut_v1* /*shortcut*/, std::uint32_t secondsHigh, std::uint32_t secondsLow,
    std::uint32_t nanoseconds
) {
  if (const auto* entry = static_cast<const ShortcutRegistry::Entry*>(data); entry != nullptr) {
    ShortcutRegistry::dispatch(
        *entry, makeShortcutEvent(ShortcutAction::Released, secondsHigh, secondsLow, nanoseconds)
    );
  }
}
