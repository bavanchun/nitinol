#include "ii/ii_shell_ui.h"

#include "config/config_service.h"
#include "core/log.h"
#include "core_bridge/config_store.h"
#include "ii/kit/translation.h"
#include "shell/wayland/hyprland/global_shortcuts.h"

namespace ii {

  namespace {

    constexpr Logger kLog("ii");

  } // namespace

  // The legacy bar relinquishes these names; workspaceNumber remains owned by GlobalStates in qs.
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
      setBarOpen(!m_barOpen);
    }
  }

  void IiShellUi::onBarOpenShortcut(const ShortcutEvent& event) {
    if (event.action == ShortcutAction::Pressed) {
      setBarOpen(true);
    }
  }

  void IiShellUi::onBarCloseShortcut(const ShortcutEvent& event) {
    if (event.action == ShortcutAction::Pressed) {
      setBarOpen(false);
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
  }

  void IiShellUi::onNitinolConfigReloaded() {
    const bool enabled = m_services.config != nullptr && m_services.config->config().ii.bar.enabled;
    if (enabled == m_barEnabled) {
      return;
    }
    m_barEnabled = enabled;
    kLog.info("ii bar {}", enabled ? "enabled" : "disabled");
    syncBar();
  }

  void IiShellUi::ensureKitLoaded() {
    if (m_kitLoaded) {
      return;
    }
    m_kitLoaded = true;
    m_appearance = kit::Appearance::load();
    if (m_services.endConfig != nullptr) {
      // Opening is a no-op when already open; a failure is logged and leaves the defaults.
      (void)m_services.endConfig->open();
    }
  }

  void IiShellUi::applyEndConfig() {
    const auto* store = m_services.endConfig;
    const bool open = store != nullptr && store->isOpen();
    m_barOptions = open ? bar::BarOptions::fromJson(store->json()) : bar::BarOptions{};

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
      }
    }
  }

  void IiShellUi::onEndConfigChanged() {
    if (m_bar != nullptr) {
      applyEndConfig();
    }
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
    const bool runnable = m_barEnabled && m_services.wayland != nullptr && m_services.renderContext != nullptr;
    if (!runnable) {
      m_bar.reset();
      return;
    }
    if (m_bar == nullptr) {
      ensureKitLoaded();
      m_bar = std::make_unique<bar::BarPanel>(*m_services.wayland, m_services.renderContext, m_appearance);
      // Brings in the options, and the translations the widgets will use, before the first surface.
      applyEndConfig();
    }
    m_bar->setActive(m_barOpen && !m_locked);
    m_bar->syncOutputs();
  }

  void IiShellUi::registerIpc(IpcService& /*ipc*/) {}

  void IiShellUi::shutdown() {
    m_bar.reset();
    if (m_shortcuts == nullptr) {
      return;
    }
    for (const auto& binding : kBindings) {
      m_shortcuts->unregisterShortcut(kShortcutAppId, binding.name);
    }
    m_shortcuts = nullptr;
  }

  void IiShellUi::onOutputsChanged() {
    if (m_bar != nullptr) {
      m_bar->syncOutputs();
    }
  }

  void IiShellUi::onTopicChanged(ShellTopic /*topic*/) {}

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

  bool IiShellUi::onPointerEvent(const PointerEvent& event) { return m_bar != nullptr && m_bar->onPointerEvent(event); }

  bool IiShellUi::isVisible() const { return m_bar != nullptr && m_bar->hasSurfaces(); }

  LayerShellLayer IiShellUi::highestLayerForOutput(wl_output* /*output*/) const noexcept {
    return LayerShellLayer::Top;
  }

  std::vector<wl_surface*> IiShellUi::idleInhibitAnchorSurfaces() const {
    return m_bar != nullptr ? m_bar->surfaces() : std::vector<wl_surface*>{};
  }

} // namespace ii
