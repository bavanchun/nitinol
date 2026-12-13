#include "ii/legacy_panel_proxy.h"
#include "tests/test_check.h"

#include <string>
#include <vector>

namespace {

  using ii::LegacyPanel;
  using ii::LegacyPanelProxy;
  using ii::LegacyState;
  using ii::PanelIntent;

  using Argv = std::vector<std::string>;

  struct Recorder {
    std::vector<Argv> calls;
    bool accept = true;

    LegacyPanelProxy::Launcher launcher() {
      return [this](const Argv& argv) {
        calls.push_back(argv);
        return accept;
      };
    }
  };

  constexpr LegacyPanel kAllPanels[] = {
      LegacyPanel::SidebarLeft, LegacyPanel::SidebarRight, LegacyPanel::MediaControls, LegacyPanel::Osk,
      LegacyPanel::Search
  };

  void argvCase() {
    LegacyState state;
    Recorder rec;
    const LegacyPanelProxy proxy(state, rec.launcher());
    TEST_CHECK(proxy.request(LegacyPanel::SidebarLeft, PanelIntent::Open));
    TEST_CHECK(rec.calls.size() == 1);
    const Argv expected{"qs", "-c", "ii-legacy", "ipc", "call", "sidebarLeft", "open"};
    TEST_CHECK(rec.calls[0] == expected);

    const LegacyPanelProxy custom(state, rec.launcher(), "other");
    TEST_CHECK(
        custom.command(LegacyPanel::Osk, PanelIntent::Close)
        == (Argv{"qs", "-c", "other", "ipc", "call", "osk", "close"})
    );
    TEST_CHECK(custom.config() == "other");

    // Targets that are not panels go through the same argv.
    rec.calls.clear();
    TEST_CHECK(proxy.call("region", "screenshot"));
    TEST_CHECK(rec.calls.size() == 1);
    TEST_CHECK(rec.calls[0] == (Argv{"qs", "-c", "ii-legacy", "ipc", "call", "region", "screenshot"}));
  }

  void targetNamesCase() {
    TEST_CHECK(ii::legacyPanelTarget(LegacyPanel::SidebarLeft) == "sidebarLeft");
    TEST_CHECK(ii::legacyPanelTarget(LegacyPanel::SidebarRight) == "sidebarRight");
    TEST_CHECK(ii::legacyPanelTarget(LegacyPanel::MediaControls) == "mediaControls");
    TEST_CHECK(ii::legacyPanelTarget(LegacyPanel::Osk) == "osk");
    TEST_CHECK(ii::legacyPanelTarget(LegacyPanel::Search) == "search");
    for (const auto panel : kAllPanels) {
      TEST_CHECK(LegacyPanelProxy::parsePanel(ii::legacyPanelTarget(panel)) == panel);
    }
    TEST_CHECK(!LegacyPanelProxy::parsePanel("bar").has_value());
    TEST_CHECK(!LegacyPanelProxy::parsePanel("").has_value());
    TEST_CHECK(!LegacyPanelProxy::parseIntent("Open").has_value());
  }

  void explicitIntentCase() {
    LegacyState state;
    Recorder rec;
    const LegacyPanelProxy proxy(state, rec.launcher());
    for (const auto panel : kAllPanels) {
      // open and close go out as written, whatever the pushed state says.
      TEST_CHECK(proxy.resolve(panel, PanelIntent::Open) == "open");
      TEST_CHECK(proxy.resolve(panel, PanelIntent::Close) == "close");
    }
    TEST_CHECK(state.set("sidebarRightOpen", "true").ok);
    TEST_CHECK(proxy.resolve(LegacyPanel::SidebarRight, PanelIntent::Open) == "open");
    TEST_CHECK(proxy.resolve(LegacyPanel::SidebarRight, PanelIntent::Close) == "close");
  }

  // The scenario from the focus-grab experiment: the panel was dismissed by a click elsewhere, qs pushed
  // "closed", and the next toggle must open, never send qs's own `toggle`.
  void toggleFromStateCase() {
    LegacyState state;
    Recorder rec;
    const LegacyPanelProxy proxy(state, rec.launcher());
    const std::pair<LegacyPanel, const char*> keys[] = {
        {LegacyPanel::SidebarLeft, "sidebarLeftOpen"},
        {LegacyPanel::SidebarRight, "sidebarRightOpen"},
        {LegacyPanel::MediaControls, "mediaControlsOpen"},
        {LegacyPanel::Osk, "oskOpen"},
        {LegacyPanel::Search, "overviewOpen"},
    };
    for (const auto& [panel, key] : keys) {
      TEST_CHECK(proxy.resolve(panel, PanelIntent::Toggle) == "open");
      TEST_CHECK(state.set(key, "true").ok);
      TEST_CHECK(proxy.resolve(panel, PanelIntent::Toggle) == "close");
      TEST_CHECK(state.set(key, "false").ok); // dismissed by a click on another client
      TEST_CHECK(proxy.resolve(panel, PanelIntent::Toggle) == "open");
    }
    for (const auto panel : kAllPanels) {
      TEST_CHECK(proxy.request(panel, PanelIntent::Toggle));
    }
    for (const auto& argv : rec.calls) {
      TEST_CHECK(argv.size() == 7);
      TEST_CHECK(argv[6] == "open");
      TEST_CHECK(argv[6] != "toggle");
    }
  }

  void panelsAreIndependentCase() {
    LegacyState state;
    Recorder rec;
    const LegacyPanelProxy proxy(state, rec.launcher());
    TEST_CHECK(state.set("sidebarLeftOpen", "true").ok);
    TEST_CHECK(proxy.resolve(LegacyPanel::SidebarRight, PanelIntent::Toggle) == "open");
    TEST_CHECK(proxy.resolve(LegacyPanel::SidebarLeft, PanelIntent::Toggle) == "close");
  }

  void launcherFailureCase() {
    LegacyState state;
    Recorder rec;
    rec.accept = false;
    const LegacyPanelProxy proxy(state, rec.launcher());
    TEST_CHECK(!proxy.request(LegacyPanel::Osk, PanelIntent::Open));
    TEST_CHECK(rec.calls.size() == 1);

    const LegacyPanelProxy none(state, LegacyPanelProxy::Launcher{});
    TEST_CHECK(!none.request(LegacyPanel::Osk, PanelIntent::Open));
  }

} // namespace

int main() {
  argvCase();
  targetNamesCase();
  explicitIntentCase();
  toggleFromStateCase();
  panelsAreIndependentCase();
  launcherFailureCase();
  return 0;
}
