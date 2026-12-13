#pragma once

#include "core/timer_manager.h"
#include "ii/bar/app_icon_locator.h"
#include "ii/bar/bar_layout.h"
#include "ii/bar/bar_panel.h"
#include "ii/bar/bar_popups.h"
#include "ii/bar/battery.h"
#include "ii/bar/clock.h"
#include "ii/bar/compositor_feed.h"
#include "ii/bar/compositor_model.h"
#include "ii/bar/feed.h"
#include "ii/bar/left_sidebar_button.h"
#include "ii/bar/media.h"
#include "ii/bar/notif_count.h"
#include "ii/bar/resources.h"
#include "ii/bar/side_area.h"
#include "ii/bar/sys_tray_model.h"
#include "ii/bar/util_buttons.h"
#include "ii/bar/weather.h"
#include "ii/bar/xkb.h"
#include "ii/kit/appearance.h"
#include "ii/legacy_panel_proxy.h"
#include "ii/legacy_state.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>
#include <vector>

class BluetoothService;
class CompositorPlatform;
class INetworkService;
class MprisService;
class PipeWireService;
class PowerProfilesService;
class RenderContext;
class SystemMonitorService;
class TrayService;
class UPowerService;
class WaylandConnection;
struct PointerEvent;

namespace noctalia::core_bridge {
  class WeatherStore;
}

namespace ii::bar {

  // The application's services the widgets read and act through. Any may be null: the widgets that need it then show
  // their default state and their actions do nothing. They must outlive the BarWidgets.
  struct BarWidgetServices {
    UPowerService* upower = nullptr;
    SystemMonitorService* systemMonitor = nullptr;
    // The media widget needs both the player service and the panel proxy (its left click opens the media controls).
    MprisService* mpris = nullptr;
    PipeWireService* audio = nullptr;
    PowerProfilesService* powerProfiles = nullptr;
    const INetworkService* network = nullptr;
    // The Bluetooth adapter and devices the right sidebar button shows.
    const BluetoothService* bluetooth = nullptr;
    // The keyboard layouts; the workspaces and windows come through the CompositorView.
    const CompositorPlatform* keyboard = nullptr;
    // What qs pushes: the notification count and the sidebars' open state.
    LegacyState* legacyState = nullptr;
    // The panels still in qs: the sidebars, the media controls, the on-screen keyboard and the region selector.
    LegacyPanelProxy* panels = nullptr;
    noctalia::core_bridge::WeatherStore* weather = nullptr;
    std::function<bool(const std::vector<std::string>&)> launchWeatherNotification{};
    // The legacy shell's directory (Quickshell.shellPath), where end-4's scripts are; empty when unknown.
    std::string legacyShellDir;
    // The distribution's icon for bar.topLeftIcon "distro" (SystemInfo.distroIcon).
    std::string distroIcon = "linux-symbolic";
    // The system tray, and what writes tray.pinnedItems to end-4's config.json.
    TrayService* tray = nullptr;
    std::function<bool(const std::vector<std::string>&)> setTrayPinnedItems{};
    // Where the hover popups and the tray's popups (overflow, menus, tooltips) open; without both they are not shown.
    WaylandConnection* wayland = nullptr;
    RenderContext* renderContext = nullptr;
  };

  class SysTrayHost;

  // The widgets of one scene (bar_widgets.cpp).
  class BarSceneHub;

  // What changed in the world the widgets show; each scene refreshes the widgets that read it.
  enum class BarEvent : std::uint8_t {
    Power,
    Media,
    Network,
    KeyboardLayout,
    Notifications,
    Sidebars,
    Utilities,
    Weather,
    Audio,
    Bluetooth,
    Gamma,
    Tray,
  };

