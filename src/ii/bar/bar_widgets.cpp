#include "ii/bar/bar_widgets.h"

#include "compositors/compositor_platform.h"
#include "core/log.h"
#include "core_bridge/weather_store.h"
#include "dbus/bluetooth/bluetooth_service.h"
#include "dbus/mpris/mpris_service.h"
#include "dbus/network/inetwork_service.h"
#include "ii/bar/active_window.h"
#include "ii/bar/golden_geometry.h"
#include "ii/bar/right_sidebar_button.h"
#include "ii/bar/sys_tray.h"
#include "ii/bar/sys_tray_host.h"
#include "ii/bar/workspaces.h"
#include "ii/kit/bar_group.h"
#include "ii/kit/tokens.h"
#include "ii/kit/translation.h"
#include "pipewire/pipewire_service.h"
#include "system/process.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <linux/input-event-codes.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <utility>
#include <vector>

namespace ii::bar {

  namespace {

    constexpr Logger kLog("ii-bar");

    // Appearance.rounding.screenRounding: the side sections' margins at the screen's edges.
    constexpr float kScreenRounding = static_cast<float>(tokens::rounding::screenRounding);
    // BarContent.qml's weather Loader: Layout.leftMargin.
    constexpr float kWeatherMargin = 4.0F;
    // BarContent.qml's right section RowLayout: spacing (between the right sidebar button and the tray).
    constexpr float kRightSectionSpacing = 5.0F;

    template <typename Widget> Widget* findIn(const std::vector<std::unique_ptr<Node>>& nodes) {
      for (const auto& node : nodes) {
        if (auto* widget = dynamic_cast<Widget*>(node.get()); widget != nullptr) {
          return widget;
        }
      }
      return nullptr;
    }

    template <typename Widget> Widget* addTo(Node& parent, std::unique_ptr<Widget> widget) {
      return static_cast<Widget*>(parent.addChild(std::move(widget)));
    }

    template <typename Widget> Widget* addTo(kit::BarGroup& group, std::unique_ptr<Widget> widget) {
      return static_cast<Widget*>(group.addItem(std::move(widget)));
    }

    // BarContent.qml's right section, a right-to-left RowLayout: the right sidebar button at the right end,
    // screenRounding in, and the weather group at the left end, 4 px in, both centred on the bar. It fills the slot it
    // is in. The tray sits 5 px left of the button and fills the bar's height.
    class RightSection final : public Node {
    public:
      RightSection(
          std::unique_ptr<kit::BarGroup> weather, std::unique_ptr<RightSidebarButton> button,
          std::unique_ptr<SysTray> tray
      ) {
        m_weather = addTo(*this, std::move(weather));
        m_button = addTo(*this, std::move(button));
        m_tray = addTo(*this, std::move(tray));
      }

      [[nodiscard]] kit::BarGroup& weather() const noexcept { return *m_weather; }
      [[nodiscard]] RightSidebarButton& button() const noexcept { return *m_button; }
      [[nodiscard]] SysTray& tray() const noexcept { return *m_tray; }

    protected:
      void doLayout(Renderer& renderer) override {
        const Node* slot = parent();
        const float width = slot != nullptr ? slot->width() : 0.0F;
        const float height = slot != nullptr ? slot->height() : tokens::sizes::baseBarHeight;
        setPosition(0.0F, 0.0F);
        setSize(width, height);
        const auto unconstrained = LayoutConstraints::unconstrained();
        float trayRight = width;
        if (m_button->visible()) {
          const LayoutSize size = m_button->measure(renderer, unconstrained);
          m_button->arrange(
              renderer,
              LayoutRect{
                  .x = width - kScreenRounding - size.width,
                  .y = (height - size.height) / 2.0F,
                  .width = size.width,
                  .height = size.height,
              }
          );
          trayRight = m_button->x() - kRightSectionSpacing;
        }
        if (m_tray->visible()) {
          const LayoutSize size = m_tray->measure(renderer, unconstrained);
          m_tray->arrange(
              renderer, LayoutRect{.x = trayRight - size.width, .y = 0.0F, .width = size.width, .height = height}
          );
        }
        if (m_weather->visible()) {
          const LayoutSize size = m_weather->measure(renderer, unconstrained);
          m_weather->arrange(
              renderer,
              LayoutRect{
                  .x = kWeatherMargin,
                  .y = (height - size.height) / 2.0F,
                  .width = size.width,
                  .height = size.height,
              }
          );
        }
      }

