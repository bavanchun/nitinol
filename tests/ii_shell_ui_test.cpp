// IiShellUi: the bar's global shortcuts, the `bar` relay, the pushed lock and super state, and the overview toggle.
// No compositor runs here: shortcut events are delivered through the protocol listener entry points, and the bar
// state is read back from the UI (the surfaces themselves need outputs).
#include "config/config_service.h"
#include "ii/ii_shell_ui.h"
#include "ii/legacy_panel_proxy.h"
#include "ii/legacy_state.h"
#include "shell/wayland/hyprland/global_shortcuts.h"
#include "tests/test_check.h"
#include "wayland/wayland_connection.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

namespace {

  namespace fs = std::filesystem;

  // A private config home whose nitinol config.toml sets `[ii.bar] enabled`.
  class NitinolConfigHome {
  public:
    explicit NitinolConfigHome(bool barEnabled)
        : m_dir(fs::temp_directory_path() / ("nitinol-ii-shell-ui-" + std::to_string(::getpid()))) {
      fs::create_directories(m_dir / "nitinol");
      for (const char* name :
           {"NITINOL_CONFIG_HOME", "NITINOL_STATE_HOME", "NITINOL_DATA_HOME", "XDG_CONFIG_DIRS", "XDG_CONFIG_HOME"}) {
        ::setenv(name, m_dir.c_str(), 1);
      }
      setBarEnabled(barEnabled);
    }

    ~NitinolConfigHome() {
      for (const char* name :
           {"NITINOL_CONFIG_HOME", "NITINOL_STATE_HOME", "NITINOL_DATA_HOME", "XDG_CONFIG_DIRS", "XDG_CONFIG_HOME"}) {
        ::unsetenv(name);
      }
      std::error_code ignored;
      fs::remove_all(m_dir, ignored);
    }

    NitinolConfigHome(const NitinolConfigHome&) = delete;
    NitinolConfigHome& operator=(const NitinolConfigHome&) = delete;

    void setBarEnabled(bool enabled) const {
      std::ofstream out(m_dir / "nitinol/config.toml");
      out << "[ii.bar]\nenabled = " << (enabled ? "true" : "false") << "\n";
    }

  private:
    fs::path m_dir;
  };

  ShortcutRegistry::Entry* findShortcut(const GlobalShortcuts& shortcuts, std::string_view name) {
    return shortcuts.registry().find(ii::IiShellUi::kShortcutAppId, name);
  }

  void press(ShortcutRegistry::Entry* entry) { GlobalShortcuts::handlePressed(entry, nullptr, 0, 0, 0); }

  void release(ShortcutRegistry::Entry* entry) { GlobalShortcuts::handleReleased(entry, nullptr, 0, 0, 0); }

  void shortcutsRegisterUnderQuickshellAndActOncePerPress() {
    const NitinolConfigHome home(true);
    ConfigService config;
    WaylandConnection wayland;
    GlobalShortcuts shortcuts(wayland);
    ii::IiShellUi ui;
    ui.initialize({.shortcuts = &shortcuts, .config = &config});
    TEST_CHECK(ui.barEnabled());

    // Exactly the bar's three names, under end-4's app id; workspaceNumber stays with qs so a SUPER press is not
    // delivered to both processes.
    std::vector<std::string> names;
    for (const auto& entry : shortcuts.registry().entries()) {
      TEST_CHECK(entry->spec.appId == "quickshell");
      TEST_CHECK(entry->callback != nullptr);
      names.push_back(entry->spec.name);
    }
    TEST_CHECK((names == std::vector<std::string>{"barToggle", "barOpen", "barClose"}));
    TEST_CHECK(findShortcut(shortcuts, "workspaceNumber") == nullptr);

    auto* toggle = findShortcut(shortcuts, "barToggle");
    auto* open = findShortcut(shortcuts, "barOpen");
    auto* close = findShortcut(shortcuts, "barClose");
    TEST_CHECK(toggle != nullptr && open != nullptr && close != nullptr);

    TEST_CHECK(ui.barOpen());
    press(toggle);
    TEST_CHECK(!ui.barOpen());
    // The key coming back up must not toggle a second time.
    release(toggle);
    TEST_CHECK(!ui.barOpen());
    press(toggle);
    TEST_CHECK(ui.barOpen());
    release(toggle);

    press(close);
    TEST_CHECK(!ui.barOpen());
    release(close);
    press(close);
    TEST_CHECK(!ui.barOpen());
    press(open);
    TEST_CHECK(ui.barOpen());
    release(open);
    TEST_CHECK(ui.barOpen());

    ui.shutdown();
    TEST_CHECK(shortcuts.registry().entries().empty());
  }

