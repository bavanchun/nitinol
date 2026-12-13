#include "ii/ii_shell_ui.h"

#include "compositors/compositor_platform.h"
#include "config/config_service.h"
#include "core/deferred_call.h"
#include "core/log.h"
#include "core_bridge/config_store.h"
#include "core_bridge/weather_store.h"
#include "ii/bar/golden_geometry.h"
#include "ii/kit/translation.h"
#include "ii/legacy_panel_proxy.h"
#include "shell/wayland/hyprland/global_shortcuts.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <utility>

namespace ii {

  namespace {

    constexpr Logger kLog("ii");

    // SystemInfo.qml reads /etc/os-release once at startup.
    std::string readDistroIcon() {
      std::ifstream file("/etc/os-release");
      if (!file) {
        return bar::distroIconFromOsRelease({});
      }
      std::ostringstream text;
      text << file.rdbuf();
      return bar::distroIconFromOsRelease(text.str());
    }

  } // namespace

  // The legacy bar relinquishes these names; workspaceNumber remains owned by GlobalStates in qs, which pushes the
  // resulting superDown. Hyprland delivers a shortcut to every client that registered its name, so a name held by
  // both processes would act twice per key press.
  const std::array<IiShellUi::ShortcutBinding, 3> IiShellUi::kBindings{{
      {"barToggle", "Toggles bar on press", &IiShellUi::onBarToggleShortcut},
      {"barOpen", "Opens bar on press", &IiShellUi::onBarOpenShortcut},
      {"barClose", "Closes bar on press", &IiShellUi::onBarCloseShortcut},
  }};

  IiShellUi::IiShellUi() = default;

  IiShellUi::~IiShellUi() = default;