    private:
      kit::BarGroup* m_weather = nullptr;
      RightSidebarButton* m_button = nullptr;
      SysTray* m_tray = nullptr;
    };

  } // namespace

  // The widgets of one scene, and its subscription to the service changes. It lives in the scene (an invisible child
  // of the left section), so the subscription ends with the scene.
  class BarSceneHub final : public Node {
  public:
    BarSceneHub() {
      setVisible(false);
      setParticipatesInLayout(false);
      setHitTestVisible(false);
    }
    ~BarSceneHub() override {
      if (onDestroyed) {
        onDestroyed();
      }
    }
    BarSceneHub(const BarSceneHub&) = delete;
    BarSceneHub& operator=(const BarSceneHub&) = delete;

    LeftSidebarButton* leftButton = nullptr;
    ActiveWindow* activeWindow = nullptr;
    ResourcesWidget* resources = nullptr;
    MediaWidget* media = nullptr;
    Workspaces* workspaces = nullptr;
    ClockWidget* clock = nullptr;
    UtilButtons* utilButtons = nullptr;
    BatteryWidget* battery = nullptr;
    kit::BarGroup* weatherGroup = nullptr;
    WeatherBar* weather = nullptr;
    RightSidebarButton* rightButton = nullptr;
    SideArea* leftArea = nullptr;
    SideArea* rightArea = nullptr;
    SysTray* sysTray = nullptr;
    // The widget rects last written for the golden captures (NITINOL_GOLDEN_GEOM=1 only).
    GoldenGeometryLog geometry;
    Feed<BarEvent>::Subscription subscription;
    // Where this scene's popups open, from its last populate.
    BarPopupFrame popupFrame;
    std::function<void()> onDestroyed;
  };

  BarWidgets::BarWidgets(const kit::Appearance& appearance, CompositorView* view, BarWidgetServices services)
      : m_appearance(appearance), m_services(std::move(services)), m_compositor(view) {
    if (m_services.mpris != nullptr && m_services.panels != nullptr) {
      m_media = std::make_unique<MprisMedia>(*m_services.mpris, *m_services.panels);
      m_mprisListener = m_services.mpris->addChangeListener([this] { onMediaChanged(); });
    }
    if (m_services.keyboard != nullptr) {
      m_xkb = std::make_unique<CompositorXkbSource>(*m_services.keyboard);
    }
    m_utilities = std::make_unique<SystemUtilBackend>(
        SystemUtilBackend::serviceFor(
            m_services.panels, m_services.audio, m_services.powerProfiles,
            [this] { return m_appearance.m3colors().darkmode; }
        ),
        m_services.legacyShellDir
    );
    if (m_services.legacyState != nullptr) {
      m_legacySubscription = m_services.legacyState->subscribe([this](LegacyKey key) { onLegacyStateChanged(key); });
    }
    m_leftSidebarIcon = resolveLeftSidebarIcon();
    m_tray = std::make_unique<SysTrayHost>(
        m_appearance, SysTrayHost::serviceFor(m_services.tray, m_services.setTrayPinnedItems), m_services.wayland,
        m_services.renderContext
    );
    m_tray->setOnIconsChanged([this] { publish(BarEvent::Tray); });
    m_popups = std::make_shared<BarPopups>(
        m_appearance, m_services.wayland, m_services.renderContext,
        BarPopupSources::fromServices(m_services.upower, m_services.systemMonitor, m_services.weather)
    );
  }

  BarWidgets::~BarWidgets() {
    if (m_mprisListener.has_value() && m_services.mpris != nullptr) {
      m_services.mpris->removeChangeListener(*m_mprisListener);
    }
    if (m_legacySubscription.has_value() && m_services.legacyState != nullptr) {
      m_services.legacyState->unsubscribe(*m_legacySubscription);
    }
  }

