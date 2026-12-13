#pragma once

#include "ii/legacy_state.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ii {

  // Panels that still live in the legacy Quickshell process (`ii-legacy`). The bar's buttons ask the
  // proxy to open or close one; the proxy turns the intent into an `ipc call` on qs.
  enum class LegacyPanel { SidebarLeft, SidebarRight, MediaControls, Osk, Search };

  enum class PanelIntent { Open, Close, Toggle };

  // Fixed, code-owned names: the IpcHandler target of the panel in reference/end4 and the state key
  // qs pushes for it.
  std::string_view legacyPanelTarget(LegacyPanel panel) noexcept;
  LegacyKey legacyPanelStateKey(LegacyPanel panel) noexcept;

  // Runs `qs -c <config> ipc call <target> <function>` for the bar.
  //
  // Only the explicit `open` and `close` functions are ever sent, never `toggle`. A toggle intent is
  // resolved here from the open state qs pushed through LegacyState. The first click on the bar
  // while qs has a focus grab is swallowed while dismissing the panel; this does not fix input
  // delivery. Pushed state prevents a second toggle on later clicks or keyboard/IPC calls.
  //
  // Every target (sidebarLeft, sidebarRight, mediaControls, osk, search) exposes both `open` and
  // `close` in reference/end4, so no toggle-only fallback exists. mediaControls needs the
  // mediacontrols-ipc-state legacy patch so its handlers update GlobalStates.mediaControlsOpen like
  // the bar button does; without it the pushed state goes stale after an IPC call.
  //
  // The launcher must not block: the default runs qs detached through an argv array (no shell).
  class LegacyPanelProxy {
  public:
    // Returns false when the process could not be started.
    using Launcher = std::function<bool(const std::vector<std::string>& argv)>;

    // Config name qs runs the legacy panels under (tools/legacy-sync.sh output, `$qsConfig`).
    static constexpr std::string_view kDefaultConfig = "ii-legacy";

    explicit LegacyPanelProxy(
        const LegacyState& state, Launcher launcher = defaultLauncher(),
        std::string config = std::string(kDefaultConfig)
    );

    // The function Open/Close/Toggle resolves to for the current state: "open" or "close".
    std::string_view resolve(LegacyPanel panel, PanelIntent intent) const noexcept;

    // The argv `request` would run, for tests and logging.
    std::vector<std::string> command(LegacyPanel panel, PanelIntent intent) const;

    // Fire and forget. Returns whether the launcher accepted the command.
    bool request(LegacyPanel panel, PanelIntent intent) const;

    // `qs -c <config> ipc call <target> <function>` for an IpcHandler of the legacy shell that is not a panel toggle
    // (the bar's screen snip button calls `region screenshot`). Callers pass names fixed in the code.
    std::vector<std::string> ipcCommand(std::string_view target, std::string_view function) const;
    bool call(std::string_view target, std::string_view function) const;

    // The config name qs runs the legacy shell under; its directory is the legacy Quickshell.shellPath().
    [[nodiscard]] const std::string& config() const noexcept { return m_config; }

    // Same by wire name ("sidebarLeft", "open", ...); nullopt for an unknown name.
    static std::optional<LegacyPanel> parsePanel(std::string_view name) noexcept;
    static std::optional<PanelIntent> parseIntent(std::string_view name) noexcept;

    static Launcher defaultLauncher();

  private:
    const LegacyState& m_state;
    Launcher m_launcher;
    std::string m_config;
  };

} // namespace ii