  // The bar's widgets, placed as BarContent.qml places them, and what feeds them. Hook it to a panel with
  // `panel.setScenePopulator([&](const auto& context) { widgets.populate(context); })` and
  // `panel.setSceneVisibilityObserver([&](const auto& slots, bool hidden) { widgets.setSceneHidden(slots, hidden); })`.
  //
  // Placement (BarContent.qml):
  // - left section: the left sidebar button, screenRounding in, then the active window;
  // - left centre group: resources, then media (which fills the rest);
  // - middle centre group: the workspaces;
  // - right centre group: the clock, the utility buttons, the battery;
  // - right section: the weather in its own group 4 px in from the left, the right sidebar button (keyboard layout,
  //   notification count and network) screenRounding in from the right.
  // The side sections are the scene's side areas: a wheel step there changes the brightness (left, through the legacy
  // shell's `brightness` IPC, which also runs end-4's gamma steps and shows its OSD) or the default output's volume
  // (right, Audio.qml's steps; the legacy OSD follows the change), and a left press there or on the right centre group
  // toggles a sidebar.
  // The shortened forms hide what BarContent.qml hides: the active window and the utility buttons below full width,
  // media, battery and the date in the hella-shortened form, where resources show all three items and fill the group.
  //
  // Each scene gets its own widgets. Data is pushed to them: the compositor snapshot when the application reports a
  // workspace or window change (onCompositorChanged), the clock's text on its own timer, and the other services'
  // changes through the on*Changed calls, which every live scene hears. Resources and media also poll on their own
  // timers, stopped while the scene's bar is hidden (setSceneHidden). The MPRIS player tracker is updated on every
  // player change, even while no widget shows it, so it never misses a player that started playing.
  class BarWidgets {
  public:
    // `view` may be null (no compositor): the workspaces then show an empty group and do nothing when clicked.
    BarWidgets(const kit::Appearance& appearance, CompositorView* view, BarWidgetServices services = {});
    BarWidgets(kit::Appearance&&, CompositorView*, BarWidgetServices = {}) = delete;
    BarWidgets(const kit::Appearance&&, CompositorView*, BarWidgetServices = {}) = delete;
    ~BarWidgets();

    BarWidgets(const BarWidgets&) = delete;
    BarWidgets& operator=(const BarWidgets&) = delete;

    // Reads the widget options out of end-4's config.json (`bar.*`, `time.*`, `battery.low`, `resources.*`,
    // `policies.*`, `sidebar.translator.enable`). True when an option changed, so the scenes have to be laid out
    // again (see setRelayoutRequest).
    bool setConfig(const nlohmann::json& root);

    // Fills a scene on creation and keeps its widgets in line with the options afterwards.
    void populate(const BarPanel::SceneContext& context);
    // The scene's bar slid out of view (auto-hide) or back: its polling widgets stop or resume.
    void setSceneHidden(const BarSlots& slots, bool hidden);
    // Writes the rect of every shown widget of the scene that moved or resized since the last call, as
    // `NITINOL_GEOM <widget> x y w h` on stderr (golden_geometry.h); (originX, originY) is the scene's place on the
    // output. Names: left_sidebar_button, active_window, resources, media, workspaces, clock, util_buttons, battery,
    // weather, sys_tray, right_sidebar_button, xkb, notif_count. For NITINOL_GOLDEN_GEOM=1 runs only.
    void reportGeometry(const BarSlots& slots, float originX, float originY) const;

    // The compositor's workspaces, windows or focus changed.
    void onCompositorChanged();
    // UPower reported a change of the batteries.
    void onPowerChanged();
    // The keyboard layout changed.
    void onKeyboardLayoutChanged();
    // The active link, Wi-Fi radio or signal strength changed.
    void onNetworkChanged();
    // The default audio source's mute or the power profile changed (the utility buttons' symbols).
    void onUtilitiesChanged();
    // The weather store took a new snapshot.
    void onWeatherChanged();
    // The default output's or input's mute changed (the right sidebar button's indicators).
    void onAudioChanged();
    // The Bluetooth adapter or a device's connection changed.
    void onBluetoothChanged();
    // The MPRIS players changed. Called by the service's listener; public for a caller without a service.
    void onMediaChanged();
    // The tray's items or menus changed.
    void onTrayChanged();
    // Pointer events on the tray's popups; true when the event was theirs.
    bool onPointerEvent(const PointerEvent& event);