  bool BarWidgets::setConfig(const nlohmann::json& root) {
    const BarOptions bar = BarOptions::fromJson(root);
    const Options next{
        .workspaces = WorkspaceOptions::fromJson(root),
        .battery = BatteryOptions::fromJson(root),
        .resources = ResourcesOptions::fromJson(root),
        .media = MediaOptions::fromJson(root),
        .notifications = NotifCountOptions::fromJson(root),
        .utilButtons = UtilButtonsOptions::fromJson(root),
        .weather = WeatherOptions::fromJson(root),
        .leftSidebar = LeftSidebarButtonOptions::fromJson(root),
        .tray = TrayOptions::fromJson(root),
    };

    m_clock.setOptions(ClockOptions::fromJson(root));
    m_popups->setOptions(BarPopupOptions::fromJson(root));
    m_superEnabled = bar.autoHide.showWhenPressingSuper;
    m_superDelayMs = bar.autoHide.superDelayMs;
    if (!m_superEnabled) {
      m_superTimer.stop();
      setSuperHeld(false);
    }

    const bool changed = !(next == m_options);
    const bool iconChanged = !(next.leftSidebar == m_options.leftSidebar);
    m_options = next;
    m_tray->setOptions(m_options.tray);
    if (iconChanged) {
      m_leftSidebarIcon = resolveLeftSidebarIcon();
    }
    return changed;
  }

  std::string BarWidgets::resolveLeftSidebarIcon() const {
    const std::string name = leftSidebarIconName(m_options.leftSidebar, m_services.distroIcon);
    const std::filesystem::path path = findBarIcon(name, defaultBarIconDirectories());
    if (path.empty()) {
      kLog.warn("bar icon {} not found", name);
    }
    return path.string();
  }

  BarSceneHub& BarWidgets::build(const BarSlots& slots, wl_output* output) {
    const kit::Appearance& appearance = m_appearance;
    auto* hub = addTo(*slots.left, std::make_unique<BarSceneHub>());

    // The left section.
    hub->leftButton =
        addTo(*slots.left, std::make_unique<LeftSidebarButton>(appearance, m_options.leftSidebar, m_leftSidebarIcon));
    hub->leftButton->setOnToggle([this] { toggleSidebar(LegacyPanel::SidebarLeft); });
    hub->leftButton->setOpen(sidebarOpen(LegacyKey::SidebarLeftOpen));
    hub->activeWindow = addTo(*slots.left, std::make_unique<ActiveWindow>(appearance, m_compositor, output));

    // The left centre group.
    hub->resources =
        addTo(*slots.leftCenter, std::make_unique<ResourcesWidget>(appearance, m_options.resources, [this] {
          return ResourcesData{
              .reading = resourceReadingFrom(m_services.systemMonitor).value_or(ResourceReading{}),
              .mediaTitle = m_media != nullptr ? m_media->trackTitle() : std::nullopt,
          };
        }));
    hub->media = addTo(
        *slots.leftCenter,
        std::make_unique<MediaWidget>(
            appearance, m_options.media, m_media != nullptr ? m_media->backend() : MediaBackend{}
        )
    );

    // The middle group.
    hub->workspaces = addTo(
        *slots.middleCenter,
        std::make_unique<Workspaces>(
            appearance, m_compositor, output, m_options.workspaces,
            [this](const std::string& appId, int size) { return m_icons.pathFor(appId, size); }
        )
    );

    // The right centre group.
    hub->clock = addTo(*slots.rightCenter, std::make_unique<ClockWidget>(appearance, m_clock));
    hub->utilButtons = addTo(
        *slots.rightCenter, std::make_unique<UtilButtons>(appearance, m_options.utilButtons, m_utilities->backend())
    );
    hub->battery = addTo(*slots.rightCenter, std::make_unique<BatteryWidget>(appearance, m_options.battery, [this] {
      return m_services.upower != nullptr ? batteryReadingFrom(*m_services.upower) : BatteryReading{};
    }));

    // The right section.
    auto weatherGroup = std::make_unique<kit::BarGroup>(appearance);
    hub->weather = addTo(*weatherGroup, std::make_unique<WeatherBar>(appearance, m_options.weather, [this] {
      return m_services.weather != nullptr ? weatherReadingFrom(*m_services.weather) : WeatherReading{};
    }));
    hub->weather->setOnRefresh([this] { refreshWeather(); });
    auto rightButton = std::make_unique<RightSidebarButton>(
        appearance,
        std::make_unique<XkbIndicator>(appearance, [this] { return m_xkb != nullptr ? m_xkb->read() : XkbState{}; }),
        std::make_unique<NotifCount>(appearance, m_options.notifications, [this] {
          return m_services.legacyState != nullptr ? notifStateFrom(*m_services.legacyState) : NotifState{};
        })
    );
    rightButton->setOnToggle([this] { toggleSidebar(LegacyPanel::SidebarRight); });
    rightButton->setOpen(sidebarOpen(LegacyKey::SidebarRightOpen));
    auto tray = std::make_unique<SysTray>(appearance, *m_tray, [this] { return m_tray->items(); });
    auto* section = addTo(
        *slots.right, std::make_unique<RightSection>(std::move(weatherGroup), std::move(rightButton), std::move(tray))
    );
    hub->weatherGroup = &section->weather();
    hub->rightButton = &section->button();
    hub->sysTray = &section->tray();
    dispatch(*hub, BarEvent::Network);
    wireAreas(*hub, slots);
    dispatch(*hub, BarEvent::Audio);
    dispatch(*hub, BarEvent::Bluetooth);
    dispatch(*hub, BarEvent::Gamma);

    // The popups. The scene may outlive the widgets, so it reaches the popups only while they exist.
    const std::weak_ptr<BarPopups> popups = m_popups;
    const auto popupHook = [popups, hub](BarPopupKind kind, const Node& widget) {
      return [popups, hub, kind, &widget](bool containsMouse) {
        if (const auto live = popups.lock(); live != nullptr) {
          live->setContainsMouse(kind, hub, hub->popupFrame, widget, containsMouse);
        }
      };
    };
    hub->battery->setOnContainsMouseChanged(popupHook(BarPopupKind::Battery, *hub->battery));
    hub->clock->setOnContainsMouseChanged(popupHook(BarPopupKind::Clock, *hub->clock));
    hub->resources->setOnContainsMouseChanged(popupHook(BarPopupKind::Resources, *hub->resources));
    hub->weather->setOnContainsMouseChanged(popupHook(BarPopupKind::Weather, *hub->weather));
    hub->onDestroyed = [popups, hub] {
      if (const auto live = popups.lock(); live != nullptr) {
        live->closeOwnedBy(hub);
      }
    };

    hub->subscription = m_events.subscribe([this, hub](const BarEvent& event) { dispatch(*hub, event); });
    return *hub;
  }