  void IiShellUi::initialize(const IiServices& services) {
    m_services = services;
    if (m_services.config != nullptr) {
      m_barEnabled = m_services.config->config().ii.bar.enabled;
      m_services.config->addReloadCallback([this] { onNitinolConfigReloaded(); }, "ii-bar");
    }
    if (auto* state = m_services.legacyState; state != nullptr) {
      m_legacyLocked = state->screenLocked();
      m_legacySubscription = state->subscribe([this](LegacyKey key) { onLegacyStateChanged(key); });
    }
    syncBarActionHandler();
    syncBar();

    m_shortcuts = services.shortcuts;
    if (m_shortcuts == nullptr) {
      return;
    }
    for (const auto& binding : kBindings) {
      // Local validation failures are logged by GlobalShortcuts.
      (void)m_shortcuts->registerShortcut(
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
      onBarAction(LegacyBarAction::Toggle);
    }
  }

  void IiShellUi::onBarOpenShortcut(const ShortcutEvent& event) {
    if (event.action == ShortcutAction::Pressed) {
      onBarAction(LegacyBarAction::Open);
    }
  }

  void IiShellUi::onBarCloseShortcut(const ShortcutEvent& event) {
    if (event.action == ShortcutAction::Pressed) {
      onBarAction(LegacyBarAction::Close);
    }
  }

  void IiShellUi::onBarAction(LegacyBarAction action) {
    switch (action) {
    case LegacyBarAction::Toggle:
      setBarOpen(!m_barOpen);
      return;
    case LegacyBarAction::Open:
      setBarOpen(true);
      return;
    case LegacyBarAction::Close:
      setBarOpen(false);
      return;
    }
  }

  void IiShellUi::syncBarActionHandler() {
    auto* state = m_services.legacyState;
    const bool serve = state != nullptr && m_barEnabled && !m_shutDown;
    if (state == nullptr || serve == m_barActionHandlerSet) {
      return;
    }
    m_barActionHandlerSet = serve;
    state->setBarActionHandler(
        serve ? LegacyState::BarActionHandler([this](LegacyBarAction action) { onBarAction(action); }) : nullptr
    );
  }

  void IiShellUi::onLegacyStateChanged(LegacyKey key) {
    const auto& state = *m_services.legacyState;
    switch (key) {
    case LegacyKey::ScreenLocked:
      if (state.screenLocked() != m_legacyLocked) {
        m_legacyLocked = state.screenLocked();
        syncBar();
      }
      return;
    case LegacyKey::SuperDown:
      setSuperDown(state.superDown());
      return;
    case LegacyKey::SuperReleaseMightTrigger:
      // Workspaces.qml stops its timer on any change of the flag, not only when it turns true.
      setSuperReleaseMightTrigger();
      return;
    default:
      return;
    }
  }

  void IiShellUi::setBarOpen(bool open) {
    if (!m_barEnabled) {
      kLog.debug("bar shortcut ignored: [ii.bar] is not enabled");
      return;
    }
    m_barOpen = open;
    syncBar();
  }

  void IiShellUi::setScreenLocked(bool locked) {
    if (m_locked == locked) {
      return;
    }
    m_locked = locked;
    syncBar();
  }

  void IiShellUi::setSuperDown(bool down) {
    if (m_bar != nullptr) {
      m_bar->setSuperDown(down);
    }
    if (m_widgets != nullptr) {
      m_widgets->setSuperDown(down);
    }
  }

  void IiShellUi::setSuperReleaseMightTrigger() {
    if (m_widgets != nullptr) {
      m_widgets->setSuperReleaseMightTrigger();
    }
  }

  void IiShellUi::toggleOverview() {
    if (m_services.legacyPanels != nullptr) {
      // A launch failure is logged by the proxy.
      (void)m_services.legacyPanels->request(LegacyPanel::Search, PanelIntent::Toggle);
    }
  }

  void IiShellUi::onNitinolConfigReloaded() {
    // shell.offline_mode may have changed.
    syncWeather();
    const bool enabled = m_services.config != nullptr && m_services.config->config().ii.bar.enabled;
    if (enabled == m_barEnabled) {
      return;
    }
    m_barEnabled = enabled;
    kLog.info("ii bar {}", enabled ? "enabled" : "disabled");
    syncBarActionHandler();
    syncBar();
  }

  void IiShellUi::ensureKitLoaded() {
    if (m_kitLoaded) {
      return;
    }
    m_kitLoaded = true;
    m_appearance = kit::Appearance::load();
  }

  void IiShellUi::applyEndConfig() {
    auto* store = m_services.endConfig;
    if (store != nullptr && !store->isOpen()) {
      (void)store->open();
    }
    const bool open = store != nullptr && store->isOpen();
    syncWeather();
    m_barOptions = open ? bar::BarOptions::fromJson(store->json()) : bar::BarOptions{};
    const bool widgetsChanged =
        m_widgets != nullptr && m_widgets->setConfig(open ? store->json() : nlohmann::json::object());

    const std::string language = open ? store->value<std::string>("/language/ui", "auto") : std::string("auto");
    const bool languageChanged = !m_translationsLoaded || language != m_language;
    if (languageChanged) {
      m_language = language;
      m_translationsLoaded = true;
      kit::Translation::instance().init(m_language);
    }

    if (m_bar != nullptr) {
      m_bar->setOptions(m_barOptions);
      if (languageChanged) {
        // The strings are baked into the widgets.
        m_bar->dropScenes();
        m_bar->rebuild();
      } else if (widgetsChanged) {
        m_bar->rebuild();
      }
    }
  }

  void IiShellUi::onEndConfigChanged() {
    if (m_bar != nullptr) {
      applyEndConfig();
    }
  }

  void IiShellUi::onEndWeatherChanged() {
    if (m_widgets != nullptr) {
      m_widgets->onWeatherChanged();
    }
  }

  void IiShellUi::syncWeather() {
    auto* weather = m_services.endWeather;
    if (weather == nullptr) {
      return;
    }
    const bool offline = m_services.config != nullptr && m_services.config->config().shell.offlineMode;
    if (m_bar == nullptr) {
      weather->close();
      return;
    }
    // The weather service follows the config service, so it can only start once end-4's config is open.
    if (m_services.endConfig == nullptr || !m_services.endConfig->isOpen()) {
      return;
    }
    if (weather->isOpen()) {
      (void)weather->setPolicy({}, offline);
    } else if (weather->open({}, offline) && m_widgets != nullptr) {
      m_widgets->onWeatherChanged();
    }
  }

  bar::BarWidgetServices IiShellUi::widgetServices() {
    bar::BarWidgetServices services{
        .upower = m_services.upower,
        .systemMonitor = m_services.systemMonitor,
        .mpris = m_services.mpris,
        .audio = m_services.audio,
        .powerProfiles = m_services.powerProfiles,
        .network = m_services.network,
        .bluetooth = m_services.bluetooth,
        .keyboard = m_services.compositor,
        .legacyState = m_services.legacyState,
        .panels = m_services.legacyPanels,
        .weather = m_services.endWeather,
        .legacyShellDir = {},
        .distroIcon = readDistroIcon(),
        .wayland = m_services.wayland,
        .renderContext = m_services.renderContext,
    };
    services.tray = m_services.tray;
    services.setTrayPinnedItems = [this](const std::vector<std::string>& pinned) {
      auto* store = m_services.endConfig;
      if (store == nullptr || !store->isOpen()) {
        return false;
      }
      if (const int result = store->set("tray.pinnedItems", nlohmann::json(pinned)); result != 0) {
        kLog.warn("could not write tray.pinnedItems: {}", std::strerror(-result));
        return false;
      }
      // The store's snapshot holds the new list already. The widgets follow on the next turn: the menu that asked is
      // still handling its click.
      DeferredCall::callLater([this] { onEndConfigChanged(); });
      return true;
    };
    if (m_services.legacyPanels != nullptr) {
      services.legacyShellDir =
          bar::quickshellConfigDir(
              m_services.legacyPanels->config(), std::getenv("XDG_CONFIG_HOME"), std::getenv("HOME")
          )
              .string();
    }
    return services;
  }

  void IiShellUi::reloadAppearance() {
    if (!m_kitLoaded) {
      return;
    }
    // The widgets hold the Appearance by reference and do not rebind, so they go before it changes.
    if (m_bar != nullptr) {
      m_bar->dropScenes();
    }
    m_appearance = kit::Appearance::load();
    if (m_bar != nullptr) {
      m_bar->rebuild();
    }
  }

  void IiShellUi::syncBar() {
    const bool runnable = !m_shutDown
        && m_outputsReady
        && m_barEnabled
        && m_services.wayland != nullptr
        && m_services.renderContext != nullptr;
    if (!runnable) {
      // The scenes go first: their widgets listen to the feeds the controller owns.
      m_bar.reset();
      m_widgets.reset();
      m_compositorView.reset();
      syncWeather();
      return;
    }
    if (m_bar == nullptr) {
      ensureKitLoaded();
      if (m_services.compositor != nullptr) {
        m_compositorView = std::make_unique<bar::PlatformCompositorView>(*m_services.compositor);
      }
      m_widgets = std::make_unique<bar::BarWidgets>(m_appearance, m_compositorView.get(), widgetServices());
      m_widgets->setOnToggleOverview([this] { toggleOverview(); });
      m_widgets->setRelayoutRequest([this] {
        if (m_bar != nullptr) {
          m_bar->rebuild();
        }
      });
      m_bar = std::make_unique<bar::BarPanel>(*m_services.wayland, m_services.renderContext, m_appearance);
      m_bar->setScenePopulator([this](const bar::BarPanel::SceneContext& context) { m_widgets->populate(context); });
      m_bar->setSceneVisibilityObserver([this](const bar::BarSlots& slots, bool hidden) {
        m_widgets->setSceneHidden(slots, hidden);
      });
      if (bar::goldenGeometryEnabled()) {
        m_bar->setSceneGeometryObserver([this](const bar::BarSlots& slots, float originX, float originY) {
          m_widgets->reportGeometry(slots, originX, originY);
        });
      }
      // Brings in the options, and the translations the widgets will use, before the first surface.
      applyEndConfig();
    }
    m_bar->setActive(m_barOpen && !screenLocked());
    m_bar->syncOutputs();
  }

  void IiShellUi::registerIpc(IpcService& /*ipc*/) {}

  void IiShellUi::shutdown() {
    m_shutDown = true;
    m_bar.reset();
    m_widgets.reset();
    m_compositorView.reset();
    syncWeather();
    syncBarActionHandler();
    if (m_legacySubscription != 0) {
      m_services.legacyState->unsubscribe(std::exchange(m_legacySubscription, 0));
    }
    if (m_shortcuts == nullptr) {
      return;
    }
    for (const auto& binding : kBindings) {
      m_shortcuts->unregisterShortcut(kShortcutAppId, binding.name);
    }
    m_shortcuts = nullptr;
  }

  void IiShellUi::onOutputsChanged() {
    m_outputsReady = true;
    syncBar();
  }

  void IiShellUi::onTopicChanged(ShellTopic topic) {
    if (m_widgets == nullptr) {
      return;
    }
    switch (topic) {
    case ShellTopic::Workspaces:
    case ShellTopic::Toplevels:
      m_widgets->onCompositorChanged();
      return;
    case ShellTopic::Power:
      m_widgets->onPowerChanged();
      return;
    case ShellTopic::Network:
      m_widgets->onNetworkChanged();
      return;
    case ShellTopic::KeyboardLayout:
      m_widgets->onKeyboardLayoutChanged();
      return;
    case ShellTopic::Audio:
      m_widgets->onAudioChanged();
      m_widgets->onUtilitiesChanged();
      return;
    case ShellTopic::PowerProfile:
      m_widgets->onUtilitiesChanged();
      return;
    case ShellTopic::Bluetooth:
      m_widgets->onBluetoothChanged();
      return;
    case ShellTopic::Tray:
      m_widgets->onTrayChanged();
      return;
    default:
      // MPRIS reaches the widgets through the service's own listener; the notification count and the sidebars
      // through the legacy state.
      return;
    }
  }

  void IiShellUi::onAppearanceChanged() { reloadAppearance(); }

  void IiShellUi::requestLayout() {
    if (m_bar != nullptr) {
      m_bar->requestLayout();
    }
  }

  void IiShellUi::requestRedraw() {
    if (m_bar != nullptr) {
      m_bar->requestRedraw();
    }
  }

  void IiShellUi::onSecondTick() {}

  bool IiShellUi::wantsSecondTicks() const { return false; }

  bool IiShellUi::onPointerEvent(const PointerEvent& event) {
    // The tray's popups first: they are not the bar's surfaces.
    if (m_widgets != nullptr && m_widgets->onPointerEvent(event)) {
      return true;
    }
    return m_bar != nullptr && m_bar->onPointerEvent(event);
  }

  bool IiShellUi::isVisible() const { return m_bar != nullptr && m_bar->hasSurfaces(); }

  LayerShellLayer IiShellUi::highestLayerForOutput(wl_output* /*output*/) const noexcept {
    return LayerShellLayer::Top;
  }

  std::vector<wl_surface*> IiShellUi::idleInhibitAnchorSurfaces() const {
    return m_bar != nullptr ? m_bar->surfaces() : std::vector<wl_surface*>{};
  }

} // namespace ii
