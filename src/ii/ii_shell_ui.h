#pragma once

#include "app/shell_ui.h"
#include "ii/bar/bar_layout.h"
#include "ii/bar/bar_panel.h"
#include "ii/bar/bar_widgets.h"
#include "ii/bar/compositor_feed.h"
#include "ii/kit/appearance.h"
#include "shell/wayland/hyprland/global_shortcut_registry.h"

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

class CompositorPlatform;
class ConfigService;
class GlobalShortcuts;
class INetworkService;
class MprisService;
class PipeWireService;
class PowerProfilesService;
class RenderContext;
class SystemMonitorService;
class TrayService;
class UPowerService;
class WaylandConnection;

namespace noctalia::core_bridge {
  class ConfigStore;
  class WeatherStore;
} // namespace noctalia::core_bridge

namespace ii {

  class LegacyPanelProxy;
  class LegacyState;

  // What the ii UI needs from the application. Everything but `shortcuts` is optional: a null service leaves the
  // part that needs it inert.
  struct IiServices {
    GlobalShortcuts* shortcuts = nullptr;
    // The workspaces and windows the bar shows; the workspace widgets stay empty without it.
    CompositorPlatform* compositor = nullptr;
    WaylandConnection* wayland = nullptr;
    RenderContext* renderContext = nullptr;
    // Nitinol's own configuration: the `[ii.bar] enabled` switch.
    ConfigService* config = nullptr;
    // end-4's config.json, which holds the `bar.*` options.
    noctalia::core_bridge::ConfigStore* endConfig = nullptr;
    // The bar's weather (bar.weather.*), opened with the bar once end-4's config is open.
    noctalia::core_bridge::WeatherStore* endWeather = nullptr;
    // What the bar widgets read; a null one leaves its widgets at their defaults.
    UPowerService* upower = nullptr;
    SystemMonitorService* systemMonitor = nullptr;
    MprisService* mpris = nullptr;
    PipeWireService* audio = nullptr;
    PowerProfilesService* powerProfiles = nullptr;
    const INetworkService* network = nullptr;
    // The state qs pushes and the panels still in qs.
    LegacyState* legacyState = nullptr;
    LegacyPanelProxy* legacyPanels = nullptr;
    // The StatusNotifierItem tray the bar's tray shows.
    TrayService* tray = nullptr;
  };

  // The end-4 "ii" shell UI. It owns the panels that have been ported so far (the bar), each off until its
  // `[ii.<panel>] enabled` switch is set, so Noctalia's own chrome stays in charge by default.
  class IiShellUi final : public ShellUi {
  public:
    // The app id and names Hyprland binds in the end-4 configuration; they must match the original shell exactly.
    static constexpr std::string_view kShortcutAppId = "quickshell";

    struct ShortcutBinding {
      std::string_view name;
      std::string_view description;
      void (IiShellUi::*handler)(const ShortcutEvent&);
    };

    static const std::array<ShortcutBinding, 3> kBindings;

    IiShellUi();
    ~IiShellUi() override;

    // Registers the shortcuts the ii bar owns and, when the bar is enabled, loads the Appearance and the
    // translations and opens end-4's config. Call after the Wayland connection is up; safe on compositors without the
    // protocol (the shortcuts stay inert).
    void initialize(const IiServices& services);

    void registerIpc(IpcService& ipc) override;
    void shutdown() override;
    void onOutputsChanged() override;
    void onTopicChanged(ShellTopic topic) override;
    void onAppearanceChanged() override;
    void requestLayout() override;
    void requestRedraw() override;
    void onSecondTick() override;
    [[nodiscard]] bool wantsSecondTicks() const override;
    bool onPointerEvent(const PointerEvent& event) override;
    [[nodiscard]] bool isVisible() const override;
    [[nodiscard]] LayerShellLayer highestLayerForOutput(wl_output* output) const noexcept override;
    [[nodiscard]] std::vector<wl_surface*> idleInhibitAnchorSurfaces() const override;

    // Bar shortcut hooks (GlobalStates.barOpen). They do nothing while the bar is disabled.
    void onBarToggleShortcut(const ShortcutEvent& event);
    void onBarOpenShortcut(const ShortcutEvent& event);
    void onBarCloseShortcut(const ShortcutEvent& event);

    // GlobalStates.screenLocked: every surface is hidden while the screen is locked.
    void setScreenLocked(bool locked);
    // GlobalStates.superDown: reveals an auto-hidden bar and, after the configured delay, shows the workspace numbers.
    void setSuperDown(bool down);
    // GlobalStates.superReleaseMightTrigger: super is about to open the overview, so the numbers stay hidden.
    void setSuperReleaseMightTrigger();
    // The workspaces' right-click (GlobalStates.overviewOpen toggles); nothing happens until it is set.
    void setOverviewToggle(std::function<void()> toggle);
    // end-4's config.json changed (the application refreshes the ConfigStore and calls this).
    void onEndConfigChanged();
    // The weather store took a new snapshot (the application refreshes it and calls this).
    void onEndWeatherChanged();

    [[nodiscard]] bool barEnabled() const noexcept { return m_barEnabled; }
    [[nodiscard]] bool barOpen() const noexcept { return m_barOpen; }
    [[nodiscard]] bool screenLocked() const noexcept { return m_locked; }

  private:
    void setBarOpen(bool open);
    // Creates or destroys the bar panel to match the switch, and shows or hides it.
    void syncBar();
    void onNitinolConfigReloaded();
    // Loads the Appearance once; the config store is retried separately.
    void ensureKitLoaded();
    void applyEndConfig();
    // Opens the weather store once end-4's config is open, and follows shell.offline_mode.
    void syncWeather();
    void reloadAppearance();
    [[nodiscard]] bar::BarWidgetServices widgetServices();

    IiServices m_services;
    // Declared before the panel: the widgets hold it by reference.
    kit::Appearance m_appearance;
    // Declared before the panel for the same reason: the scenes' widgets read through them.
    std::unique_ptr<bar::PlatformCompositorView> m_compositorView;
    std::unique_ptr<bar::BarWidgets> m_widgets;
    std::function<void()> m_overviewToggle;
    std::unique_ptr<bar::BarPanel> m_bar;
    bar::BarOptions m_barOptions;
    std::string m_language;
    bool m_translationsLoaded = false;
    bool m_kitLoaded = false;
    bool m_shutDown = false;
    bool m_outputsReady = false;
    bool m_barEnabled = false;
    bool m_barOpen = true;
    bool m_locked = false;
    GlobalShortcuts* m_shortcuts = nullptr;
  };

} // namespace ii