  void BarWidgets::populate(const BarPanel::SceneContext& context) {
    const BarSlots& slots = context.slots;
    BarSceneHub* hub = findIn<BarSceneHub>(slots.left->children());
    if (hub == nullptr) {
      hub = &build(slots, context.output);
    }

    const ShortenedForm form = shortenedFormFor(context.outputWidth);
    const bool verbose = context.options.verbose;
    const float barHeight = metricsFor(context.options).barHeight;

    // Left: the sidebar button screenRounding in; the active window 10 px after it, or after the rounding without it.
    hub->leftButton->setOptions(m_options.leftSidebar, m_leftSidebarIcon);
    hub->leftButton->setPosition(kScreenRounding, (barHeight - LeftSidebarButton::kSize) / 2.0F);
    hub->activeWindow->setLeftMargin(
        ActiveWindow::kLeftMargin + kScreenRounding + (hub->leftButton->shown() ? LeftSidebarButton::kSize : 0.0F)
    );
    hub->activeWindow->setShown(form == ShortenedForm::None);

    hub->resources->setOptions(m_options.resources);
    hub->resources->setShortenedForm(form);
    hub->media->setOptions(m_options.media);
    hub->media->setShortenedForm(form);

    hub->workspaces->setOptions(m_options.workspaces);
    hub->workspaces->setSuperHeld(m_superHeld);
    hub->workspaces->setOnToggleOverview(m_toggleOverview);

    hub->clock->setShowDate(verbose && form != ShortenedForm::HellaShortened);
    hub->clock->setHoverPopup(m_popups->options().hover);
    hub->popupFrame = m_popups->frameFor(context.output, context.options, context.outputWidth);
    hub->utilButtons->setOptions(m_options.utilButtons);
    hub->utilButtons->setVisible(verbose && form == ShortenedForm::None);
    hub->battery->setOptions(m_options.battery);
    hub->battery->setShortenedForm(form);

    hub->weatherGroup->setVisible(m_options.weather.enable);
    hub->weatherGroup->setBorderless(context.options.borderless);
    hub->weather->setOptions(m_options.weather);
    hub->rightButton->notifications().setOptions(m_options.notifications);
    hub->rightButton->indicatorsChanged();
    m_tray->setBarOptions(context.options);
    hub->sysTray->setOptions(m_options.tray, context.options.bottom);
    hub->sysTray->setVisible(form == ShortenedForm::None);
  }

