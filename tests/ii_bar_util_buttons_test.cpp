// UtilButtons: the options, the symbols, the power profile cycle, the commands and where they look for end-4's
// scripts, the system backend over fake services, the row's geometry and clicks, and the buttons drawn for real.

#include "ii/bar/util_buttons.h"
#include "ii/kit/appearance.h"
#include "render/scene/node.h"
#include "tests/ii_kit_test_support.h"
#include "tests/test_check.h"

#include <linux/input-event-codes.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace {

  using ii::bar::SystemUtilBackend;
  using ii::bar::UtilAction;
  using ii::bar::UtilBackend;
  using ii::bar::UtilButtons;
  using ii::bar::UtilButtonsOptions;
  using ii::bar::UtilState;
  using ii::kit::Appearance;
  using Argv = std::vector<std::string>;

  void optionsCase() {
    const UtilButtonsOptions defaults = UtilButtonsOptions::fromJson(nlohmann::json::object());
    TEST_CHECK(defaults == UtilButtonsOptions{});
    // defaults/config.json: snip, keyboard and dark mode.
    TEST_CHECK(defaults.shows(UtilAction::ScreenSnip));
    TEST_CHECK(!defaults.shows(UtilAction::ScreenRecord));
    TEST_CHECK(!defaults.shows(UtilAction::ColorPicker));
    TEST_CHECK(defaults.shows(UtilAction::KeyboardToggle));
    TEST_CHECK(!defaults.shows(UtilAction::MicToggle));
    TEST_CHECK(defaults.shows(UtilAction::DarkModeToggle));
    TEST_CHECK(!defaults.shows(UtilAction::PerformanceProfileToggle));

    const UtilButtonsOptions set = UtilButtonsOptions::fromJson(nlohmann::json::parse(R"({"bar": {"utilButtons": {
        "showScreenSnip": false, "showScreenRecord": true, "showColorPicker": true, "showKeyboardToggle": false,
        "showMicToggle": true, "showDarkModeToggle": false, "showPerformanceProfileToggle": true}}})"));
    for (const UtilAction action : ii::bar::kUtilActions) {
      TEST_CHECK(set.shows(action) != defaults.shows(action));
    }
    // A wrong type keeps the default.
    TEST_CHECK(
        UtilButtonsOptions::fromJson(nlohmann::json::parse(R"({"bar": {"utilButtons": {"showScreenSnip": 0}}})"))
            .shows(UtilAction::ScreenSnip)
    );
  }

  void symbolsCase() {
    using ii::bar::utilIconName;
    const UtilState dark{.micMuted = false, .darkMode = true, .powerProfile = "balanced"};
    TEST_CHECK(utilIconName(UtilAction::ScreenSnip, dark) == "screenshot_region");
    TEST_CHECK(utilIconName(UtilAction::ScreenRecord, dark) == "videocam");
    TEST_CHECK(utilIconName(UtilAction::ColorPicker, dark) == "colorize");
    TEST_CHECK(utilIconName(UtilAction::KeyboardToggle, dark) == "keyboard");
    TEST_CHECK(utilIconName(UtilAction::MicToggle, dark) == "mic");
    TEST_CHECK(utilIconName(UtilAction::MicToggle, {.micMuted = true}) == "mic_off");
    TEST_CHECK(utilIconName(UtilAction::DarkModeToggle, dark) == "light_mode");
    TEST_CHECK(utilIconName(UtilAction::DarkModeToggle, {.darkMode = false}) == "dark_mode");
    TEST_CHECK(utilIconName(UtilAction::PerformanceProfileToggle, dark) == "airwave");
    TEST_CHECK(
        utilIconName(UtilAction::PerformanceProfileToggle, {.powerProfile = "power-saver"}) == "energy_savings_leaf"
    );
    TEST_CHECK(
        utilIconName(UtilAction::PerformanceProfileToggle, {.powerProfile = "performance"}) == "local_fire_department"
    );
    TEST_CHECK(utilIconName(UtilAction::PerformanceProfileToggle, {.powerProfile = ""}).empty());

    // The capture buttons are filled, the toggles outlined.
    TEST_CHECK(ii::bar::utilIconFill(UtilAction::ScreenSnip) == 1.0F);
    TEST_CHECK(ii::bar::utilIconFill(UtilAction::ScreenRecord) == 1.0F);
    TEST_CHECK(ii::bar::utilIconFill(UtilAction::ColorPicker) == 1.0F);
    TEST_CHECK(ii::bar::utilIconFill(UtilAction::KeyboardToggle) == 0.0F);
    TEST_CHECK(ii::bar::utilIconFill(UtilAction::MicToggle) == 0.0F);
  }

  void profileCase() {
    using ii::bar::nextPowerProfile;
    const std::vector<std::string> all{"power-saver", "balanced", "performance"};
    TEST_CHECK(nextPowerProfile("power-saver", all) == "balanced");
    TEST_CHECK(nextPowerProfile("balanced", all) == "performance");
    TEST_CHECK(nextPowerProfile("performance", all) == "power-saver");
    TEST_CHECK(!nextPowerProfile("", all).has_value());
    // Without a performance profile it flips between balanced and power saver.
    const std::vector<std::string> two{"power-saver", "balanced"};
    TEST_CHECK(nextPowerProfile("balanced", two) == "power-saver");
    TEST_CHECK(nextPowerProfile("power-saver", two) == "balanced");
    TEST_CHECK(nextPowerProfile("", {}) == "balanced");
  }

  void commandsCase() {
    using ii::bar::quickshellConfigDir;
    TEST_CHECK(quickshellConfigDir("ii-legacy", "/x/config", "/home/u") == "/x/config/quickshell/ii-legacy");
    TEST_CHECK(quickshellConfigDir("ii-legacy", nullptr, "/home/u") == "/home/u/.config/quickshell/ii-legacy");
    // A relative XDG_CONFIG_HOME is invalid and ignored, as the XDG spec says.
    TEST_CHECK(quickshellConfigDir("ii-legacy", "rel", "/home/u") == "/home/u/.config/quickshell/ii-legacy");
    TEST_CHECK(quickshellConfigDir("ii-legacy", "", nullptr).empty());

    const std::filesystem::path shell = "/s/ii";
    TEST_CHECK(ii::bar::screenRecordCommand(shell) == (Argv{"/s/ii/scripts/videos/record.sh"}));
    TEST_CHECK(ii::bar::colorPickerCommand() == (Argv{"hyprpicker", "-a"}));
    TEST_CHECK(ii::bar::micToggleCommand() == (Argv{"wpctl", "set-mute", "@DEFAULT_SOURCE@", "toggle"}));
    TEST_CHECK(
        ii::bar::darkModeCommand(shell, true)
        == (Argv{"bash", "/s/ii/scripts/colors/switchwall.sh", "--mode", "light", "--noswitch"})
    );
    TEST_CHECK(
        ii::bar::darkModeCommand(shell, false)
        == (Argv{"bash", "/s/ii/scripts/colors/switchwall.sh", "--mode", "dark", "--noswitch"})
    );
  }

  struct FakeSystem {
    std::vector<Argv> launched;
    std::vector<std::pair<std::string, std::string>> ipc;
    int oskToggles = 0;
    bool muted = false;
    bool dark = true;
    std::string profile = "balanced";
    std::vector<std::string> profiles{"power-saver", "balanced", "performance"};
    std::vector<std::string> profileSets;

    SystemUtilBackend::Service service() {
      return SystemUtilBackend::Service{
          .launch =
              [this](const Argv& argv) {
                launched.push_back(argv);
                return true;
              },
          .legacyIpc =
              [this](std::string_view target, std::string_view function) {
                ipc.emplace_back(target, function);
                return true;
              },
          .toggleOsk = [this] { ++oskToggles; },
          .micMuted = [this] { return muted; },
          .darkMode = [this] { return dark; },
          .powerProfile = [this] { return profile; },
          .powerProfiles = [this] { return profiles; },
          .setPowerProfile =
              [this](const std::string& next) {
                profileSets.push_back(next);
                profile = next;
                return true;
              },
      };
    }
  };

  void backendCase() {
    FakeSystem fake;
    SystemUtilBackend backend(fake.service(), "/s/ii");
    TEST_CHECK(backend.state() == (UtilState{.micMuted = false, .darkMode = true, .powerProfile = "balanced"}));
    fake.muted = true;
    fake.dark = false;
    TEST_CHECK(backend.state() == (UtilState{.micMuted = true, .darkMode = false, .powerProfile = "balanced"}));

    backend.run(UtilAction::ScreenSnip);
    TEST_CHECK(fake.ipc.size() == 1 && fake.ipc[0].first == "region" && fake.ipc[0].second == "screenshot");
    backend.run(UtilAction::ScreenRecord);
    backend.run(UtilAction::ColorPicker);
    backend.run(UtilAction::MicToggle);
    backend.run(UtilAction::DarkModeToggle);
    TEST_CHECK(fake.launched.size() == 4);
    TEST_CHECK(fake.launched[0] == ii::bar::screenRecordCommand("/s/ii"));
    TEST_CHECK(fake.launched[1] == ii::bar::colorPickerCommand());
    TEST_CHECK(fake.launched[2] == ii::bar::micToggleCommand());
    // Light now, so the switch goes to dark.
    TEST_CHECK(fake.launched[3] == ii::bar::darkModeCommand("/s/ii", false));
    backend.run(UtilAction::KeyboardToggle);
    TEST_CHECK(fake.oskToggles == 1);

    backend.run(UtilAction::PerformanceProfileToggle);
    backend.run(UtilAction::PerformanceProfileToggle);
    backend.run(UtilAction::PerformanceProfileToggle);
    TEST_CHECK(fake.profileSets == (std::vector<std::string>{"performance", "power-saver", "balanced"}));
    fake.profile = "custom";
    backend.run(UtilAction::PerformanceProfileToggle);
    TEST_CHECK(fake.profileSets.size() == 3);

    // Without the legacy shell's directory the script buttons start nothing.
    SystemUtilBackend noShell(fake.service(), {});
    fake.launched.clear();
    noShell.run(UtilAction::ScreenRecord);
    noShell.run(UtilAction::DarkModeToggle);
    TEST_CHECK(fake.launched.empty());

    // No services at all: defaults, and every button is inert.
    SystemUtilBackend none(SystemUtilBackend::Service{}, "/s/ii");
    TEST_CHECK(none.state() == UtilState{});
    for (const UtilAction action : ii::bar::kUtilActions) {
      none.run(action);
    }
    // The application's adapter without services reads the defaults (nothing is run here: it would start processes).
    SystemUtilBackend real(SystemUtilBackend::serviceFor(nullptr, nullptr, nullptr, [] { return false; }), "/s/ii");
    TEST_CHECK(real.state() == (UtilState{.micMuted = false, .darkMode = false, .powerProfile = ""}));
  }

  void widgetCase() {
    const Appearance appearance;
    UtilState state;
    std::vector<UtilAction> runs;
    UtilButtons widget(
        appearance, UtilButtonsOptions{},
        UtilBackend{.state = [&] { return state; }, .run = [&](UtilAction action) { runs.push_back(action); }}
    );
    TEST_CHECK(
        widget.shownActions()
        == (std::vector<UtilAction>{UtilAction::ScreenSnip, UtilAction::KeyboardToggle, UtilAction::DarkModeToggle})
    );
    TEST_CHECK(widget.button(UtilAction::ScreenSnip).visible());
    TEST_CHECK(!widget.button(UtilAction::ColorPicker).visible());

    // A click (press and release) runs the button's action once.
    auto& keyboard = widget.button(UtilAction::KeyboardToggle);
    keyboard.dispatchPress(5.0F, 5.0F, BTN_LEFT, true);
    TEST_CHECK(runs.empty());
    keyboard.dispatchPress(5.0F, 5.0F, BTN_LEFT, false);
    TEST_CHECK(runs == (std::vector<UtilAction>{UtilAction::KeyboardToggle}));

    // The symbols follow the state: dark by default, so the switch offers light mode.
    TEST_CHECK(widget.iconName(UtilAction::DarkModeToggle) == "light_mode");
    TEST_CHECK(widget.iconName(UtilAction::MicToggle) == "mic");
    state = {.micMuted = true, .darkMode = false, .powerProfile = "performance"};
    widget.refresh();
    TEST_CHECK(widget.iconName(UtilAction::DarkModeToggle) == "dark_mode");
    TEST_CHECK(widget.iconName(UtilAction::MicToggle) == "mic_off");
    TEST_CHECK(widget.iconName(UtilAction::PerformanceProfileToggle) == "local_fire_department");

    // Options change which buttons are in the row; none at all is an empty item.
    UtilButtonsOptions none;
    none.showScreenSnip = false;
    none.showKeyboardToggle = false;
    none.showDarkModeToggle = false;
    widget.setOptions(none);
    TEST_CHECK(widget.shownActions().empty());
    TEST_CHECK(!widget.button(UtilAction::ScreenSnip).visible());
  }

  void pixelCase(gl_test::Harness& harness) {
    const Appearance appearance;
    auto renderer = ii_test::makeRenderer(harness);

    Node root;
    auto* widget = static_cast<UtilButtons*>(root.addChild(
        std::make_unique<UtilButtons>(
            appearance, UtilButtonsOptions{}, UtilBackend{.state = [] { return UtilState{}; }, .run = {}}
        )
    ));
    // Three 26 px buttons 4 px apart, and 4 px on each side, centred on the bar.
    const LayoutSize size = widget->measure(renderer, LayoutConstraints::unconstrained());
    TEST_CHECK(size.width == 3.0F * 26.0F + 2.0F * 4.0F + 2.0F * 4.0F);
    TEST_CHECK(size.height == 26.0F);
    widget->arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = size.width, .height = 40.0F});
    TEST_CHECK(widget->button(UtilAction::ScreenSnip).x() == 4.0F);
    TEST_CHECK(widget->button(UtilAction::KeyboardToggle).x() == 34.0F);
    TEST_CHECK(widget->button(UtilAction::DarkModeToggle).x() == 64.0F);
    TEST_CHECK(widget->button(UtilAction::ScreenSnip).y() == 7.0F);
    root.setSize(size.width, 40.0F);
    const gl_test::Image image = harness.render(root, size.width, 40.0F, 1.0F);
    // Each of the three buttons has a symbol in it; the 4 px gaps and the rows above and below are empty (the idle
    // background is transparent).
    for (const float left : {4.0F, 34.0F, 64.0F}) {
      float ink = 0.0F;
      for (std::uint32_t y = 7; y < 33; ++y) {
        for (std::uint32_t x = static_cast<std::uint32_t>(left); x < static_cast<std::uint32_t>(left + 26.0F); ++x) {
          ink += image.at(x, y).a;
        }
      }
      TEST_CHECK(ink > 10.0F);
    }
    TEST_NEAR(image.at(31, 20).a, 0.0F, 0.0F);
    TEST_NEAR(image.at(15, 2).a, 0.0F, 0.0F);
    TEST_NEAR(image.at(15, 37).a, 0.0F, 0.0F);
  }

} // namespace

int main() {
  optionsCase();
  symbolsCase();
  profileCase();
  commandsCase();
  backendCase();
  widgetCase();
  gl_test::Harness harness;
  if (!harness.init()) {
    return gl_test::unavailable();
  }
  pixelCase(harness);
  return 0;
}
