#pragma once

#include "ii/kit/appearance.h"
#include "ii/kit/material_symbol.h"
#include "ii/kit/ripple_button.h"
#include "render/scene/node.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class PipeWireService;
class PowerProfilesService;
class Renderer;

namespace ii {
  class LegacyPanelProxy;
}

namespace ii::bar {

  // The buttons of UtilButtons.qml, in its order.
  enum class UtilAction : std::uint8_t {
    ScreenSnip,
    ScreenRecord,
    ColorPicker,
    KeyboardToggle,
    MicToggle,
    DarkModeToggle,
    PerformanceProfileToggle,
  };

  inline constexpr std::array<UtilAction, 7> kUtilActions{
      UtilAction::ScreenSnip,
      UtilAction::ScreenRecord,
      UtilAction::ColorPicker,
      UtilAction::KeyboardToggle,
      UtilAction::MicToggle,
      UtilAction::DarkModeToggle,
      UtilAction::PerformanceProfileToggle,
  };

  // bar.utilButtons.* of config.json, with the defaults of defaults/config.json.
  struct UtilButtonsOptions {
    bool showScreenSnip = true;
    bool showScreenRecord = false;
    bool showColorPicker = false;
    bool showKeyboardToggle = true;
    bool showMicToggle = false;
    bool showDarkModeToggle = true;
    bool showPerformanceProfileToggle = false;

    [[nodiscard]] bool shows(UtilAction action) const noexcept;
    [[nodiscard]] static UtilButtonsOptions fromJson(const nlohmann::json& root);
    bool operator==(const UtilButtonsOptions&) const = default;
  };

  // What the buttons' symbols follow.
  struct UtilState {
    // Pipewire.defaultAudioSource.audio.muted.
    bool micMuted = false;
    // Appearance.m3colors.darkmode.
    bool darkMode = true;
    // PowerProfiles.profile as power-profiles-daemon names it ("power-saver", "balanced", "performance"); empty when
    // unknown.
    std::string powerProfile;

    bool operator==(const UtilState&) const = default;
  };

  // The Material symbol each button shows. An unknown power profile has none, as the QML switch returns nothing.
  [[nodiscard]] std::string_view utilIconName(UtilAction action, const UtilState& state) noexcept;
  // The symbols of the capture buttons are filled; the toggles are outlined.
  [[nodiscard]] float utilIconFill(UtilAction action) noexcept;

  // The performance profile button's next profile: power-saver -> balanced -> performance -> power-saver when the
  // machine has a performance profile, else balanced <-> power-saver. nullopt when the current profile is not one the
  // QML switch knows (it then sets nothing).
  [[nodiscard]] std::optional<std::string>
  nextPowerProfile(std::string_view current, const std::vector<std::string>& profiles);

  // Quickshell.shellPath("") of a Quickshell config run as `qs -c <config>`: $XDG_CONFIG_HOME/quickshell/<config>,
  // with ~/.config when XDG_CONFIG_HOME is unset or not absolute. Empty when neither gives a directory.
  [[nodiscard]] std::filesystem::path
  quickshellConfigDir(std::string_view config, const char* xdgConfigHome, const char* home);

  // The commands the buttons start, as argument vectors (no shell).
  // Directories.recordScriptPath: <shell>/scripts/videos/record.sh.
  [[nodiscard]] std::vector<std::string> screenRecordCommand(const std::filesystem::path& shellDir);
  [[nodiscard]] std::vector<std::string> colorPickerCommand();
  [[nodiscard]] std::vector<std::string> micToggleCommand();
  // Directories.wallpaperSwitchScriptPath with `--mode light|dark --noswitch`: to light while dark, else to dark.
  // The QML hands it to `bash -c` as one string; bash runs the script here without a shell line to parse.
  [[nodiscard]] std::vector<std::string> darkModeCommand(const std::filesystem::path& shellDir, bool darkNow);

  // What the widget needs: the state to show and a way to act.
  struct UtilBackend {
    std::function<UtilState()> state;
    std::function<void(UtilAction)> run;
  };

  // The actions of UtilButtons.qml on the running system. Every hook may be empty (a missing service): its button
  // then does nothing and its state stays at the default.
  class SystemUtilBackend {
  public:
    struct Service {
      // Starts a detached process (Quickshell.execDetached).
      std::function<bool(const std::vector<std::string>&)> launch;
      // `qs ipc call <target> <function>` on the legacy shell.
      std::function<bool(std::string_view, std::string_view)> legacyIpc;
      // GlobalStates.oskOpen = !GlobalStates.oskOpen.
      std::function<void()> toggleOsk;
      std::function<bool()> micMuted;
      std::function<bool()> darkMode;
      std::function<std::string()> powerProfile;
      std::function<std::vector<std::string>()> powerProfiles;
      std::function<bool(const std::string&)> setPowerProfile;
    };

    // The services of the application; any may be null. `shellDir` is the legacy shell's directory, where end-4's
    // scripts are.
    [[nodiscard]] static Service serviceFor(
        LegacyPanelProxy* panels, PipeWireService* audio, PowerProfilesService* powerProfiles,
        std::function<bool()> darkMode
    );

    SystemUtilBackend(Service service, std::filesystem::path shellDir);

    [[nodiscard]] UtilState state() const;
    void run(UtilAction action);
    // Must outlive the widget that uses it.
    [[nodiscard]] UtilBackend backend();

  private:
    void launch(const std::vector<std::string>& argv) const;

    Service m_service;
    std::filesystem::path m_shellDir;
  };

  // UtilButtons.qml + CircleUtilButton.qml: a row of round ripple buttons (26 px, 4 px apart, with 4 px on each
  // side), one per enabled bar.utilButtons key, each a 17 px Material symbol in the layer 2 text colour. A click
  // (release) runs the button's action.
  //
  // refresh() reads the state (call it when the default source's mute, the power profile or the theme changed);
  // only the symbols change.
  //
  // Placement: BarSlots::rightCenter between the clock and the battery, only in a verbose bar at full width
  // (BarContent.qml: `visible: bar.verbose && useShortenedForm === 0`).
  class UtilButtons : public Node {
  public:
    static constexpr float kButtonSize = 26.0F;
    static constexpr float kSpacing = 4.0F;

    UtilButtons(const kit::Appearance& appearance, UtilButtonsOptions options, UtilBackend backend);
    UtilButtons(kit::Appearance&&, UtilButtonsOptions, UtilBackend) = delete;
    UtilButtons(const kit::Appearance&&, UtilButtonsOptions, UtilBackend) = delete;

    void refresh();
    void setOptions(const UtilButtonsOptions& options);

    [[nodiscard]] const UtilState& state() const noexcept { return m_state; }
    [[nodiscard]] const UtilButtonsOptions& options() const noexcept { return m_options; }
    [[nodiscard]] kit::RippleButton& button(UtilAction action) noexcept;
    [[nodiscard]] const std::string& iconName(UtilAction action) const noexcept;
    // The buttons the options show, in order.
    [[nodiscard]] std::vector<UtilAction> shownActions() const;

  protected:
    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
    void doLayout(Renderer& renderer) override;

  private:
    struct Entry {
      kit::RippleButton* button = nullptr;
      kit::MaterialSymbol* icon = nullptr;
    };

    void apply();
    [[nodiscard]] float rowWidth() const;

    UtilButtonsOptions m_options;
    UtilBackend m_backend;
    UtilState m_state;
    bool m_loaded = false;
    std::array<Entry, kUtilActions.size()> m_entries{};
  };

} // namespace ii::bar