  void BarWidgets::setSceneHidden(const BarSlots& slots, bool hidden) {
    if (slots.left == nullptr) {
      return;
    }
    if (BarSceneHub* hub = findIn<BarSceneHub>(slots.left->children()); hub != nullptr) {
      hub->resources->setPollingEnabled(!hidden);
      hub->media->setPollingEnabled(!hidden);
    }
  }

  void BarWidgets::reportGeometry(const BarSlots& slots, float originX, float originY) const {
    if (slots.left == nullptr) {
      return;
    }
    BarSceneHub* hub = findIn<BarSceneHub>(slots.left->children());
    if (hub == nullptr) {
      return;
    }
    RightSidebarButton* right = hub->rightButton;
    // Resources.qml, ClockWidget.qml and BatteryIndicator.qml are as tall as the bar.
    constexpr float kQmlWidgetHeight = tokens::sizes::baseBarHeight;
    const std::array<GoldenGeometryLog::Item, 13> items{{
        {.name = "left_sidebar_button", .node = hub->leftButton},
        {.name = "active_window", .node = hub->activeWindow},
        {.name = "resources", .node = hub->resources, .height = kQmlWidgetHeight},
        {.name = "media", .node = hub->media},
        {.name = "workspaces", .node = hub->workspaces},
        {.name = "clock", .node = hub->clock, .height = kQmlWidgetHeight},
        {.name = "util_buttons", .node = hub->utilButtons},
        {.name = "battery", .node = hub->battery, .height = kQmlWidgetHeight},
        {.name = "weather", .node = hub->weather},
        {.name = "sys_tray", .node = hub->sysTray},
        {.name = "right_sidebar_button", .node = right},
        {.name = "xkb", .node = right != nullptr ? &right->xkb() : nullptr},
        {.name = "notif_count", .node = right != nullptr ? &right->notifications() : nullptr},
    }};
    hub->geometry.report(items, originX, originY);
  }

  void BarWidgets::dispatch(BarSceneHub& hub, BarEvent event) const {
    switch (event) {
    case BarEvent::Power:
      hub.battery->refresh();
      return;
    case BarEvent::Media:
      hub.media->refresh();
      hub.resources->refresh();
      return;
    case BarEvent::Network:
      if (m_services.network != nullptr) {
        hub.rightButton->setNetwork(m_services.network->state());
      }
      return;
    case BarEvent::KeyboardLayout:
      hub.rightButton->xkb().refresh();
      hub.rightButton->indicatorsChanged();
      return;
    case BarEvent::Notifications:
      hub.rightButton->notifications().refresh();
      hub.rightButton->indicatorsChanged();
      return;
    case BarEvent::Sidebars:
      hub.leftButton->setOpen(sidebarOpen(LegacyKey::SidebarLeftOpen));
      hub.rightButton->setOpen(sidebarOpen(LegacyKey::SidebarRightOpen));
      return;
    case BarEvent::Utilities:
      hub.utilButtons->refresh();
      return;
    case BarEvent::Weather:
      hub.weather->refresh();
      return;
    case BarEvent::Audio:
      if (m_services.audio != nullptr) {
        hub.rightButton->setMuted(audioMuteFrom(m_services.audio->state()));
      }
      return;
    case BarEvent::Bluetooth:
      if (const BluetoothService* bluetooth = m_services.bluetooth; bluetooth != nullptr) {
        hub.rightButton->setBluetooth(bluetoothIndicatorFrom(bluetooth->state(), bluetooth->devices()));
      }
      return;
    case BarEvent::Gamma:
      hub.leftArea->hint().setIcon(
          brightnessHintIcon(m_services.legacyState != nullptr ? m_services.legacyState->hyprsunsetGamma() : 100)
      );
      return;
    case BarEvent::Tray:
      hub.sysTray->refresh();
      return;
    }
  }

