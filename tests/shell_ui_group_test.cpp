#include "app/shell_ui.h"
#include "config/config_service.h"
#include "core_bridge/config_store.h"
#include "render/render_context.h"
#include "wayland/wayland_connection.h"
#include "ii/ii_shell_ui.h"
#include "tests/test_check.h"
#include "wayland/wayland_seat.h"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <string>
#include <vector>

namespace {

  // Records calls in a log shared by every recorder, so tests see the order.
  class RecordingUi final : public ShellUi {
  public:
    RecordingUi(std::string name, std::vector<std::string>& log) : m_name(std::move(name)), m_log(log) {}

    bool visible = false;
    bool secondTicks = false;
    bool consumesPointer = false;
    LayerShellLayer layer = LayerShellLayer::Top;
    std::vector<wl_surface*> anchors;
    std::vector<ShellTopic> topics;

    void registerIpc(IpcService& /*ipc*/) override { record("registerIpc"); }
    void shutdown() override { record("shutdown"); }
    void onOutputsChanged() override { record("outputs"); }
    void onTopicChanged(ShellTopic topic) override {
      topics.push_back(topic);
      record("topic");
    }
    void onAppearanceChanged() override { record("appearance"); }
    void requestLayout() override { record("layout"); }
    void requestRedraw() override { record("redraw"); }
    void onSecondTick() override { record("tick"); }
    [[nodiscard]] bool wantsSecondTicks() const override { return secondTicks; }
    bool onPointerEvent(const PointerEvent& /*event*/) override {
      record("pointer");
      return consumesPointer;
    }
    [[nodiscard]] bool isVisible() const override { return visible; }
    [[nodiscard]] LayerShellLayer highestLayerForOutput(wl_output* /*output*/) const noexcept override { return layer; }
    [[nodiscard]] std::vector<wl_surface*> idleInhibitAnchorSurfaces() const override { return anchors; }

  private:
    void record(const std::string& call) { m_log.push_back(m_name + ":" + call); }

    std::string m_name;
    std::vector<std::string>& m_log;
  };

  wl_surface* fakeSurface(std::uintptr_t id) { return reinterpret_cast<wl_surface*>(id); }

  const PointerEvent& anyPointerEvent() {
    static const PointerEvent event{};
    return event;
  }

  void forwardsEventsToEveryMemberInOrder() {
    std::vector<std::string> log;
    RecordingUi first("a", log);
    RecordingUi second("b", log);
    ShellUiGroup group{&first, &second};

    group.onTopicChanged(ShellTopic::Power);
    group.onOutputsChanged();
    group.onAppearanceChanged();
    group.requestLayout();
    group.requestRedraw();
    group.onSecondTick();
    group.shutdown();

    const std::vector<std::string> expected{
        "a:topic",  "b:topic",  "a:outputs", "b:outputs", "a:appearance", "b:appearance", "a:layout",
        "b:layout", "a:redraw", "b:redraw",  "a:tick",    "b:tick",       "a:shutdown",   "b:shutdown",
    };
    TEST_CHECK(log == expected);
    TEST_CHECK(first.topics == std::vector<ShellTopic>{ShellTopic::Power});
    TEST_CHECK(second.topics == std::vector<ShellTopic>{ShellTopic::Power});
  }

  void pointerEventStopsAtTheFirstConsumer() {
    std::vector<std::string> log;
    RecordingUi first("a", log);
    RecordingUi second("b", log);
    ShellUiGroup group{&first, &second};

    TEST_CHECK(!group.onPointerEvent(anyPointerEvent()));
    TEST_CHECK((log == std::vector<std::string>{"a:pointer", "b:pointer"}));

    log.clear();
    first.consumesPointer = true;
    TEST_CHECK(group.onPointerEvent(anyPointerEvent()));
    TEST_CHECK(log == std::vector<std::string>{"a:pointer"});
  }

  void queriesCombineTheMembersAnswers() {
    std::vector<std::string> log;
    RecordingUi first("a", log);
    RecordingUi second("b", log);
    ShellUiGroup group{&first, &second};

    TEST_CHECK(!group.isVisible());
    TEST_CHECK(!group.wantsSecondTicks());
    TEST_CHECK(group.highestLayerForOutput(nullptr) == LayerShellLayer::Top);
    TEST_CHECK(group.idleInhibitAnchorSurfaces().empty());

    second.visible = true;
    second.secondTicks = true;
    second.layer = LayerShellLayer::Overlay;
    first.anchors = {fakeSurface(0x10)};
    second.anchors = {fakeSurface(0x20), fakeSurface(0x30)};

    TEST_CHECK(group.isVisible());
    TEST_CHECK(group.wantsSecondTicks());
    TEST_CHECK(group.highestLayerForOutput(nullptr) == LayerShellLayer::Overlay);
    TEST_CHECK(
        (group.idleInhibitAnchorSurfaces()
         == std::vector<wl_surface*>{fakeSurface(0x10), fakeSurface(0x20), fakeSurface(0x30)})
    );
  }

  void layerFloorIsTop() {
    std::vector<std::string> log;
    RecordingUi only("a", log);
    only.layer = LayerShellLayer::Bottom;
    ShellUiGroup group{&only};
    TEST_CHECK(group.highestLayerForOutput(nullptr) == LayerShellLayer::Top);
  }

  void iiShortcutNamesMatchTheLegacyBar() {
    TEST_CHECK(ii::IiShellUi::kShortcutAppId == "quickshell");
    std::vector<std::string_view> names;
    for (const auto& binding : ii::IiShellUi::kBindings) {
      names.push_back(binding.name);
    }
    TEST_CHECK((names == std::vector<std::string_view>{"barToggle", "barOpen", "barClose"}));
  }

