#include "ii/bar/util_buttons.h"

#include "core/log.h"
#include "dbus/power/power_profiles_service.h"
#include "ii/bar/option_reader.h"
#include "ii/kit/tokens.h"
#include "ii/legacy_panel_proxy.h"
#include "pipewire/pipewire_service.h"
#include "render/core/renderer.h"
#include "system/process.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>

namespace ii::bar {

  namespace {

    constexpr Logger kLog("ii-bar");

    constexpr std::string_view kPowerSaver = "power-saver";
    constexpr std::string_view kBalanced = "balanced";
    constexpr std::string_view kPerformance = "performance";

    std::size_t indexOf(UtilAction action) noexcept { return static_cast<std::size_t>(action); }

  } // namespace

  bool UtilButtonsOptions::shows(UtilAction action) const noexcept {
    switch (action) {
    case UtilAction::ScreenSnip:
      return showScreenSnip;
    case UtilAction::ScreenRecord:
      return showScreenRecord;
    case UtilAction::ColorPicker:
      return showColorPicker;
    case UtilAction::KeyboardToggle:
      return showKeyboardToggle;
    case UtilAction::MicToggle:
      return showMicToggle;
    case UtilAction::DarkModeToggle:
      return showDarkModeToggle;
    case UtilAction::PerformanceProfileToggle:
      return showPerformanceProfileToggle;
    }
    return false;
  }

  UtilButtonsOptions UtilButtonsOptions::fromJson(const nlohmann::json& root) {
    using option_reader::readBool;
    UtilButtonsOptions o;
    o.showScreenSnip = readBool(root, "/bar/utilButtons/showScreenSnip", o.showScreenSnip);
    o.showScreenRecord = readBool(root, "/bar/utilButtons/showScreenRecord", o.showScreenRecord);
    o.showColorPicker = readBool(root, "/bar/utilButtons/showColorPicker", o.showColorPicker);
    o.showKeyboardToggle = readBool(root, "/bar/utilButtons/showKeyboardToggle", o.showKeyboardToggle);
    o.showMicToggle = readBool(root, "/bar/utilButtons/showMicToggle", o.showMicToggle);
    o.showDarkModeToggle = readBool(root, "/bar/utilButtons/showDarkModeToggle", o.showDarkModeToggle);
    o.showPerformanceProfileToggle =
        readBool(root, "/bar/utilButtons/showPerformanceProfileToggle", o.showPerformanceProfileToggle);
    return o;
  }

  std::string_view utilIconName(UtilAction action, const UtilState& state) noexcept {
    switch (action) {
    case UtilAction::ScreenSnip:
      return "screenshot_region";
    case UtilAction::ScreenRecord:
      return "videocam";
    case UtilAction::ColorPicker:
      return "colorize";
    case UtilAction::KeyboardToggle:
      return "keyboard";
    case UtilAction::MicToggle:
      return state.micMuted ? "mic_off" : "mic";
    case UtilAction::DarkModeToggle:
      return state.darkMode ? "light_mode" : "dark_mode";
    case UtilAction::PerformanceProfileToggle:
      if (state.powerProfile == kPowerSaver) {
        return "energy_savings_leaf";
      }
      if (state.powerProfile == kBalanced) {
        return "airwave";
      }
      if (state.powerProfile == kPerformance) {
        return "local_fire_department";
      }
      return {};
    }
    return {};
  }

  float utilIconFill(UtilAction action) noexcept {
    switch (action) {
    case UtilAction::ScreenSnip:
    case UtilAction::ScreenRecord:
    case UtilAction::ColorPicker:
      return 1.0F;
    default:
      return 0.0F;
    }
  }

  std::optional<std::string> nextPowerProfile(std::string_view current, const std::vector<std::string>& profiles) {
    const bool hasPerformance = std::ranges::find(profiles, kPerformance) != profiles.end();
    if (hasPerformance) {
      if (current == kPowerSaver) {
        return std::string(kBalanced);
      }
      if (current == kBalanced) {
        return std::string(kPerformance);
      }
      if (current == kPerformance) {
        return std::string(kPowerSaver);
      }
      return std::nullopt;
    }
    return std::string(current == kBalanced ? kPowerSaver : kBalanced);
  }