  void BarWidgets::publish(BarEvent event) { m_events.publish(event); }

  void BarWidgets::onCompositorChanged() { m_compositor.refresh(); }

  void BarWidgets::onPowerChanged() {
    publish(BarEvent::Power);
    m_popups->refresh(BarPopupKind::Battery);
  }

  void BarWidgets::onNetworkChanged() { publish(BarEvent::Network); }

  void BarWidgets::onKeyboardLayoutChanged() { publish(BarEvent::KeyboardLayout); }

  void BarWidgets::onUtilitiesChanged() { publish(BarEvent::Utilities); }

  void BarWidgets::onWeatherChanged() {
    publish(BarEvent::Weather);
    m_popups->refresh(BarPopupKind::Weather);
  }

  void BarWidgets::onTrayChanged() {
    publish(BarEvent::Tray);
    m_tray->onTrayChanged();
  }

  bool BarWidgets::onPointerEvent(const PointerEvent& event) { return m_tray->onPointerEvent(event); }

  void BarWidgets::onAudioChanged() { publish(BarEvent::Audio); }

  void BarWidgets::onBluetoothChanged() { publish(BarEvent::Bluetooth); }

  void BarWidgets::onMediaChanged() {
    // MprisController follows every playback change; the widgets may be hidden or polling may be off.
    if (m_media != nullptr) {
      (void)m_media->state();
    }
    publish(BarEvent::Media);
  }

  void BarWidgets::onLegacyStateChanged(LegacyKey key) {
    switch (key) {
    case LegacyKey::NotifSilent:
    case LegacyKey::NotifUnread:
      publish(BarEvent::Notifications);
      return;
    case LegacyKey::SidebarLeftOpen:
    case LegacyKey::SidebarRightOpen:
      publish(BarEvent::Sidebars);
      return;
    case LegacyKey::HyprsunsetGamma:
      publish(BarEvent::Gamma);
      return;
    default:
      return;
    }
  }

  bool BarWidgets::sidebarOpen(LegacyKey key) const {
    return m_services.legacyState != nullptr && m_services.legacyState->flag(key);
  }

  void BarWidgets::toggleSidebar(LegacyPanel panel) const {
    if (m_services.panels != nullptr) {
      (void)m_services.panels->request(panel, PanelIntent::Toggle);
    }
  }

  void BarWidgets::wireAreas(BarSceneHub& hub, const BarSlots& slots) {
    hub.leftArea = slots.left;
    hub.rightArea = slots.right;

    // BarContent.qml's barLeftSideMouseArea. Its onMovedAway clears GlobalStates.osdBrightnessOpen, which nothing in
    // end-4 reads (the OSD follows osdVolumeOpen), so it has no counterpart here.
    SideArea& left = *slots.left;
    left.hint().setTooltipText(kit::tr("Scroll to change brightness"));
    left.setOnScroll([this](ScrollStep step) { stepBrightness(step); });
    left.setOnPressed([this] { toggleSidebar(LegacyPanel::SidebarLeft); });
    left.setOnContainsPointerChanged([button = hub.leftButton](bool hovered) { button->setAreaHovered(hovered); });

    // barRightSideMouseArea: moving away after a scroll closes the volume OSD (GlobalStates.osdVolumeOpen = false).
    SideArea& right = *slots.right;
    right.hint().setIcon("volume_up");
    right.hint().setTooltipText(kit::tr("Scroll to change volume"));
    right.setOnScroll([this](ScrollStep step) { stepVolume(step); });
    right.setOnMovedAway([this] {
      // Only a volume step shows the legacy OSD; without one there is nothing to hide (and no qs process to start).
      if (std::exchange(m_volumeStepped, false) && m_services.panels != nullptr) {
        (void)m_services.panels->call("osdVolume", "hide");
      }
    });
    right.setOnPressed([this] { toggleSidebar(LegacyPanel::SidebarRight); });
    right.setOnContainsPointerChanged([button = hub.rightButton](bool hovered) { button->setAreaHovered(hovered); });

    // ScrollHint.qml's PopupToolTip, through the bar's tooltip host (the tray's). anchorEdges is the default Top; the
    // popup is constrained to the output, so under a top bar it flips below the hint.
    for (SideArea* area : {slots.left, slots.right}) {
      ScrollHint& hint = area->hint();
      hint.setOnTooltipChanged([this, &hint](bool shown) {
        if (shown) {
          m_tray->showTooltip(hint, hint.tooltipText(), kit::PopupEdge::Top);
        } else {
          m_tray->hideTooltip(hint);
        }
      });
    }

    // The right centre group's MouseArea: a left press its widgets do not take toggles the right sidebar.
    slots.rightCenterArea->setOnPress([this](const InputArea::PointerData& data) {
      if (data.pressed && data.button == BTN_LEFT) {
        toggleSidebar(LegacyPanel::SidebarRight);
      }
    });
  }