    // GlobalStates.superDown: after the configured delay the workspaces show their numbers; release hides them.
    void setSuperDown(bool down);
    // GlobalStates.superReleaseMightTrigger: super is about to do something else (the overview), so the numbers stay
    // hidden.
    void setSuperReleaseMightTrigger();

    // Asks for the scenes to be laid out again (they call populate).
    void setRelayoutRequest(std::function<void()> request) { m_relayout = std::move(request); }
    // The workspaces' right-click: GlobalStates.overviewOpen = !overviewOpen.
    void setOnToggleOverview(std::function<void()> action) { m_toggleOverview = std::move(action); }

    [[nodiscard]] CompositorFeed& compositor() noexcept { return m_compositor; }
    [[nodiscard]] ClockSource& clock() noexcept { return m_clock; }
    [[nodiscard]] const WorkspaceOptions& workspaceOptions() const noexcept { return m_options.workspaces; }
    [[nodiscard]] bool superHeld() const noexcept { return m_superHeld; }
    // The scenes listening for service changes.
    [[nodiscard]] std::size_t liveScenes() const noexcept { return m_events.listeners(); }
    [[nodiscard]] SysTrayHost& tray() noexcept { return *m_tray; }
    // The battery, clock, resources and weather hover popups.
    [[nodiscard]] const BarPopups& popups() const noexcept { return *m_popups; }

  private:
    // The options BarContent.qml and its widgets read, as one value so a change is one comparison.
    struct Options {
      WorkspaceOptions workspaces;
      BatteryOptions battery;
      ResourcesOptions resources;
      MediaOptions media;
      NotifCountOptions notifications;
      UtilButtonsOptions utilButtons;
      WeatherOptions weather;
      LeftSidebarButtonOptions leftSidebar;
      TrayOptions tray;
      bool operator==(const Options&) const = default;
    };

    BarSceneHub& build(const BarSlots& slots, wl_output* output);
    void dispatch(BarSceneHub& hub, BarEvent event) const;
    void setSuperHeld(bool held);
    void requestRelayout();
    void publish(BarEvent event);
    void onLegacyStateChanged(LegacyKey key);
    void refreshWeather();
    [[nodiscard]] std::string resolveLeftSidebarIcon() const;
    [[nodiscard]] bool sidebarOpen(LegacyKey key) const;
    void toggleSidebar(LegacyPanel panel) const;
    // Hooks a new scene's side areas and right centre group up to their actions.
    void wireAreas(BarSceneHub& hub, const BarSlots& slots);
    void stepBrightness(ScrollStep step);
    void sendBrightness(ScrollStep step) const;
    void stepVolume(ScrollStep step);

    const kit::Appearance& m_appearance;
    BarWidgetServices m_services;
    CompositorFeed m_compositor;
    ClockSource m_clock;
    AppIconLocator m_icons;
    Options m_options;
    // The file of the left sidebar button's icon; empty when it was not found.
    std::string m_leftSidebarIcon;
    std::unique_ptr<MprisMedia> m_media;
    std::unique_ptr<CompositorXkbSource> m_xkb;
    std::unique_ptr<SystemUtilBackend> m_utilities;
    Feed<BarEvent> m_events;
    std::optional<std::uint64_t> m_mprisListener;
    std::optional<LegacyState::SubscriptionId> m_legacySubscription;
    std::unique_ptr<SysTrayHost> m_tray;
    // bar.autoHide.showWhenPressingSuper.{enable, delay}
    bool m_superEnabled = true;
    int m_superDelayMs = 140;
    bool m_superHeld = false;
    Timer m_superTimer;
    // The side areas' wheel: brightness steps paced (each one is a qs process), the volume's running target, and
    // whether a volume step happened since the last `osdVolume hide`.
    ScrollStepPacer m_brightnessPacer;
    Timer m_brightnessTimer;
    VolumeScrollTarget m_volumeTarget;
    bool m_volumeStepped = false;
    std::function<void()> m_relayout;
    std::function<void()> m_toggleOverview;
    // Shared so a scene that outlives the widgets cannot reach them when it goes away.
    std::shared_ptr<BarPopups> m_popups;
  };

} // namespace ii::bar
