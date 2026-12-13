#include "ii/legacy_panel_proxy.h"

#include "core/log.h"
#include "system/process.h"

#include <utility>

namespace ii {

  namespace {
    constexpr Logger kLog("ii-legacy");
  } // namespace

  std::string_view legacyPanelTarget(LegacyPanel panel) noexcept {
    switch (panel) {
    case LegacyPanel::SidebarLeft:
      return "sidebarLeft";
    case LegacyPanel::SidebarRight:
      return "sidebarRight";
    case LegacyPanel::MediaControls:
      return "mediaControls";
    case LegacyPanel::Osk:
      return "osk";
    case LegacyPanel::Search:
      return "search";
    }
    return {};
  }

  LegacyKey legacyPanelStateKey(LegacyPanel panel) noexcept {
    switch (panel) {
    case LegacyPanel::SidebarLeft:
      return LegacyKey::SidebarLeftOpen;
    case LegacyPanel::SidebarRight:
      return LegacyKey::SidebarRightOpen;
    case LegacyPanel::MediaControls:
      return LegacyKey::MediaControlsOpen;
    case LegacyPanel::Osk:
      return LegacyKey::OskOpen;
    case LegacyPanel::Search:
      return LegacyKey::OverviewOpen;
    }
    return LegacyKey::Count;
  }

  LegacyPanelProxy::LegacyPanelProxy(const LegacyState& state, Launcher launcher, std::string config)
      : m_state(state), m_launcher(std::move(launcher)), m_config(std::move(config)) {}

  std::string_view LegacyPanelProxy::resolve(LegacyPanel panel, PanelIntent intent) const noexcept {
    switch (intent) {
    case PanelIntent::Open:
      return "open";
    case PanelIntent::Close:
      return "close";
    case PanelIntent::Toggle:
      return m_state.flag(legacyPanelStateKey(panel)) ? "close" : "open";
    }
    return "open";
  }

  std::vector<std::string> LegacyPanelProxy::command(LegacyPanel panel, PanelIntent intent) const {
    return ipcCommand(legacyPanelTarget(panel), resolve(panel, intent));
  }

  bool LegacyPanelProxy::request(LegacyPanel panel, PanelIntent intent) const {
    return call(legacyPanelTarget(panel), resolve(panel, intent));
  }

  std::vector<std::string> LegacyPanelProxy::ipcCommand(std::string_view target, std::string_view function) const {
    return {"qs", "-c", m_config, "ipc", "call", std::string(target), std::string(function)};
  }

  bool LegacyPanelProxy::call(std::string_view target, std::string_view function) const {
    if (!m_launcher) {
      return false;
    }
    const bool started = m_launcher(ipcCommand(target, function));
    if (!started) {
      kLog.warn("could not start `qs ipc call {} {}`", target, function);
    }
    return started;
  }

  std::optional<LegacyPanel> LegacyPanelProxy::parsePanel(std::string_view name) noexcept {
    for (const auto panel :
         {LegacyPanel::SidebarLeft, LegacyPanel::SidebarRight, LegacyPanel::MediaControls, LegacyPanel::Osk,
          LegacyPanel::Search}) {
      if (legacyPanelTarget(panel) == name) {
        return panel;
      }
    }
    return std::nullopt;
  }

  std::optional<PanelIntent> LegacyPanelProxy::parseIntent(std::string_view name) noexcept {
    if (name == "open") {
      return PanelIntent::Open;
    }
    if (name == "close") {
      return PanelIntent::Close;
    }
    if (name == "toggle") {
      return PanelIntent::Toggle;
    }
    return std::nullopt;
  }

  LegacyPanelProxy::Launcher LegacyPanelProxy::defaultLauncher() {
    return [](const std::vector<std::string>& argv) {
      process::RunOptions options;
      options.timeout = std::chrono::seconds(2);
      options.maxOutputBytes = 0;
      process::RunCallbacks callbacks;
      callbacks.onExit = [](process::RunResult) {};
      return process::runAsync(argv, std::move(callbacks), options);
    };
  }

} // namespace ii
