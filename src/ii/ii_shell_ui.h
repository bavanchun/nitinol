#pragma once

#include "app/shell_ui.h"
#include "shell/wayland/hyprland/global_shortcut_registry.h"

#include <array>
#include <string_view>

class GlobalShortcuts;

namespace ii {

  // The end-4 "ii" shell UI. It owns no surfaces until its first panel is ported.
  class IiShellUi final : public ShellUi {
  public:
    // The app id and names Hyprland binds in the end-4 configuration; they must match the original shell exactly.
    static constexpr std::string_view kShortcutAppId = "quickshell";

    struct ShortcutBinding {
      std::string_view name;
      std::string_view description;
      void (IiShellUi::*handler)(const ShortcutEvent&);
    };

    static const std::array<ShortcutBinding, 3> kBindings;

    // Registers the shortcuts the ii bar owns. Call after the Wayland connection is up; safe on compositors
    // without the protocol (the shortcuts stay inert).
    void initialize(GlobalShortcuts& shortcuts);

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

    // Bar shortcut hooks. The bar does not exist yet, so these only record the request.
    void onBarToggleShortcut(const ShortcutEvent& event);
    void onBarOpenShortcut(const ShortcutEvent& event);
    void onBarCloseShortcut(const ShortcutEvent& event);

  private:
    GlobalShortcuts* m_shortcuts = nullptr;
  };

} // namespace ii