  void iiBarStateStaysPutWhileDisabled() {
    ii::IiShellUi ui;
    TEST_CHECK(!ui.barEnabled());
    TEST_CHECK(ui.barOpen());
    // The shortcuts are registered even while the ii bar is off; they must not change what is not running.
    ui.onBarCloseShortcut(ShortcutEvent{.action = ShortcutAction::Pressed});
    ui.onBarToggleShortcut(ShortcutEvent{.action = ShortcutAction::Pressed});
    TEST_CHECK(ui.barOpen());
    ui.setScreenLocked(true);
    TEST_CHECK(ui.screenLocked());
    ui.setScreenLocked(false);
    TEST_CHECK(!ui.screenLocked());
    ui.setSuperDown(true);
    ui.onEndConfigChanged();
    ui.onAppearanceChanged();
    TEST_CHECK(!ui.isVisible());
  }

  void enabledIiShutdownIsFinal() {
    namespace fs = std::filesystem;
    auto dir = fs::temp_directory_path() / ("nitinol-ii-ui-" + std::to_string(::getpid()));
    fs::create_directories(dir / "nitinol");
    ::setenv("NITINOL_CONFIG_HOME", dir.c_str(), 1);
    ::setenv("NITINOL_STATE_HOME", dir.c_str(), 1);
    ::setenv("NITINOL_DATA_HOME", dir.c_str(), 1);
    ::setenv("XDG_CONFIG_DIRS", dir.c_str(), 1);
    ::setenv("XDG_CONFIG_HOME", dir.c_str(), 1);
    {
      std::ofstream out(dir / "nitinol/config.toml");
      out << "[ii.bar]\nenabled = true\n";
    }
    {
      ConfigService config;
      WaylandConnection wayland;
      RenderContext render;
      noctalia::core_bridge::ConfigStore store;
      ii::IiShellUi ui;
      const char* homeEnv = ::getenv("HOME");
      const std::string home = homeEnv != nullptr ? homeEnv : "";
      ::setenv("HOME", "", 1);
      ::setenv("XDG_CONFIG_HOME", "", 1);
      ui.initialize({.wayland = &wayland, .renderContext = &render, .config = &config, .endConfig = &store});
      ui.onOutputsChanged();
      TEST_CHECK(ui.barEnabled());
      TEST_CHECK(!store.isOpen());
      if (homeEnv != nullptr) {
        ::setenv("HOME", home.c_str(), 1);
      } else {
        ::unsetenv("HOME");
      }
      ::setenv("XDG_CONFIG_HOME", dir.c_str(), 1);
      {
        std::ofstream out(dir / "nitinol/config.toml");
        out << "[ii.bar]\nenabled = false\n";
      }
      config.forceReload();
      {
        std::ofstream out(dir / "nitinol/config.toml");
        out << "[ii.bar]\nenabled = true\n";
      }
      config.forceReload();
      TEST_CHECK(store.isOpen());
      ui.onBarCloseShortcut(ShortcutEvent{.action = ShortcutAction::Pressed});
      TEST_CHECK(!ui.barOpen());
      ui.setScreenLocked(true);
      ui.setScreenLocked(false);
      ui.onBarOpenShortcut(ShortcutEvent{.action = ShortcutAction::Pressed});
      TEST_CHECK(ui.barOpen());
      ui.shutdown();
      store.close();
      {
        std::ofstream out(dir / "nitinol/config.toml");
        out << "[ii.bar]\nenabled = false\n";
      }
      config.forceReload();
      {
        std::ofstream out(dir / "nitinol/config.toml");
        out << "[ii.bar]\nenabled = true\n";
      }
      config.forceReload();
      ui.onOutputsChanged();
      ui.setScreenLocked(true);
      ui.setScreenLocked(false);
      ui.onBarToggleShortcut(ShortcutEvent{.action = ShortcutAction::Pressed});
      ui.onEndConfigChanged();
      TEST_CHECK(!ui.isVisible());
      TEST_CHECK(!store.isOpen());
      TEST_CHECK(ui.idleInhibitAnchorSurfaces().empty());
    }
    ::unsetenv("NITINOL_CONFIG_HOME");
    ::unsetenv("NITINOL_STATE_HOME");
    ::unsetenv("NITINOL_DATA_HOME");
    ::unsetenv("XDG_CONFIG_DIRS");
    ::unsetenv("XDG_CONFIG_HOME");
    fs::remove_all(dir);
  }

  void iiUiOwnsNothingYet() {
    ii::IiShellUi ui;
    ui.onTopicChanged(ShellTopic::Workspaces);
    ui.onOutputsChanged();
    TEST_CHECK(!ui.isVisible());
    TEST_CHECK(!ui.wantsSecondTicks());
    TEST_CHECK(!ui.onPointerEvent(anyPointerEvent()));
    TEST_CHECK(ui.highestLayerForOutput(nullptr) == LayerShellLayer::Top);
    TEST_CHECK(ui.idleInhibitAnchorSurfaces().empty());
  }

} // namespace

int main() {
  forwardsEventsToEveryMemberInOrder();
  pointerEventStopsAtTheFirstConsumer();
  queriesCombineTheMembersAnswers();
  layerFloorIsTop();
  iiShortcutNamesMatchTheLegacyBar();
  iiUiOwnsNothingYet();
  iiBarStateStaysPutWhileDisabled();
  enabledIiShutdownIsFinal();
  return 0;
}