  void BarWidgets::stepBrightness(ScrollStep step) {
    if (m_services.panels == nullptr) {
      return;
    }
    if (m_brightnessPacer.push(step, std::chrono::steady_clock::now())) {
      sendBrightness(step);
      return;
    }
    if (m_brightnessPacer.pending() && !m_brightnessTimer.active()) {
      m_brightnessTimer.startRepeating(ScrollStepPacer::kInterval, [this] {
        sendBrightness(m_brightnessPacer.pop(std::chrono::steady_clock::now()));
        if (!m_brightnessPacer.pending()) {
          m_brightnessTimer.stop();
        }
      });
    }
  }

  void BarWidgets::sendBrightness(ScrollStep step) const {
    // Brightness.increaseBrightness / decreaseBrightness stay in the legacy shell, which owns the monitors' state,
    // the gamma steps below the lowest brightness and the OSD.
    if (m_services.panels != nullptr && step != ScrollStep::None) {
      (void)m_services.panels->call("brightness", step == ScrollStep::Up ? "increment" : "decrement");
    }
  }

  void BarWidgets::stepVolume(ScrollStep step) {
    PipeWireService* audio = m_services.audio;
    if (audio == nullptr || step == ScrollStep::None) {
      return;
    }
    if (const AudioNode* sink = audio->defaultSink(); sink != nullptr) {
      // setVolume also asks for noctalia's own volume OSD and sound; ii mode turns both off (nitinol-default.toml).
      audio->setVolume(m_volumeTarget.step(sink->id, sink->volume, step, std::chrono::steady_clock::now()));
      m_volumeStepped = true;
    }
  }

  void BarWidgets::refreshWeather() {
    // The bridge accepts requests even when the worker will ignore them.
    using Status = noctalia::core_bridge::WeatherStore::Status;
    auto* weather = m_services.weather;
    if (weather == nullptr
        || weather->status() == Status::Off
        || weather->status() == Status::Blocked
        || !weather->requestRefresh()) {
      return;
    }
    const std::vector<std::string> notify{
        "notify-send", kit::tr("Weather"), kit::tr("Refreshing (manually triggered)"), "-a", "Shell",
    };
    const auto& launch = m_services.launchWeatherNotification;
    const bool started = launch ? launch(notify) : process::runAsync(notify);
    if (!started) {
      kLog.warn("could not start notify-send");
    }
  }

  void BarWidgets::setSuperDown(bool down) {
    if (!m_superEnabled) {
      return;
    }
    if (down) {
      m_superTimer.start(std::chrono::milliseconds(m_superDelayMs), [this] { setSuperHeld(true); });
    } else {
      m_superTimer.stop();
      setSuperHeld(false);
    }
  }

  void BarWidgets::setSuperReleaseMightTrigger() { m_superTimer.stop(); }

  void BarWidgets::setSuperHeld(bool held) {
    if (held == m_superHeld) {
      return;
    }
    m_superHeld = held;
    requestRelayout();
  }

  void BarWidgets::requestRelayout() {
    if (m_relayout) {
      m_relayout();
    }
  }

} // namespace ii::bar