  std::filesystem::path quickshellConfigDir(std::string_view config, const char* xdgConfigHome, const char* home) {
    std::filesystem::path base;
    if (xdgConfigHome != nullptr && xdgConfigHome[0] == '/') {
      base = xdgConfigHome;
    } else if (home != nullptr && home[0] == '/') {
      base = std::filesystem::path(home) / ".config";
    } else {
      return {};
    }
    return base / "quickshell" / std::string(config);
  }

  std::vector<std::string> screenRecordCommand(const std::filesystem::path& shellDir) {
    return {(shellDir / "scripts/videos/record.sh").string()};
  }

  std::vector<std::string> colorPickerCommand() { return {"hyprpicker", "-a"}; }

  std::vector<std::string> micToggleCommand() { return {"wpctl", "set-mute", "@DEFAULT_SOURCE@", "toggle"}; }

  std::vector<std::string> darkModeCommand(const std::filesystem::path& shellDir, bool darkNow) {
    return {
        "bash", (shellDir / "scripts/colors/switchwall.sh").string(), "--mode", darkNow ? "light" : "dark", "--noswitch"
    };
  }

  SystemUtilBackend::Service SystemUtilBackend::serviceFor(
      LegacyPanelProxy* panels, PipeWireService* audio, PowerProfilesService* powerProfiles,
      std::function<bool()> darkMode
  ) {
    Service service;
    service.launch = [](const std::vector<std::string>& argv) { return process::runAsync(argv); };
    service.darkMode = std::move(darkMode);
    if (panels != nullptr) {
      service.legacyIpc = [panels](std::string_view target, std::string_view function) {
        return panels->call(target, function);
      };
      service.toggleOsk = [panels] { (void)panels->request(LegacyPanel::Osk, PanelIntent::Toggle); };
    }
    if (audio != nullptr) {
      service.micMuted = [audio] {
        const AudioNode* source = audio->defaultSource();
        return source != nullptr && source->muted;
      };
    }
    if (powerProfiles != nullptr) {
      service.powerProfile = [powerProfiles] { return powerProfiles->activeProfile(); };
      service.powerProfiles = [powerProfiles] { return powerProfiles->profiles(); };
      service.setPowerProfile = [powerProfiles](const std::string& profile) {
        return powerProfiles->setActiveProfile(profile);
      };
    }
    return service;
  }

  SystemUtilBackend::SystemUtilBackend(Service service, std::filesystem::path shellDir)
      : m_service(std::move(service)), m_shellDir(std::move(shellDir)) {}

  UtilState SystemUtilBackend::state() const {
    UtilState state;
    state.micMuted = m_service.micMuted && m_service.micMuted();
    state.darkMode = !m_service.darkMode || m_service.darkMode();
    state.powerProfile = m_service.powerProfile ? m_service.powerProfile() : std::string{};
    return state;
  }

  void SystemUtilBackend::launch(const std::vector<std::string>& argv) const {
    if (!m_service.launch || argv.empty() || argv.front().empty()) {
      return;
    }
    if (!m_service.launch(argv)) {
      kLog.warn("could not start {}", argv.front());
    }
  }

  void SystemUtilBackend::run(UtilAction action) {
    switch (action) {
    case UtilAction::ScreenSnip:
      if (m_service.legacyIpc) {
        (void)m_service.legacyIpc("region", "screenshot");
      }
      return;
    case UtilAction::ScreenRecord:
      if (!m_shellDir.empty()) {
        launch(screenRecordCommand(m_shellDir));
      }
      return;
    case UtilAction::ColorPicker:
      launch(colorPickerCommand());
      return;
    case UtilAction::KeyboardToggle:
      if (m_service.toggleOsk) {
        m_service.toggleOsk();
      }
      return;
    case UtilAction::MicToggle:
      launch(micToggleCommand());
      return;
    case UtilAction::DarkModeToggle:
      if (!m_shellDir.empty()) {
        launch(darkModeCommand(m_shellDir, state().darkMode));
      }
      return;
    case UtilAction::PerformanceProfileToggle: {
      if (!m_service.powerProfile || !m_service.setPowerProfile) {
        return;
      }
      const std::vector<std::string> profiles =
          m_service.powerProfiles ? m_service.powerProfiles() : std::vector<std::string>{};
      if (const auto next = nextPowerProfile(m_service.powerProfile(), profiles); next.has_value()) {
        if (!m_service.setPowerProfile(*next)) {
          kLog.warn("could not switch the power profile to {}", *next);
        }
      }
      return;
    }
    }
  }

