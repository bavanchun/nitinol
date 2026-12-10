#include "ii/ii_shell_ui.h"

#include "core/log.h"
#include "shell/wayland/hyprland/global_shortcuts.h"

#include <array>

namespace ii {

  namespace {

    constexpr Logger kLog("ii-shortcuts");

    struct ShortcutBinding {
      std::string_view name;
      std::string_view description;
      void (IiShellUi::*handler)(const ShortcutEvent&);
    };

    constexpr std::array<ShortcutBinding, 4> kBindings{{
        {"barToggle", "Toggles bar on press", &IiShellUi::onBarToggleShortcut},
        {"barOpen", "Opens bar on press", &IiShellUi::onBarOpenShortcut},
        {"barClose", "Closes bar on press", &IiShellUi::onBarCloseShortcut},
        {"workspaceNumber", "Hold to show workspace numbers, release to show icons",
         &IiShellUi::onWorkspaceNumberShortcut},
    }};

  } // namespace

  void IiShellUi::initialize(GlobalShortcuts& shortcuts) {
    m_shortcuts = &shortcuts;
    for (const auto& binding : kBindings) {
      // Errors are logged by GlobalShortcuts; a missing shortcut must not stop the shell.
      (void)shortcuts.registerShortcut(
          ShortcutSpec{
              .appId = std::string(kShortcutAppId),
              .name = std::string(binding.name),
              .description = std::string(binding.description),
          },
          [this, handler = binding.handler](const ShortcutEvent& event) { (this->*handler)(event); }
      );
    }
  }

  void IiShellUi::onBarToggleShortcut(const ShortcutEvent& event) {
    if (event.action == ShortcutAction::Pressed) {
      kLog.debug("barToggle pressed; the bar is not ported yet");
    }
  }

  void IiShellUi::onBarOpenShortcut(const ShortcutEvent& event) {
    if (event.action == ShortcutAction::Pressed) {
      kLog.debug("barOpen pressed; the bar is not ported yet");
    }
  }

  void IiShellUi::onBarCloseShortcut(const ShortcutEvent& event) {
    if (event.action == ShortcutAction::Pressed) {
      kLog.debug("barClose pressed; the bar is not ported yet");
    }
  }

  void IiShellUi::onWorkspaceNumberShortcut(const ShortcutEvent& event) {
    kLog.debug(
        "workspaceNumber {}; the bar is not ported yet", event.action == ShortcutAction::Pressed ? "down" : "up"
    );
  }

  void IiShellUi::registerIpc(IpcService& /*ipc*/) {}

  void IiShellUi::shutdown() {
    if (m_shortcuts == nullptr) {
      return;
    }
    for (const auto& binding : kBindings) {
      m_shortcuts->unregisterShortcut(kShortcutAppId, binding.name);
    }
    m_shortcuts = nullptr;
  }

  void IiShellUi::onOutputsChanged() {}

  void IiShellUi::onTopicChanged(ShellTopic /*topic*/) {}

  void IiShellUi::onAppearanceChanged() {}

  void IiShellUi::requestLayout() {}

  void IiShellUi::requestRedraw() {}

  void IiShellUi::onSecondTick() {}

  bool IiShellUi::wantsSecondTicks() const { return false; }

  bool IiShellUi::onPointerEvent(const PointerEvent& /*event*/) { return false; }

  bool IiShellUi::isVisible() const { return false; }

  LayerShellLayer IiShellUi::highestLayerForOutput(wl_output* /*output*/) const noexcept {
    return LayerShellLayer::Top;
  }

  std::vector<wl_surface*> IiShellUi::idleInhibitAnchorSurfaces() const { return {}; }

} // namespace ii