  void barRelayFollowsTheEnabledSwitch() {
    const NitinolConfigHome home(true);
    ConfigService config;
    ii::LegacyState state;
    ii::IiShellUi ui;
    ui.initialize({.config = &config, .legacyState = &state});

    TEST_CHECK(state.requestBarAction(ii::LegacyBarAction::Toggle));
    TEST_CHECK(!ui.barOpen());
    TEST_CHECK(state.requestBarAction(ii::LegacyBarAction::Toggle));
    TEST_CHECK(ui.barOpen());
    TEST_CHECK(state.requestBarAction(ii::LegacyBarAction::Close));
    TEST_CHECK(!ui.barOpen());
    TEST_CHECK(state.requestBarAction(ii::LegacyBarAction::Close));
    TEST_CHECK(!ui.barOpen());
    TEST_CHECK(state.requestBarAction(ii::LegacyBarAction::Open));
    TEST_CHECK(ui.barOpen());

    // A disabled bar is not running: the relay reports it instead of answering ok.
    home.setBarEnabled(false);
    config.forceReload();
    TEST_CHECK(!ui.barEnabled());
    TEST_CHECK(!state.requestBarAction(ii::LegacyBarAction::Close));
    TEST_CHECK(ui.barOpen());

    home.setBarEnabled(true);
    config.forceReload();
    TEST_CHECK(state.requestBarAction(ii::LegacyBarAction::Close));
    TEST_CHECK(!ui.barOpen());

    ui.shutdown();
    TEST_CHECK(!state.requestBarAction(ii::LegacyBarAction::Open));
    TEST_CHECK(!ui.barOpen());
    // A reload after shutdown must not bring the relay back.
    home.setBarEnabled(false);
    config.forceReload();
    home.setBarEnabled(true);
    config.forceReload();
    TEST_CHECK(!state.requestBarAction(ii::LegacyBarAction::Open));
  }

  void disabledBarDoesNotServeTheRelay() {
    const NitinolConfigHome home(false);
    ConfigService config;
    ii::LegacyState state;
    ii::IiShellUi ui;
    ui.initialize({.config = &config, .legacyState = &state});
    TEST_CHECK(!state.requestBarAction(ii::LegacyBarAction::Toggle));
    TEST_CHECK(ui.barOpen());
    ui.shutdown();
  }

  void pushedLockHidesTheBarTogetherWithTheOwnLock() {
    ii::LegacyState state;
    TEST_CHECK(state.set("screenLocked", "true").ok);
    ii::IiShellUi ui;
    // qs may have locked before nitinol started.
    ui.initialize({.legacyState = &state});
    TEST_CHECK(ui.screenLocked());

    TEST_CHECK(state.set("screenLocked", "false").changed);
    TEST_CHECK(!ui.screenLocked());

    // Either lock keeps the surfaces hidden until both are released.
    ui.setScreenLocked(true);
    TEST_CHECK(state.set("screenLocked", "true").changed);
    ui.setScreenLocked(false);
    TEST_CHECK(ui.screenLocked());
    TEST_CHECK(state.set("screenLocked", "false").changed);
    TEST_CHECK(!ui.screenLocked());

    // Unrelated keys and the super state leave the lock alone; with no bar running they are no-ops.
    TEST_CHECK(state.set("superDown", "true").changed);
    TEST_CHECK(state.set("superReleaseMightTrigger", "false").changed);
    TEST_CHECK(state.set("superDown", "false").changed);
    TEST_CHECK(state.set("notifUnread", "3").changed);
    TEST_CHECK(!ui.screenLocked());

    // After shutdown the UI no longer listens.
    ui.shutdown();
    TEST_CHECK(state.set("screenLocked", "true").changed);
    TEST_CHECK(!ui.screenLocked());
  }

  void overviewToggleGoesThroughTheLegacyProxy() {
    ii::LegacyState state;
    std::vector<std::vector<std::string>> launched;
    ii::LegacyPanelProxy proxy(state, [&launched](const std::vector<std::string>& argv) {
      launched.push_back(argv);
      return true;
    });
    ii::IiShellUi ui;
    ui.initialize({.legacyState = &state, .legacyPanels = &proxy});

    // Overview is qs's `search` panel; only open/close are sent, resolved from the pushed overviewOpen.
    ui.toggleOverview();
    TEST_CHECK(state.set("overviewOpen", "true").changed);
    ui.toggleOverview();
    const std::vector<std::vector<std::string>> expected{
        {"qs", "-c", "ii-legacy", "ipc", "call", "search", "open"},
        {"qs", "-c", "ii-legacy", "ipc", "call", "search", "close"},
    };
    TEST_CHECK(launched == expected);
    ui.shutdown();
  }

  void overviewToggleWithoutProxyIsInert() {
    ii::IiShellUi ui;
    ui.initialize({});
    ui.toggleOverview();
    ui.shutdown();
  }

} // namespace

int main() {
  shortcutsRegisterUnderQuickshellAndActOncePerPress();
  barRelayFollowsTheEnabledSwitch();
  disabledBarDoesNotServeTheRelay();
  pushedLockHidesTheBarTogetherWithTheOwnLock();
  overviewToggleGoesThroughTheLegacyProxy();
  overviewToggleWithoutProxyIsInert();
  return 0;
}