  UtilBackend SystemUtilBackend::backend() {
    return UtilBackend{
        .state = [this] { return state(); },
        .run = [this](UtilAction action) { run(action); },
    };
  }

  UtilButtons::UtilButtons(const kit::Appearance& appearance, UtilButtonsOptions options, UtilBackend backend)
      : m_options(options), m_backend(std::move(backend)) {
    for (const UtilAction action : kUtilActions) {
      auto button = std::make_unique<kit::RippleButton>(appearance);
      button->setSize(kButtonSize, kButtonSize);
      auto icon = std::make_unique<kit::MaterialSymbol>(
          std::string(utilIconName(action, m_state)), static_cast<float>(tokens::font_px::large), utilIconFill(action)
      );
      icon->setColor(appearance.colors().colOnLayer2);
      icon->setHitTestVisible(false);
      Entry& entry = m_entries[indexOf(action)];
      entry.icon = static_cast<kit::MaterialSymbol*>(button->setContent(std::move(icon)));
      button->setOnClicked([this, action] {
        if (m_backend.run) {
          m_backend.run(action);
        }
      });
      entry.button = static_cast<kit::RippleButton*>(addChild(std::move(button)));
    }
    setOptions(options);
    refresh();
  }

  void UtilButtons::refresh() {
    UtilState next = m_backend.state ? m_backend.state() : UtilState{};
    if (m_loaded && next == m_state) {
      return;
    }
    m_loaded = true;
    m_state = std::move(next);
    apply();
  }

  void UtilButtons::setOptions(const UtilButtonsOptions& options) {
    m_options = options;
    for (const UtilAction action : kUtilActions) {
      m_entries[indexOf(action)].button->setVisible(m_options.shows(action));
    }
    markLayoutDirty();
  }

  void UtilButtons::apply() {
    for (const UtilAction action : kUtilActions) {
      kit::MaterialSymbol* icon = m_entries[indexOf(action)].icon;
      const std::string_view name = utilIconName(action, m_state);
      if (icon->text() != name) {
        icon->setText(std::string(name));
        markLayoutDirty();
      }
    }
  }

  kit::RippleButton& UtilButtons::button(UtilAction action) noexcept { return *m_entries[indexOf(action)].button; }

  const std::string& UtilButtons::iconName(UtilAction action) const noexcept {
    return m_entries[indexOf(action)].icon->text();
  }

  std::vector<UtilAction> UtilButtons::shownActions() const {
    std::vector<UtilAction> shown;
    for (const UtilAction action : kUtilActions) {
      if (m_options.shows(action)) {
        shown.push_back(action);
      }
    }
    return shown;
  }

  float UtilButtons::rowWidth() const {
    const std::size_t count = shownActions().size();
    if (count == 0) {
      return 0.0F;
    }
    return static_cast<float>(count) * kButtonSize + static_cast<float>(count - 1) * kSpacing;
  }

  LayoutSize UtilButtons::doMeasure(Renderer& /*renderer*/, const LayoutConstraints& constraints) {
    // implicitWidth: the row plus a spacing on each side; implicitHeight: the row.
    const float row = rowWidth();
    return constraints.constrain(LayoutSize{.width = row + 2.0F * kSpacing, .height = row > 0.0F ? kButtonSize : 0.0F});
  }

  void UtilButtons::doLayout(Renderer& renderer) {
    if (!sizeAssignedByLayout()) {
      const float row = rowWidth();
      setSize(row + 2.0F * kSpacing, row > 0.0F ? kButtonSize : 0.0F);
    }
    // The row is centred in the item.
    float x = (width() - rowWidth()) / 2.0F;
    const float y = (height() - kButtonSize) / 2.0F;
    for (const UtilAction action : kUtilActions) {
      const Entry& entry = m_entries[indexOf(action)];
      if (!m_options.shows(action)) {
        continue;
      }
      entry.button->setPosition(x, y);
      entry.button->setSize(kButtonSize, kButtonSize);
      // The symbol's ink centred in the button.
      const TextMetrics glyph = renderer.measureText(entry.icon->text(), entry.icon->fontSize(), entry.icon->font());
      entry.icon->setPosition(
          (kButtonSize - glyph.width) / 2.0F, kButtonSize / 2.0F - (glyph.top + glyph.bottom) / 2.0F
      );
      x += kButtonSize + kSpacing;
    }
    Node::doLayout(renderer);
  }

} // namespace ii::bar
